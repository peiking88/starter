# Seastar Starter Project

高性能C++并行计算项目，基于Seastar框架，支持多种并行计算框架的性能对比。

## 当前项目规范

- 工作过程、生成文档、提交变更说明和 README 统一使用中文。
- Git 远程仓库：`https://github.com/peiking88/starter.git`。
- Git 认证使用 `GIT_USERNAME` + `GIT_PASSWORD` 环境变量，不提交任何凭据。
- 禁止把 `http.sslVerify` 设为 `false`，禁止提交 `external/`，禁止修改 `external/` 下的源文件。
- GitHub 访问按 `https://github.com`、`https://kkgithub.com`、`https://ghfast.top/https://github.com` 顺序尝试。
- 每次提交前更新 `summary.md`、`docs/api.md` 和本 README，并按规则更新版本号。
- 详细规范见 [`docs/project-rules.md`](docs/project-rules.md)，命令行接口见 [`docs/api.md`](docs/api.md)。

初始化或接手项目后先运行：

```bash
scripts/check_environment.sh
```

## 项目概述

本项目展示了多种并行计算框架的使用方法和性能对比：

| 程序 | 框架 | 描述 |
|------|------|------|
| `big_file_splitter` | Seastar | 大文件并行分割器 |
| `glm5_seastar_prime` | Seastar | 素数并行计算器 (集中队列模式) |
| `minimax_seastar_prime` | Seastar | 素数并行计算器 (无锁原子模式) |
| `sonnet46_seastar_prime` | Seastar | 素数并行计算器 (分段筛法) |
| `glm5_libfork_prime` | libfork | 素数并行计算器 (框架fork-join模式) |
| `minimax_libfork_prime` | libfork | 素数并行计算器 (线程+协程模式) |
| `kimi_seastar_prime` | Seastar | 素数并行计算器 (集中式队列+atomic) |
| `dk4_seastar_prime` | Seastar | 素数并行计算器 (集中式队列+async) |
| `gemma4_seastar_prime` | Seastar | 素数并行计算器 (蛇形 Round-Robin 分发) |
| `longcat_seastar_prime` | Seastar | 素数并行计算器 (集中式 mutex 队列) |
| `sequence_prime` | 标准库 | 顺序素数计算器 |
| `prime_bench` | 标准库 | 多框架性能基准测试 (10 用例) |

## 系统要求

- **编译器**: C++20兼容编译器 (GCC 15+, Clang 14+)
- **CMake**: 3.14或更高版本
- **操作系统**: Ubuntu 25.10+ (GCC 15.2.0, Clang 16)

## 快速开始

### 安装依赖

```bash
# 安装构建工具
sudo apt-get update
sudo apt-get install -y build-essential cmake ninja-build clang

# 初始化子模块
git submodule update --init --recursive

# 安装Seastar依赖
./external/seastar/install-dependencies.sh
```

### 构建项目

使用 `build.sh` 脚本进行构建：

```bash
# Release 构建 (输出到 build/release)
./build.sh -r

# Debug 构建 (输出到 build/debug)
./build.sh -d

# 构建 Release 和 Debug
./build.sh -a

# 清理后重新构建
./build.sh -r -c

# 指定并行任务数和目标
./build.sh -r -j $(nproc) prime_bench
```

**构建脚本选项:**
| 选项 | 说明 |
|------|------|
| `-r, --release` | 构建 Release 版本 |
| `-d, --debug` | 构建 Debug 版本 |
| `-a, --all` | 构建 Release 和 Debug 版本 |
| `-c, --clean` | 清理构建目录后重新构建 |
| `-j, --jobs N` | 并行编译任务数 (默认: `$(nproc)`) |
| `-h, --help` | 显示帮助信息 |

## 程序使用

### Seastar 程序通用参数

Seastar程序使用框架内置的命令行参数处理：

```bash
./<program> -t <tasks> -n <chunk> -o <output> -l <log-level> -c <cores>
```

**通用参数说明:**
| 参数 | 说明 | 默认值 |
|------|------|--------|
| `-t, --tasks` | 任务总数 | 20 |
| `-n, --chunk` | 每个任务的区间大小；长任务新增能力也必须支持 `n` 参数 | 100000 |
| `-o, --output` | 输出CSV文件路径 | `output/<program_name>.csv` |
| `-l, --log-level` | 日志级别 (debug/info/error/trace) | error |
| `-c, --smp` | CPU核心数 (Seastar框架参数) | 系统核心数 |

路径类参数必须可配置。批处理长任务必须支持中断重试和续跑。

### minimax_seastar_prime

使用Seastar框架的素数计算器，采用**工作窃取模式**实现动态负载均衡。

**特点:**
- 无锁原子计数器实现任务分发
- 异步 DMA I/O 文件写入，避免 reactor 阻塞
- 各核心独立获取任务，无单点瓶颈

```bash
# 基本运行
./minimax_seastar_prime -t 20 -n 100000 -c 4

# 启用调试日志
./minimax_seastar_prime -t 10 -n 10000 -l debug -c 4
```

**输出格式:**
- CSV文件: `output/minimax_seastar_prime.csv` (或 `-o` 指定)
- 每行格式: `<start>-<end>,<core_id>,<prime1>,<prime2>,...`

### glm5_seastar_prime

使用Seastar框架的素数计算器，采用**集中式队列 (fork-join模式)**。

**特点:**
- 集中式任务队列由 core 0 管理
- 异步 DMA I/O 文件写入，避免 reactor 阻塞
- 任务获取和结果收集通过 `submit_to(0)` 通信

```bash
# 基本运行
./glm5_seastar_prime -t 20 -n 100000 -c 4

# 指定输出文件
./glm5_seastar_prime -t 20 -n 100000 -o result.csv -c 4
```

**输出格式:**
- CSV文件: `output/glm5_seastar_prime.csv` (或 `-o` 指定)
- 每行格式: `<start>-<end>,<core_id>,<prime1>,<prime2>,...`

### longcat_seastar_prime

使用Seastar框架的素数计算器，采用**集中式 mutex 互斥任务队列**。Worker 从共享 `std::queue` 反复弹出一个任务（每次加锁），计算后写入 per-shard 结果数组。

**特点:**
- 集中式任务队列由 `std::mutex` 保护，所有核心争抢任务
- 共享 `prime::segmented_sieve` 分段筛法（与 peers 算法一致，保证可比）
- 异步 DMA I/O 流式文件写入，避免 reactor 阻塞
- 标准 CLI（`-t/-n/-o/-c`），输出 `素数总数:` 解析行供 `prime_bench` 采集

```bash
# 基本运行
./build/release/longcat_seastar_prime -t 20 -n 100000 -c 4

# 指定输出文件
./build/release/longcat_seastar_prime -t 20 -n 100000 -o result.csv -c 4
```

**输出格式:**
- CSV文件: `output/longcat_seastar_prime.csv` (或 `-o` 指定)
- 每行格式: `<start>-<end>,<core_id>,<prime1>,<prime2>,...`

### prime_bench

多框架性能基准测试，比较不同并行框架的性能。

```bash
./prime_bench -t 32 -n 100000 -c 32
```

**参数说明:**
- `-t <N>`: 任务总数 (默认: 4)
- `-n <N>`: 区间大小 (默认: 100000)
- `-c <N>`: 线程数 (默认: 4)

**示例输出:**
```
============================================================
素数计算性能基准测试
============================================================
计算范围: 2 - 10000000
任务数:   100
区间大小: 100000
线程数:   32
============================================================

框架                         素数总数   耗时(ms)
------------------------------------------------------------
sequence_prime                       664579           47
minimax_libfork_prime                664579           35
glm5_libfork_prime                   664579           33
minimax_seastar_prime                664579          441
glm5_seastar_prime                   664579          446
sonnet46_seastar_prime               664579          429
------------------------------------------------------------
结果一致性: ✓ 通过
============================================================

最快框架: glm5_libfork_prime (33ms)
============================================================
```

### big_file_splitter

大文件并行分割器。

```bash
# 生成测试文件
dd if=/dev/zero of=input.dat bs=4096 count=50000

# 运行分割器
./big_file_splitter --input input.dat -m500 -c5 --memory-pct 1.0

# 清理
rm -f input.dat chunk.*
```

## 技术特性

### Seastar 程序特性

1. **异步编程模式**: 使用 Seastar 的 `future<>`/`.then()` 调用链
2. **异步 DMA I/O**: 使用 `open_file_dma()` + `dma_write()` 避免阻塞 reactor
3. **seastar::async**: 将 CPU 密集计算放入后台线程
4. **seastar::repeat**: 高效的任务循环处理
5. **命令行参数**: 使用 `app_template::add_options()` 框架处理

### 两种 Seastar 实现对比

| 特性 | minimax_seastar | glm5_seastar |
|------|-----------------|--------------|
| **任务调度** | 无锁原子计数器 (工作窃取) | 集中式队列 (core 0) |
| **核心通信** | 最小化 | 频繁 `submit_to(0)` |
| **文件I/O** | 异步 DMA | 异步 DMA |
| **扩展性** | 线性好 | core 0 可能成为瓶颈 |
| **适用场景** | 高并发、多核 | 小规模、调试方便 |

### 代码结构

```
/home/li/peiking88/starter/
├── CMakeLists.txt          # CMake配置
├── README.md               # 项目说明
├── build.sh                # 构建脚本
├── docs/
│   ├── api.md              # 命令行接口文档
│   ├── project-rules.md    # 项目详细规范
│   ├── iotune-manual.md    # iotune 手册
│   └── codebase/           # 代码库分析文档（8 篇：技术栈/结构/架构/约定/集成/测试/关切/工作流）
├── src/
│   ├── big_file_splitter.cpp   # 文件分割器
│   ├── glm5_seastar_prime.cpp  # Seastar fork-join模式
│   ├── minimax_seastar_prime.cpp # Seastar工作窃取模式
│   ├── sonnet46_seastar_prime.cpp # Seastar分段筛法
│   ├── glm5_libfork_prime.cpp  # libfork fork-join模式
│   ├── minimax_libfork_prime.cpp # libfork工作窃取模式
│   ├── kimi_seastar_prime.cpp    # Seastar集中式队列+atomic
│   ├── dk4_seastar_prime.cpp     # Seastar集中式队列+async
│   ├── gemma4_seastar_prime.cpp  # Seastar蛇形Round-Robin分发
│   ├── longcat_seastar_prime.cpp # Seastar集中式mutex队列
│   ├── sequence_prime.cpp        # 顺序计算
│   └── prime_bench.cpp           # 性能基准测试 (10用例)
├── build/
│   ├── release/            # Release 构建输出
│   └── debug/              # Debug 构建输出
└── external/
    ├── seastar/            # Seastar框架
    └── libfork/            # libfork框架
```

## 许可证

Apache License 2.0

### 2026-05-14 08:34:40
```
 .trae/rules/project_rules.md |  40 ---
 .wolf/OPENWOLF.md            | 135 --------
 .wolf/anatomy.md             | 791 -------------------------------------------
 .wolf/buglog.json            |  41 ---
 .wolf/cerebrum.md            |  36 --
 .wolf/config.json            |  73 ----
 .wolf/cron-manifest.json     |  97 ------
 .wolf/cron-state.json        |  14 -
 .wolf/daemon.log             |   2 -
 .wolf/designqc-report.json   |   6 -
 .wolf/hooks/_session.json    |  12 -
 .wolf/hooks/package.json     |   3 -
 .wolf/hooks/post-read.js     |  69 ----
 .wolf/hooks/post-write.js    | 503 ---------------------------
 .wolf/hooks/pre-read.js      |  80 -----
```
