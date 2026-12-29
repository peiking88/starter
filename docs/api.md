# API 文档

本文档记录当前项目可执行程序的命令行接口。新增或修改参数时，必须同步更新本文档和 `README.md`。

## 通用约定

- 路径类参数必须可配置。
- 长任务必须支持 `n` 参数、中断重试和续跑。
- Seastar 程序使用 `-c` 或 `--smp` 控制核心数。
- 输出文件默认写入 `output/` 目录，也可用 `-o` 显式指定路径。

## 素数计算程序

适用程序：

- `glm5_seastar_prime`
- `minimax_seastar_prime`
- `sonnet46_seastar_prime`
- `kimi_seastar_prime`
- `dk4_seastar_prime`
- `gemma4_seastar_prime`
- `longcat_seastar_prime`
- `glm5_libfork_prime`
- `minimax_libfork_prime`
- `sequence_prime`

| 参数 | 含义 | 默认值 |
|---|---|---|
| `-t <N>` | 任务总数 | 程序内默认值 |
| `-n <N>` | 每个任务的区间大小 | 程序内默认值 |
| `-c <N>` | 核心数或线程数 | 程序内默认值 |
| `-o <PATH>` | 输出 CSV 文件路径，Seastar 程序支持 | 程序名派生 |

示例：

```bash
./build/release/minimax_seastar_prime -t 20 -n 100000 -c 4 -o output/minimax.csv
./build/release/sequence_prime -t 20 -n 100000 -c 4
```

### `qwen4_seastar_prime`（CLI 与兄弟不同）

该变体**不适用上表的 `-t/-n/-c/-o` 约定**：区间由 `--lo`/`--hi` 显式给出（**上界含**），而非兄弟的 `tasks × chunk` 半开推导；`--chunk-size` 是**区间大小**而非线程数，线程数用 Seastar 内建 `--smp`。

| 参数 | 含义 | 默认值 |
|---|---|---|
| `--lo <N>` | 区间下界（含） | 2 |
| `--hi <N>` | 区间上界（**含**） | 10000000 |
| `--tasks <N>` / `-t <N>` | 任务数**下限**；`0` 表示按区间大小自动推导，给小了会被自动抬升并告警 | 0 |
| `--chunk-size <N>` | 每个任务的区间大小；超过上限 100000 被**静默夹取**，不报错 | 100000 |
| `--smp <N>` | Seastar 核心数（框架内建，非本程序注册） | 框架默认 |
| `--output <PATH>` / `-o <PATH>` | 输出 CSV 路径 | `output/qwen4_seastar_prime.csv` |
| `--prime-log-level <L>` | 本程序日志级别，取 `trace`/`debug`/`info`/`warn`，其余值一律落到 `error` | `error` |

已知缺陷：`-c` 短名**不可用**。它被注册为 `chunk-size` 的别名，与 Seastar 内建 `--smp` 的保留短名 `-c` 冲突，传入即报 `option '-c' is ambiguous` 并以退出码 2 结束。请一律使用 `--chunk-size` 与 `--smp`。

`prime_bench` 采集本程序时传 `--hi = tasks*chunk - 1`：兄弟的 `[2, tasks*chunk)` 是半开区间，本程序 `--hi` 含上界，减 1 后素数计数才与兄弟一致。

示例：

```bash
./build/release/qwen4_seastar_prime --lo 2 --hi 39999 --tasks 4 --chunk-size 10000 --smp 4 --output output/qwen4.csv
```

## `prime_bench`

多实现性能基准测试程序。

| 参数 | 含义 | 默认值 |
|---|---|---|
| `-t <N>` | 任务总数 | 4 |
| `-n <N>` | 每个任务的区间大小 | 100000 |
| `-c <N>` | 线程数或核心数 | 4 |

示例：

```bash
./build/release/prime_bench -t 32 -n 100000 -c 32
```

## `big_file_splitter`

大文件并行分割程序。

| 参数 | 含义 | 默认值 |
|---|---|---|
| `--input <PATH>` | 输入文件路径 | 必填 |
| `-c <N>` | 并发或分片相关参数 | 程序内默认值 |
| `-m <N>` | 分片大小相关参数 | 程序内默认值 |
| `--memory-pct <N>` | 可用内存比例 | 程序内默认值 |

示例：

```bash
./build/release/big_file_splitter --input input.dat -m500 -c5 --memory-pct 1.0
```

## 变更要求

新增 CLI 参数时必须说明：

- 参数名和短参数。
- 默认值。
- 是否为路径类参数。
- 是否影响中断重试和续跑。
- 是否影响测试样本数量或覆盖率。
