# 多轮审改 Round 2

审查日期：2026-12-29
审查范围：重新通读项目全部文件（根 PLAN/AGENTS、两个子项目 PLAN/AGENTS/源码/Makefile/desktop/测试脚本/测试记录/输出副本），先逐条核查 Round 1 问题，再做新一轮找错。

## 上轮问题核查（逐条）

| 编号 | 核查结果 | 依据 |
|---|---|---|
| R1-1 | 已修好 | `subs/xfce-panel-plugin/PLAN.md` 已同步 `XDG_RUNTIME_DIR` 直接读取+回退、无组头读取兼容层、`gtk_show_about_dialog`、仅 busy/idle 计入、free-data 断开信号；与 AGENTS/实现一致 |
| R1-2 | 已修好 | `monitor_failure_logged` 字段及失败/成功分支逻辑确认；1 秒失败只 g_debug 一次，成功创建后复位 |
| R1-3 | 已修好 | `free_data` 先 `g_signal_handlers_disconnect_by_data(plugin, self)`，monitor 取消前 `g_signal_handlers_disconnect_by_func`，`self` 空检查 |
| R1-4 | 已修好 | `state` 非 `busy`/`idle`/缺失均 `continue`，不再计入 `total_count` |
| R1-5 | 已修好 | `dead_pid()` 处理 fork<0；测试含 `.kv.tmp`、`bad-state.kv`、`missing-state.kv` 并清理 |
| R1-6 | 已修好 | `test_rpc.py` `main()` 清理并重建专用 `tmp/rpc-test`，运行日志确认 `entries=[]` |

## 本轮发现的问题

### R2-1（LOW，PLAN 与实现/AGENTS 不一致）`subs/pi-extension/PLAN.md:35`
- 原因：PLAN 仍写信号清理“用 `process.once` 或 `process.on` 仅清理”；但 AGENTS 的“坑”明确说明普通 `process.on(signal, ...)` 会吞掉提前信号，实际实现用的是 `process.prependListener` + 处理器内同步 `process.removeListener(signal, onSignal)` 移除自己。Round 1 手工复测提前信号（0.02~1.5s）均正常退出，说明实现正确而 PLAN 描述过期，容易被后续维护者按 PLAN 改坏。
- 修复建议：更新 PLAN 第 35 行，写明 `process.on("exit")` + SIGINT/SIGTERM/SIGHUP 使用 `prependListener` 并在回调内自注销（详见 AGENTS“坑”一节及提前信号测试）。

### R2-2（LOW，PLAN 中 Makefile 片段不可用）`subs/xfce-panel-plugin/PLAN.md:52`
- 原因：PLAN 贴出的 Makefile 片段把 `clean` 写在同一行（`clean: rm -f ../output/libpi-status.so`），若照抄会得到缺少 recipe 的 Makefile（GNU make 报 `missing separator`）；实际 `src/Makefile` 是正确的多行 recipe 并带 `.PHONY`。文档与实现不一致。
- 修复建议：同步 PLAN 片段为实际 Makefile 的 `clean:` 换行 recipe 与 `.PHONY: all clean`。

### R2-3（LOW，扩展状态目录路径解析不一致）`subs/pi-extension/src/pi-status.ts:16-18,33-34,55`
- 原因：`statusFile`/`statusTmpFile` 在扩展初始化时由 `getStatusFile()` 固定；但 `writeState()` 每次都重新调用 `getStatusDir()` 建目录。如果 `XDG_RUNTIME_DIR` 在扩展加载后被改动（其它扩展/测试可能 `process.env` 修改），会 `mkdirSync` 到新目录，却把文件写到旧路径；旧父目录若不存在则写入失败并反复报错，且面板读取路径与写入路径可能不一致。属于边界条件的不一致。
- 修复建议：初始化时计算一次 `statusDir`，`statusFile`/`statusTmpFile` 都基于同一个 `statusDir`，`writeState()` 使用缓存的 `statusDir` 做 `mkdirSync`。

### R2-4（LOW，临时文件退出清理遗漏）`subs/pi-extension/src/pi-status.ts:64-80`
- 原因：`writeState()` 先写 `<pid>.kv.tmp` 再 `renameSync`；若在 `writeFileSync` 成功后、`renameSync` 前失败（磁盘/权限/目录被删等），`catch` 只记录错误而不清理 tmp；`removeState()` 只 unlink `<pid>.kv`，因此 `<pid>.kv.tmp` 会残留到进程退出后。面板会忽略该文件，但不符合“session_shutdown/退出兜底清理”的整洁性，也留下可能被误用的半截临时文件。
- 修复建议：`removeState()` 同时清理 `statusFile` 与 `statusTmpFile`（两者都忽略 ENOENT）；或在写失败 catch 中清理 tmp。采用前者可在退出/信号/重复事件路径统一兜底。

### R2-5（LOW，RPC 测试未校验契约字段）`subs/pi-extension/tmp/test_rpc.py:253-263,312-319`
- 原因：脚本把启动状态 JSON 记录到结果里，但 `passed` 判定只看 `state` 序列、busy/idle 和退出删除；如果扩展漏写/写错 `pid`、`cwd`、`session`、`updated` 字段，测试仍会 `overall_passed=True`。根/子项目契约明确要求这 5 个字段。
- 修复建议：在启动 `state=idle` 断言处增加字段校验（`pid` 等于子进程 pid、`cwd` 等于 `tmp/rpc-test` 绝对路径、`session` 非空、`updated` 为毫秒数字串），并把结果并入 `passed`。

## 修复与复测（Round 2 集中修复后）

| 编号 | 修改文件 | 修复内容 | 状态 |
|---|---|---|---|
| R2-1 | `subs/pi-extension/PLAN.md` | 信号清理说明改为 `prependListener` + 回调内 `removeListener` 自注销（不调用 `process.exit`），引用 AGENTS 坑与提前信号测试 | 已修 |
| R2-2 | `subs/xfce-panel-plugin/PLAN.md` | Makefile 片段改为多行 `clean:` + recipe，并补 `.PHONY: all clean` | 已修 |
| R2-3 | `subs/pi-extension/src/pi-status.ts`、`output/pi-status.ts` | 初始化一次 `statusDir`，`statusFile`/`statusTmpFile`/`mkdirSync` 均基于同一路径 | 已修 |
| R2-4 | `subs/pi-extension/src/pi-status.ts`、`output/pi-status.ts` | `removeState()` 同时清理 `<pid>.kv` 与 `<pid>.kv.tmp`（均忽略 ENOENT） | 已修 |
| R2-5 | `subs/pi-extension/tmp/test_rpc.py` | 启动 idle 时校验 `pid==子进程pid`、`cwd==tmp/rpc-test`、`session` 非空、`updated` 为数字串，并入 `passed` | 已修 |

### 复测命令与结果

面板：
```
cd subs/xfce-panel-plugin/src && make clean && make CC=gcc
# exit 0，零警告
nm -D ../output/libpi-status.so | grep xfce_panel_module_construct
# 0000000000002f00 T xfce_panel_module_construct
ldd -r ../output/libpi-status.so 2>&1 | grep -iE "undefined|not found"
# 无输出
gcc -fsyntax-only -fanalyzer -Wall -Wextra -fPIC $(pkg-config --cflags libxfce4panel-2.0 gtk+-3.0 glib-2.0) pi-status.c
# exit 0 无告警
cd subs/xfce-panel-plugin && gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0) && ./tmp/test_pi_status "$PWD/tmp"
# exit 0，ALL TESTS PASSED
```

扩展：
```
cd subs/pi-extension && python3 tmp/test_rpc.py
# rpc-test-exit=0，OVERALL PASSED=True
# startup_fields_ok=True, state_sequence=['idle','busy','idle'], deleted_after_exit=True
# dir_mode=0o700 file_mode=0o600, sigterm passed exit_code=143
```
测试后 `/run/user/1000/pi-status` 仅剩其它进程的 `435345.kv`，无测试 pid 残留。

补充验证 R2-4（临时脚本，只操作自己启动子进程对应文件）：启动后人为创建 `<childpid>.kv.tmp`，SIGTERM 后 `rc=-15, status_left=False, tmp_left=False`，确认退出清理同时删除状态文件与临时文件。

输出同步：`subs/pi-extension/output/pi-status.ts` 与 `src/pi-status.ts` `diff -u` 无差异；`subs/xfce-panel-plugin/output/libpi-status.so` 为上述 make 重建产物。

子项目 review 记录：已追加 Round 2 小节到两个 `review/test-log.md`。
