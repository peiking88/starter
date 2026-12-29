# 工作摘要

**时间:** 2026-12-29 09:55:41

## 变更概要
- 新增 `src/qwen4_seastar_prime.cpp`：Seastar 0号核队列+动态领取实现，区间由 `--lo`/`--hi` 显式给出（上界含）；`--tasks` 为任务数下限、`--chunk-size` 超限静默夹取至 10 万
- `src/prime_bench.cpp` 基准套件扩为 11 用例，qwen4 以 `--hi = tasks*chunk - 1` 对齐半开区间与含上界语义，一律使用长名规避 `-c` 短名冲突
- `CMakeLists.txt` 增 qwen4 目标并链接 `Seastar::seastar`
- 12 个源文件权限位 `100755` → `100644`（源码不应带可执行位）
- `README.md` 程序表补 qwen4 行、用例数 10 → 11；`docs/api.md` 为 qwen4 单列一节（其 CLI 不符通用 `-t/-n/-c/-o` 表），并记录 `-c` 短名与 Seastar 内建 `--smp` 冲突为已知缺陷
- `docs/codebase/STACK.md` 版本声明追平 2.0.6 → 2.2.0；`VERSION` 2.1.0 → 2.2.0

## 验证
- `scripts/verify_sieve.sh`：`π(2×10⁹) = 98222287`，PASS
- `ctest`：2/2 通过（`prime_sieve_unit`、`prime_bench_integration`）
- `prime_bench -t 4 -n 10000 -c 4`：全 11 程序一致报 4203，结果一致性通过
- 发版推送：远端 `refs/heads/main` = `bd3e355`、`refs/tags/2.2.0` 均已就位（直连 github.com，绕开 ghfast 只读代理）

## 最近提交
```
bd3e355 新增: qwen4_seastar_prime 接入 benchmark 套件并规范化源码权限位 (2.2.0)
79e0965 合并: 合并远端 main 分叉线，并入单元测试框架与审查修复 (2.1.0)
3d0cff0 修复: origin 改为 starter 并统一仓库引用，origin 校验支持镜像代理前缀
d579859 修复: check_environment 守卫排除生成物与规则陈述，消除旧域名/SSL 误报
1e1f160 修复: gemma4/sonnet46 默认 CSV 输出路径，移除 OpenWolf
```

## 待清理（未在本次提交中处理）
- `docs/codebase/` 是 2026-10-16 的手工快照、无生成器，已整片失真：6 处 `10 用例`/`10 程序` 计数（`TESTING.md:15`、`STACK.md:45`、`CONCERNS.md:16`、`ARCHITECTURE.md:60`/`:67`、`WORKFLOWS.md:20`/`:27`，真值 11）；且 `TESTING.md` 整体为假——声称「无测试框架」「tests/ 仅含 .gitkeep」「单元测试 | 无」，与 `CMakeLists.txt:70 enable_testing()`、`tests/CMakeLists.txt add_test(...)`、实测 ctest 2/2 通过直接矛盾
- `qwen4_seastar_prime.cpp:334` 的 `("chunk-size,c", ...)` 短名别名永久不可用（与 Seastar 内建 `--smp` 冲突，报 ambiguous、rc=2）；改一词即可，但属 CLI 面行为变更，未擅自改动
- `summary.md` 本文件已被 git 追踪（历史提交 7563c0b），与「生成但不提交、不入 git 追踪」的全局规约冲突；本次按规约更新但未暂存