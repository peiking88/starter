//==============================================================================
// qwen4_seastar_prime —— Seastar 并行素数计算（QWen4-35B-A3B 版本）
//
// 在 32 核机器上并发计算 [lo, hi] 内的素数：
//   * 任务队列固定于 0 号核，各核经 smp::submit_to(0, ...) 动态领取任务，
//     核间负载均衡；单个任务区间不超过 10 万（kMaxChunk）
//   * 全程 .then() 调用链，不使用 C++20 协程
//   * 结果按「任务区间, 核编号, 素数...」逐行写入 CSV
//   * 日志缺省级别 error（--prime-log-level 可调）
//==============================================================================

#include <seastar/core/app-template.hh>
#include <seastar/core/do_with.hh>
#include <seastar/core/file.hh>
#include <seastar/core/fstream.hh>
#include <seastar/core/future.hh>
#include <seastar/core/seastar.hh>
#include <seastar/core/smp.hh>
#include <seastar/core/thread.hh>
#include <seastar/core/when_all.hh>
#include <seastar/util/later.hh>
#include <seastar/util/log.hh>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <deque>
#include <iostream>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace seastar;   // 本文件以裸 future<> 等简写书写 seastar 类型

namespace bpo = boost::program_options;

//------------------------------------------------------------------------------
// 常量与数据结构
//------------------------------------------------------------------------------
static constexpr uint64_t kMaxChunk = 100000;   // 单个任务的区间上限：10 万

struct prime_task {
    uint64_t id;
    uint64_t lo;      // 区间下界（含）
    uint64_t hi;      // 区间上界（含）
    uint64_t span() const { return hi - lo + 1; }
};

struct prime_config {
    uint64_t lo = 2;
    uint64_t hi = 10000000;
    uint64_t tasks = 0;          // 任务数（0 = 按区间大小自动推导）
    uint64_t chunk = kMaxChunk;  // 每个任务的区间大小
    std::string output = "output/qwen4_seastar_prime.csv";
    std::string log_level = "error";
};

struct shard_result {
    uint64_t primes = 0;   // 本核累计素数个数
    std::string rows;      // 本核累计的 CSV 结果行
};

//------------------------------------------------------------------------------
// 每核（每 shard）私有状态：分段筛基素数表 与 本核结果累积。
// Seastar 每核一个线程，thread_local 即每核独立，无需加锁。
//------------------------------------------------------------------------------
static thread_local std::vector<uint32_t> t_base;
static thread_local shard_result t_result;

// 本程序日志器（缺省级别 error，由 setup_log_level 设置）
static seastar::logger splogger("qwen4_seastar_prime");

//==============================================================================
// 任务队列：所有任务集中在这里管理
//
// Seastar 的 future / 队列对象属于单个 shard，不允许被多个核直接并发访问，
// 因此该队列固定在 0 号核上，所有核都通过 smp::submit_to(0, ...) 领取任务。
//==============================================================================
class task_queue {
public:
    void push(prime_task t) { _q.push_back(std::move(t)); }

    std::optional<prime_task> pop() {
        if (_q.empty()) {
            return std::nullopt;
        }
        prime_task t = _q.front();
        _q.pop_front();
        return t;
    }

    size_t size() const { return _q.size(); }

private:
    std::deque<prime_task> _q;
};

static task_queue*  g_queue = nullptr;   // 仅在 0 号核上访问
static const prime_config* g_cfg = nullptr;   // 只读

//------------------------------------------------------------------------------
// 素数算法（单核内同步执行）
//------------------------------------------------------------------------------
static std::vector<uint32_t> simple_sieve(uint64_t n) {
    std::vector<uint32_t> res;
    if (n < 2) {
        return res;
    }
    std::vector<uint8_t> comp(n + 1, 0);
    for (uint64_t i = 2; i * i <= n; ++i) {
        if (!comp[i]) {
            for (uint64_t j = i * i; j <= n; j += i) {
                comp[j] = 1;
            }
        }
    }
    for (uint64_t i = 2; i <= n; ++i) {
        if (!comp[i]) {
            res.push_back(static_cast<uint32_t>(i));
        }
    }
    return res;
}

// 分段筛：计算 [lo, hi] 内的素数
static void sieve_segment(uint64_t lo, uint64_t hi,
                          const std::vector<uint32_t>& base,
                          std::vector<uint32_t>& out) {
    if (hi < lo) {
        return;
    }
    const size_t n = static_cast<size_t>(hi - lo + 1);
    std::vector<uint8_t> comp(n, 0);

    for (uint32_t p : base) {
        const uint64_t pp = static_cast<uint64_t>(p) * p;
        if (pp > hi) {
            break;                       // p > sqrt(hi)，后面的素数无需再筛
        }
        uint64_t start = std::max(pp, ((lo + p - 1) / p) * p);
        for (uint64_t j = start; j <= hi; j += p) {
            comp[static_cast<size_t>(j - lo)] = 1;
        }
    }
    for (size_t i = 0; i < n; ++i) {
        const uint64_t v = lo + i;
        if (v >= 2 && !comp[i]) {
            out.push_back(static_cast<uint32_t>(v));
        }
    }
}

// CSV 一行：任务区间, 核编号, 素数...
static std::string format_row(const prime_task& t, unsigned core,
                              const std::vector<uint32_t>& primes) {
    std::string s;
    s.reserve(primes.size() * 8 + 40);
    s += std::to_string(t.lo);
    s += '-';
    s += std::to_string(t.hi);
    s += ',';
    s += std::to_string(core);
    for (uint32_t p : primes) {
        s += ',';
        s += std::to_string(p);
    }
    s += '\n';
    return s;
}

//------------------------------------------------------------------------------
// 单个任务：在调用它的那个核（单核）上完成
//------------------------------------------------------------------------------
static future<> process_task(unsigned core, prime_task t) {
    std::vector<uint32_t> primes;
    primes.reserve(t.span() / 8 + 16);
    sieve_segment(t.lo, t.hi, t_base, primes);

    t_result.primes += primes.size();
    t_result.rows   += format_row(t, core, primes);

    splogger.debug("core {} task {} [{}-{}] : {} primes",
                   core, t.id, t.lo, t.hi, primes.size());
    return seastar::make_ready_future<>();
}

//------------------------------------------------------------------------------
// 从 0 号核的任务队列中动态领取一个任务
//------------------------------------------------------------------------------
static future<std::optional<prime_task>> take_task() {
    return seastar::smp::submit_to(0, [] {
        return seastar::make_ready_future<std::optional<prime_task>>(g_queue->pop());
    });
}

// 工作循环：领取任务 -> 本核计算 -> 再领取（队列空则退出）
static future<> worker_loop(unsigned core) {
    return take_task().then([core](std::optional<prime_task> t) {
        if (!t) {
            splogger.info("core {} : 任务队列已空，退出", core);
            return seastar::make_ready_future<>();
        }
        // 只有领取到任务才继续循环。yield() 打断 future 链的递归展开，
        // 避免栈无限增长（同时让出 CPU）；若把 yield->worker_loop 续链放在
        // 本分支之外，「退出」分支也会落入其中，造成打日志的空转死循环。
        return process_task(core, std::move(*t)).then([core] {
            return seastar::yield().then([core] {
                return worker_loop(core);
            });
        });
    });
}

// 一个核的入口：先准备本核的分段筛基素数表，再进入工作循环
static future<> core_worker(unsigned core) {
    const uint64_t limit = static_cast<uint64_t>(std::sqrt(static_cast<double>(g_cfg->hi))) + 1;
    t_base = simple_sieve(limit);
    splogger.info("core {} : 基素数 {} 个 (<= {})", core, t_base.size(), limit);
    return worker_loop(core);
}

//------------------------------------------------------------------------------
// 把每个核的工作提交到对应 CPU 核上（submit_to）
//------------------------------------------------------------------------------
static future<> run_workers() {
    return seastar::do_with(std::vector<future<>>(), [](std::vector<future<>>& ws) {
        for (unsigned c = 0; c < seastar::smp::count; ++c) {
            ws.push_back(seastar::smp::submit_to(c, [c] {
                return core_worker(c);
            }));
        }
        splogger.info("已向 {} 个核提交并行计算任务", ws.size());
        return seastar::when_all_succeed(ws.begin(), ws.end()).discard_result();
    });
}

//==============================================================================
// 函数 1：任务队列初始化（在 main 中调用）
//==============================================================================
future<> init_task_queue(task_queue& q, const prime_config& cfg) {
    const uint64_t len   = cfg.hi - cfg.lo + 1;
    uint64_t chunk = std::min<uint64_t>(cfg.chunk, kMaxChunk);   // 区间不超过 10 万
    uint64_t need  = (len + chunk - 1) / chunk;                  // 覆盖全区间所需的最少任务数
    uint64_t ntasks = cfg.tasks ? std::max<uint64_t>(cfg.tasks, need) : need;

    if (cfg.tasks && cfg.tasks < need) {
        splogger.warn("任务数 {} 不足以覆盖长度 {} 的区间（每块 <= {}），已自动调整为 {}",
                      cfg.tasks, len, chunk, need);
    }
    chunk = (len + ntasks - 1) / ntasks;     // 均分，且保证 <= 10 万

    for (uint64_t id = 0, lo = cfg.lo; lo <= cfg.hi; ++id, lo += chunk) {
        const uint64_t hi = std::min(lo + chunk - 1, cfg.hi);
        q.push(prime_task{id, lo, hi});
    }
    splogger.info("队列初始化完成：任务数 {}，区间大小 {}，核数 {}，待处理 {} 个任务",
                  ntasks, chunk, seastar::smp::count, q.size());
    return seastar::make_ready_future<>();
}

//==============================================================================
// 函数 2：输出计算结果到 CSV（在 main 中调用）
//==============================================================================
static future<> save_csv(const std::string& path, std::string data) {
    // seastar::async + .get()：output_stream 必须在同一作用域内 close 后销毁。
    // 跨 .then() 移动其所有运会触发析构断言 "Was this stream properly closed?"
    // （默认移动构造会复制 _end 标量，被移动的空流析构即断言）。
    // 仓库内全部同级程序（glm5/kimi/dk4/sonnet46）均为此写法。
    return seastar::async([path = std::move(path), data = std::move(data)] {
        auto f = seastar::open_file_dma(path,
                     seastar::open_flags::wo | seastar::open_flags::create | seastar::open_flags::truncate).get();
        seastar::file_output_stream_options opts;
        opts.buffer_size = 4 * 1024 * 1024;
        auto out = seastar::make_file_output_stream(std::move(f), opts).get();
        out.write(data.data(), data.size()).get();
        out.flush().get();
        out.close().get();
    });
}

future<> write_results(const prime_config& cfg) {
    // 各核把本核累积的结果行取回 0 号核
    return seastar::do_with(std::vector<future<shard_result>>(),
                            [](std::vector<future<shard_result>>& fs) {
        for (unsigned c = 0; c < seastar::smp::count; ++c) {
            fs.push_back(seastar::smp::submit_to(c, [] {
                return seastar::make_ready_future<shard_result>(std::move(t_result));
            }));
        }
        return seastar::when_all_succeed(fs.begin(), fs.end());
    }).then([cfg](std::vector<shard_result> parts) {
        std::string all = "task_range,core_id,primes\n";
        uint64_t total = 0;
        for (auto& p : parts) {
            total += p.primes;
            all += p.rows;
        }
        splogger.info("计算完成：共 {} 个素数，结果写入 {}", total, cfg.output);
        std::cout << "素数总数:   " << total
                  << ", output = " << cfg.output << std::endl;
        return save_csv(cfg.output, std::move(all));
    });
}

//------------------------------------------------------------------------------
// 日志级别（缺省 error）
//------------------------------------------------------------------------------
static void setup_log_level(const std::string& name) {
    using ll = seastar::log_level;
    ll lvl = ll::error;
    if      (name == "trace") lvl = ll::trace;
    else if (name == "debug") lvl = ll::debug;
    else if (name == "info")  lvl = ll::info;
    else if (name == "warn")  lvl = ll::warn;
    splogger.set_level(lvl);
}

//------------------------------------------------------------------------------
// main
//------------------------------------------------------------------------------
int main(int argc, char** argv) {
    seastar::app_template app;
    prime_config cfg;

    app.add_options()
        ("lo",                  bpo::value<uint64_t>(&cfg.lo)->default_value(2),
            "素数区间下界（含）")
        ("hi",                  bpo::value<uint64_t>(&cfg.hi)->default_value(10000000),
            "素数区间上界（含）")
        ("tasks,t",             bpo::value<uint64_t>(&cfg.tasks)->default_value(0),
            "任务数（0 = 按区间大小自动推导）")
        ("chunk-size,c",        bpo::value<uint64_t>(&cfg.chunk)->default_value(kMaxChunk),
            "每个任务的区间大小（上限 100000）")
        ("output,o",            bpo::value<std::string>(&cfg.output)->default_value("output/qwen4_seastar_prime.csv"),
            "结果 CSV 文件")
        ("prime-log-level",     bpo::value<std::string>(&cfg.log_level)->default_value("error"),
            "本程序日志级别，缺省 error");

    return app.run(argc, argv, [&cfg] {
        setup_log_level(cfg.log_level);

        if (cfg.hi < cfg.lo) {
            splogger.error("非法区间: [{}-{}]", cfg.lo, cfg.hi);
            return seastar::make_ready_future<>();
        }
        if (cfg.lo < 2) {
            splogger.info("下界 {} 小于 2，已调整为 2", cfg.lo);
            cfg.lo = 2;
        }
        if (cfg.hi > std::numeric_limits<uint32_t>::max()) {
            splogger.error("上界 {} 超出 uint32 范围（素数以 uint32 存储）", cfg.hi);
            return seastar::make_ready_future<>();
        }
        g_cfg = &cfg;

        return seastar::do_with(task_queue(), [&cfg](task_queue& q) {
            g_queue = &q;
            return init_task_queue(q, cfg)                        // ① 任务队列初始化
                .then([&cfg] {
                    return run_workers();                         // ② submit_to 各核并行计算
                })
                .then([&cfg] {
                    return write_results(cfg);                    // ③ 输出计算结果
                });
        }).then([] {
            g_queue = nullptr;
        });
    });
}