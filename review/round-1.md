# 多轮审改 Round 1

审查日期：2026-12-29
审查范围：根 `PLAN.md` / `AGENTS.md`，`subs/pi-extension/{PLAN.md,AGENTS.md,src/pi-status.ts,tmp/test_rpc.py,output/,review/}`，`subs/xfce-panel-plugin/{PLAN.md,AGENTS.md,src/pi-status.c,src/pi-status.desktop.in,src/Makefile,tmp/test_pi_status.c,output/,review/}`。

审查方式：逐行通读源码/契约/测试，对照 PLAN 逐条核对；基线验证（仅读/构建/临时测试，不改系统目录）：
- `subs/xfce-panel-plugin/src`：`make clean && make CC=gcc` 零警告，`nm -D` 有 `xfce_panel_module_construct`，`ldd -r` 无未解析符号，`gcc -fanalyzer -Wall -Wextra -fsyntax-only` 无告警。
- `subs/xfce-panel-plugin`：`tmp/test_pi_status` 全通过（含重新编译版本）。
- 手工早期信号验证：`pi --mode rpc ... --extension src/pi-status.ts` 后 0.02/0.05/0.1/0.2/0.4/0.8/1.5s 发 SIGTERM，均在 1s 内退出、无状态文件残留。
- 当前 `output/pi-status.ts` 与 `src/pi-status.ts` 一致；`~/.pi/agent/extensions/pi-status.ts` 与源码一致；`~/.local/share/xfce4/panel/plugins/pi-status.desktop` 与 `desktop.in` 一致（未改系统目录）。

## 本轮发现的问题

### R1-1（LOW，文档与契约不一致）`subs/xfce-panel-plugin/PLAN.md:20-21,28,34`
- 原因：
  - 第 20 行仍写目录用 `g_build_filename(g_get_user_runtime_dir(), "pi-status", NULL)`；GLib 2.90 在 `XDG_RUNTIME_DIR` 未设置时返回 `~/.cache`（AGENTS 与 `review/test-log.md` 已记录），与根 PLAN/扩展契约 `${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status` 不一致。实际代码已正确直接读 `XDG_RUNTIME_DIR` 并回退 `/tmp/pi-status-<uid>/pi-status`，但 PLAN 未同步。
  - 第 21/34 行写文件是 GKeyFile 格式、用 `g_key_file_load_from_file` 读取；实际扩展写的是无组头纯 `key=value`，GKeyFile 直接读取会报 `Key file does not start with a group`；实现必须经 `pi_status_load_key_file()` 在内存中补 `[pi-status]\n` 后用 `g_key_file_load_from_data()`。PLAN 未反映该兼容层。
  - 第 28 行仍提 `xfce_panel_plugin_about(plugin)`；libxfce4panel-2.0 没有该函数，实际用 `gtk_show_about_dialog()`（AGENTS 已记录，PLAN 未同步）。
- 修复建议：同步更新子项目 `PLAN.md` 上述条目，使其与根契约、AGENTS 和实现一致；不改代码行为。

### R1-2（LOW，日志刷屏）`subs/xfce-panel-plugin/src/pi-status.c:282-288,301`
- 原因：`timer_cb` 每秒调用 `pi_status_plugin_ensure_monitor()`；当状态目录在首个 Pi 会话启动前不存在时，`g_file_monitor_directory()` 每秒失败一次，并在失败分支用 `g_debug()` 打印一次。默认 `g_debug` 被抑制，但开启 `G_MESSAGES_DEBUG` 后每秒刷一条日志，违背子项目 PLAN 第 35 行“目录不存在：视为离线（不报错、不刷屏日志）”。
- 修复建议：正常“目录尚不存在”情况不重复打印（例如仅在失败状态首次变化时 g_debug，或失败后记录已提示标志，成功创建后复位）；仍保留每秒重试创建 monitor 的行为。

### R1-3（MEDIUM，清理/潜在 UAF）`subs/xfce-panel-plugin/src/pi-status.c:350-367`
- 原因：`pi_status_plugin_free_data()` 只移除 timer、cancel/unref monitor、释放 `self`；没有断开 monitor 的 `changed` 信号连接，也没有断开 plugin 上以 `self` 为 user_data 的 `size-changed`/`mode-changed`/`about`/`free-data` 信号连接。正常 GLib cancel 会停止后续事件，但若 monitor 有已排队事件、或同一 plugin 的 `free-data` 被重复触发，回调会使用已释放的 `self`，造成 UAF/重复释放；这是清理路径应显式防护的竞态。
- 修复建议：`free_data` 开头先 `g_signal_handlers_disconnect_by_data(plugin, self)`（同时使重复 `free-data` 不再重入本回调）；取消 monitor 前先断开其 `changed` 处理（`g_signal_handlers_disconnect_by_func` 或 `by_data`），再 `g_file_monitor_cancel` + `g_clear_object`。

### R1-4（MEDIUM，损坏状态被误算为闲）`subs/xfce-panel-plugin/src/pi-status.c:168-174`
- 原因：对活 pid 的 `.kv` 文件，`state` 缺失或为非法值（如 `state=weird`、半截/手工损坏文件）时，`busy` 为 FALSE，但仍执行 `counts->total_count++`，被当作“一个空闲会话”。契约只允许 `busy|idle`；损坏文件应与缺 pid/解析失败文件一样被忽略，否则会把离线/无效数据误显示为“Pi 闲”。
- 修复建议：仅当 `state` 精确为 `"busy"` 或 `"idle"` 时才计入统计；否则 `g_free(state); g_free(group); g_key_file_free(key_file); continue;`。补充测试覆盖非法/缺失 `state` 且 pid 存活的情况。

### R1-5（LOW，测试覆盖/健壮性）`subs/xfce-panel-plugin/tmp/test_pi_status.c`
- 原因：
  - 没有覆盖 `.kv.tmp` 临时文件必须被忽略（扩展原子写会短暂出现 `<pid>.kv.tmp`），也没有覆盖 R1-4 的非法/缺失 `state`。
  - `dead_pid()` 未处理 `fork()` 失败（返回 -1）；若 fork 失败，`pi_status_pid_is_alive(-1)` 仍为 false，测试会误通过“dead pid ignored”断言。
- 修复建议：fork 失败时记录 failure 并返回明确失败；新增 `*.kv.tmp` 忽略测试与非法/缺失 `state` 忽略测试，并确保清理临时文件。

### R1-6（LOW，测试脚本可重复性）`subs/pi-extension/tmp/test_rpc.py:... main()`
- 原因：脚本只 `mkdtemp`/`mkdir` 后记录 `tmp/rpc-test` 现有条目，不清理该专用空 cwd；AGENTS/PLAN 依赖其为空目录，若上次运行残留文件会影响测试可重复性。任务也要求测试前该目录为空。
- 修复建议：在 `main()` 开始重建自己的 `tmp/rpc-test`（仅在确认路径位于本子项目 `tmp/` 下时清理再 `mkdir`），并在日志记录；不改状态目录中其它进程文件。

## 上轮问题核查
本轮为首轮，无上轮问题。

## 修复与复测（Round 1 集中修复后）

已修复项：R1-1 至 R1-6。

| 编号 | 修改文件 | 修复内容 | 状态 |
|---|---|---|---|
| R1-1 | `subs/xfce-panel-plugin/PLAN.md` | 同步状态目录（直接读 `XDG_RUNTIME_DIR` + 回退）、无组头文件读取兼容层、`gtk_show_about_dialog`、仅 `busy`/`idle` 计入统计、`free-data` 断开信号等描述 | 已修 |
| R1-2 | `subs/xfce-panel-plugin/src/pi-status.c` | 增加 `monitor_failure_logged`，monitor 创建失败仅在首次提示一次（g_debug），成功创建后复位，避免每秒失败日志刷屏 | 已修 |
| R1-3 | `subs/xfce-panel-plugin/src/pi-status.c` | `free_data` 增加 `self` 空检查、`g_signal_handlers_disconnect_by_data(plugin, self)`、取消 monitor 前 `g_signal_handlers_disconnect_by_func(monitor, ..., self)` | 已修 |
| R1-4 | `subs/xfce-panel-plugin/src/pi-status.c` | 仅在 `state` 精确为 `busy` 或 `idle` 时计入统计；缺失/非法 state 的活 pid 文件被忽略 | 已修 |
| R1-5 | `subs/xfce-panel-plugin/tmp/test_pi_status.c` | `dead_pid()` 处理 fork 失败；新增 `live-busy.kv.tmp`、`bad-state.kv`、`missing-state.kv` 忽略测试并清理 | 已修 |
| R1-6 | `subs/pi-extension/tmp/test_rpc.py` | `main()` 开始重建专用空目录 `tmp/rpc-test` 并记录清理 | 已修 |

### 复测命令与结果

面板：
```
cd subs/xfce-panel-plugin/src && make clean && make CC=gcc
# exit 0，零警告
nm -D ../output/libpi-status.so | grep xfce_panel_module_construct
# 0000000000002f00 T xfce_panel_module_construct
ldd -r ../output/libpi-status.so 2>&1 | grep -iE "undefined|not found"
# 无输出
cd subs/xfce-panel-plugin
gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0)
# exit 0，零警告
./tmp/test_pi_status "$PWD/tmp"
# ALL TESTS PASSED（新增 ok tmp/bad state ignored busy_count=1 / total_count=2）
```
另有 `gcc -fsyntax-only -fanalyzer -Wall -Wextra` exit 0 无告警。

扩展：
```
cd subs/pi-extension && python3 tmp/test_rpc.py
# rpc-test-exit=0，OVERALL PASSED=True
# state_sequence=['idle','busy','idle']，deleted_after_exit=True
# sigterm={'passed': True, 'startup_idle': True, 'exit_code': 143, 'deleted_after_sigterm': True}
```
测试后 `/run/user/1000/pi-status` 仅剩其它 Pi 进程的 `435143.kv`、`435345.kv`，无本次测试 pid（437599/437617）残留。

输出副本：`subs/pi-extension/output/pi-status.ts` 与 `src/pi-status.ts` 一致（本轮未改扩展源码）；`subs/xfce-panel-plugin/output/libpi-status.so` 已由 make 重建。

子项目 review 记录：已同步追加到 `subs/pi-extension/review/test-log.md` 与 `subs/xfce-panel-plugin/review/test-log.md` 的 Round 1 小节。
