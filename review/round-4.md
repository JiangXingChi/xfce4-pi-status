# 多轮审改 Round 4

审查日期：2026-12-29
审查范围：重新通读当前版本全部项目文件（根 PLAN/AGENTS；`subs/pi-extension/{PLAN.md,AGENTS.md,src/pi-status.ts,output/pi-status.ts,tmp/test_rpc.py,tmp/test-result.json,tmp/test-run.log,review/test-log.md}`；`subs/xfce-panel-plugin/{PLAN.md,AGENTS.md,src/pi-status.c,src/pi-status.desktop.in,src/Makefile,tmp/test_pi_status.c,output/libpi-status.so,review/test-log.md}`），先核查 Round 3 问题，再做新一轮逐项找错。

## 上轮问题核查

| 编号 | 核查结果 | 依据 |
|---|---|---|
| R3-1 | 已修好 | `test_rpc.py` 的 `cleanup_own_file()` 遍历 `(f"{pid}.kv", f"{pid}.kv.tmp")`；`run_main_test` 含 `deleted_tmp_after_exit` 断言并纳入 `passed`；`run_sigterm_test` 含 `deleted_tmp_after_sigterm` 断言并纳入 `passed`。18:45 复测结果 `deleted_tmp_after_exit=True`、`deleted_tmp_after_sigterm=True`，状态目录无本次测试 pid 残留。 |

## 本轮逐项审查结果

对照根/子项目契约与验收逐项核查，未发现新的需要修复的问题：

- 状态目录与回退：扩展 `${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status` 与面板 `XDG_RUNTIME_DIR` 直读 + `/tmp/pi-status-<uid>/pi-status` 回退一致；目录/文件权限 0700/0600 实测通过。
- kv 字段格式：扩展写 `state/pid/cwd/session/updated`，换行净化；面板经 `pi_status_load_key_file()` 补 `[pi-status]` 组头后 GKeyFile 解析，兼容带组头/无组头文件；非 `.kv`、`.kv.tmp`、损坏文件、缺 pid、非法/缺失 state 均忽略。
- 事件映射：`session_start→idle`、`agent_start→busy`、`agent_settled→idle`（未用 `agent_end`）、`session_shutdown` 删除；RPC 实测状态序列 `idle→busy→idle`。
- 原子写与清理：临时文件 + rename；`removeState` 同时清理 `.kv` 与 `.kv.tmp`；`exit`/SIGINT/SIGTERM/SIGHUP 兜底；SIGTERM 实测 exit 143 且文件删除。
- 面板 GKeyFile/内存：GKeyFile、group、state、GError、label/tooltip 字符串均在成功/错误/continue 路径释放；`-fanalyzer` 与 ASan/UBSan 无告警/泄漏报告。
- 刷新与生命周期：1s timer 全量扫描 + `GFileMonitor` 立即重扫；目录未建时静默离线且 monitor 失败仅首次 g_debug；`free-data` 移除 timer、断开 plugin 与 monitor 信号后 cancel/unref，释放 `self`；`self` 空检查存在。
- 显示与模式：三态图标/文本/tooltip 与 PLAN 精确一致；水平显示文本，垂直/deskbar 隐藏 label；`size-changed` 设置 pixel-size 并返回 TRUE；about 菜单/对话框符合最小方案。
- 构建与符号：`make clean && make CC=gcc` 零警告；`nm -D` 导出 `xfce_panel_module_construct`；`ldd -r` 无未解析符号；desktop 字段与 PLAN 一致。
- 两子项目文档一致性：PLAN/AGENTS 与实现一致（Round 1/2 已同步目录回退、组头兼容层、about 函数、信号处理、Makefile 片段）。
- 测试与残留：`tmp/test_rpc.py` 重建空 cwd、字段校验、`overall_passed=True`；测试后 `/run/user/1000/pi-status` 仅有其它进程 `435345.kv`，无本次测试 pid 文件；`tmp/` 无临时测试目录残留；`output/pi-status.ts` 与 `src/pi-status.ts` 一致。

## 本轮发现的问题

无（Round 4 整轮零发现）。

## 非源码缺陷的已知限制/交接提醒

1. PID 复用：读取方按 PLAN 契约只用 `/proc/<pid>` 存在性过滤陈旧文件；若 Pi 被 SIGKILL 留下文件且 pid 被无关进程复用，在无关进程存活期间可能被误计。这是契约明确接受的简化，不在本轮修改范围内。
2. 系统目录未由本代理改动：评审时 `/usr/lib/xfce4/panel/plugins/libpi-status.so` 尚不存在；`~/.pi/agent/extensions/pi-status.ts` 仍是 Round 2 修改前的副本（缺少 `statusDir` 缓存与 `.kv.tmp` 清理），`~/.local/share/xfce4/panel/plugins/pi-status.desktop` 与 `desktop.in` 一致。主代理安装/更新时应从 `subs/pi-extension/output/pi-status.ts` 复制扩展，并安装 `subs/xfce-panel-plugin/output/libpi-status.so`。
3. 面板内实际显示/垂直模式外观仍待主代理安装并重载面板后目视确认（本地只编译与逻辑自测，不重载面板）。

## 验证汇总（最近一次，Round 3 修复后）

- 扩展：`cd subs/pi-extension && python3 tmp/test_rpc.py` → exit 0，`OVERALL PASSED=True`；`startup_fields_ok=True`；`state_sequence=['idle','busy','idle']`；`deleted_after_exit=True`、`deleted_tmp_after_exit=True`；SIGTERM `passed=True`、`deleted_after_sigterm=True`、`deleted_tmp_after_sigterm=True`、`exit_code=143`。
- 面板：`cd subs/xfce-panel-plugin/src && make clean && make CC=gcc` → exit 0 零警告；`nm -D ../output/libpi-status.so | grep xfce_panel_module_construct` → `0000000000002f00 T xfce_panel_module_construct`；`ldd -r` 无未解析符号；`gcc -fsyntax-only -fanalyzer` exit 0；`tmp/test_pi_status`（`-O2 -Wall -Wextra` 重编）→ `ALL TESTS PASSED`；ASan/UBSan 复跑 → `ALL TESTS PASSED`，exit 0。
- 输出副本：`subs/pi-extension/output/pi-status.ts` 与 `src/pi-status.ts` 一致；`subs/xfce-panel-plugin/output/libpi-status.so` 为最新 make 产物（18:44:54）。
