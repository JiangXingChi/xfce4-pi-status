# 多轮审改 Round 3

审查日期：2026-12-29
审查范围：再次通读当前版本全部文件（根/子项目 PLAN、AGENTS、`src/pi-status.ts`、`subs/xfce-panel-plugin/src/pi-status.c`、`Makefile`、`desktop.in`、测试源码与脚本、输出副本、review 记录），先核查 Round 2 问题，再做新一轮找错。

## 上轮问题核查（逐条）

| 编号 | 核查结果 | 依据 |
|---|---|---|
| R2-1 | 已修好 | `subs/pi-extension/PLAN.md:35` 已更新为 `prependListener` + 回调内 `removeListener` 自注销，并引用 AGENTS 信号坑；与实现一致 |
| R2-2 | 已修好 | `subs/xfce-panel-plugin/PLAN.md` Makefile 片段已为多行 `clean:` recipe + `.PHONY: all clean`，与实际 `src/Makefile` 一致 |
| R2-3 | 已修好 | `pi-status.ts` 初始化 `const statusDir = getStatusDir()`，`statusFile = getStatusFile(statusDir)`，`writeState` 使用同一 `statusDir` |
| R2-4 | 已修好 | `removeState()` 遍历 `[statusFile, statusTmpFile]`，各自忽略 ENOENT；手工临时文件清理测试确认两者删除 |
| R2-5 | 已修好 | `test_rpc.py` 校验 `pid`/`cwd`/`session`/`updated` 并并入 `passed`；18:42 运行结果 `startup_fields_ok=True` |

## 本轮发现的问题

### R3-1（LOW，测试清理与断言仍只覆盖 `.kv`）`subs/pi-extension/tmp/test_rpc.py:236-244,297-319`
- 原因：扩展现在会写入并清理 `<pid>.kv.tmp`，但测试脚本 `cleanup_own_file()` 只删除/检查 `<pid>.kv`，不清理也不校验自己子进程的 `<pid>.kv.tmp`。若将来扩展在异常路径留下临时文件，测试既不会发现，也会在共享状态目录 `/run/user/1000/pi-status` 留下本次测试 pid 的 `.tmp` 残留（任务要求测试后无自己 pid 的文件）。
- 修复建议：`cleanup_own_file(pid)` 同时删除 `<pid>.kv` 与 `<pid>.kv.tmp`（仅本次子进程 pid 对应文件）；主测试退出清理后同时断言 `status_path` 与 `status_path + ".tmp"` 均不存在，并把该检查并入 `passed`。

## 修复与复测（Round 3 集中修复后）

| 编号 | 修改文件 | 修复内容 | 状态 |
|---|---|---|---|
| R3-1 | `subs/pi-extension/tmp/test_rpc.py` | `cleanup_own_file()` 同时清理自己子进程的 `<pid>.kv` 与 `<pid>.kv.tmp`；主测试新增 `deleted_tmp_after_exit` 断言并入 `passed`；SIGTERM 测试新增 `deleted_tmp_after_sigterm` 断言并入 `passed` | 已修 |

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
# ASan/UBSan 重跑：ALL TESTS PASSED，exit 0，无 ASan/UBSan/泄漏报告
```

扩展：
```
cd subs/pi-extension && python3 tmp/test_rpc.py
# rpc-test-exit=0，OVERALL PASSED=True
# startup_fields_ok=True, state_sequence=['idle','busy','idle']
# deleted_after_exit=True, deleted_tmp_after_exit=True
# sigterm: passed=True, deleted_after_sigterm=True, deleted_tmp_after_sigterm=True, exit_code=143
```
测试后 `/run/user/1000/pi-status` 仅剩其它进程 `435345.kv`，无本次测试 pid 残留。

输出同步：`subs/pi-extension/output/pi-status.ts` 与 `src/pi-status.ts` diff 无差异；`subs/xfce-panel-plugin/output/libpi-status.so` 已由 make 重建。
