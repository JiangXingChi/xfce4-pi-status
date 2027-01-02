# xfce-panel-plugin 测试记录

日期：2026-12-29（本机环境）
环境：xfce4-panel 4.20.9、GTK 3.24.52、GLib 2.90.3、gcc 16.2.1

## 1. 编译（零警告）

命令：
```
cd subs/xfce-panel-plugin/src && make clean && make CC=gcc
```

输出（exit 0，无任何 warning）：
```
rm -f ../output/libpi-status.so
mkdir -p ../output && gcc -O2 -Wall -Wextra -fPIC -I/usr/include/xfce4/libxfce4panel-2.0 -I/usr/include/xfce4/libxfce4ui-2 -I/usr/include/xfce4 -I/usr/include/gtk-3.0 ... -o ../output/libpi-status.so pi-status.c -shared -lxfce4panel-2.0 -lxfce4util -lgtk-3 ... -lglib-2.0
```

产物：`output/libpi-status.so`（22912 字节）。

注：`Makefile` 中 `CC ?= gcc` 在 GNU make 下不会覆盖内置默认 `cc`（本机 `cc` 即 gcc）；上面显式 `CC=gcc` 验证过，两者均零警告。

## 2. 符号与依赖检查

```
$ nm -D output/libpi-status.so | grep xfce_panel_module_construct
0000000000002e60 T xfce_panel_module_construct

$ ldd -r output/libpi-status.so 2>&1 | grep -iE "undefined|not found"
（无输出，exit 1 → 无未解析符号）
```

`ldd` 确认链接到 `libxfce4panel-2.0.so.4`、`libgtk-3.so.0`、`libglib-2.0.so.0` 等，均有对应库路径，无 `not found`。

## 3. 逻辑自测

测试程序：`tmp/test_pi_status.c`（直接 `#include "../src/pi-status.c"` 以测试 static 聚合/格式化函数，不依赖面板实例；测试目录用 `tmp/pi-status-test-XXXXXX`，只创建并删除自己的临时文件，不触碰 `/run/user/1000/pi-status` 或其它文件）。

编译与运行：
```
cd subs/xfce-panel-plugin
gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c \
    $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0)
./tmp/test_pi_status "$PWD/tmp"
```

结果（exit 0，`ALL TESTS PASSED`）：
```
ok   missing dir busy_count = 0
ok   missing dir total_count = 0
ok   NULL dir total_count = 0
test dir: /home/teacat/Agent/Core/应用/Pi状态面板/subs/xfce-panel-plugin/tmp/pi-status-test-MZT003
ok   get_dir with XDG_RUNTIME_DIR = '/run/user/1000/pi-status'
ok   get_dir fallback = '/tmp/pi-status-1000/pi-status'
ok   get_dir empty XDG_RUNTIME_DIR = '/tmp/pi-status-1000/pi-status'
ok   live pid 431720 alive
ok   dead pid 431721 ignored
ok   pid 0 / -1 rejected
ok   busy icon = 'media-record-symbolic'
ok   busy kind = 2 (BUSY)
ok   busy tooltip = 'Pi：工作中 2 / 共 3 个会话'
ok   idle icon = 'media-playback-pause-symbolic'
ok   idle kind = 1 (IDLE)
ok   idle tooltip = 'Pi：空闲，共 2 个会话'
ok   offline icon = 'media-playback-stop-symbolic'
ok   offline kind = 0 (OFFLINE)
ok   offline tooltip = 'Pi：没有运行中的会话'
ok   one busy session = 1
ok   one total session = 1
ok   busy + idle busy_count = 1
ok   busy + idle total_count = 2
ok   stale pid busy_count = 1
ok   stale pid total_count = 2
ok   invalid files ignored busy_count = 1
ok   invalid files ignored total_count = 2
ok   grouped busy_count = 2
ok   grouped total_count = 3
ok   busy->idle busy_count = 1
ok   busy->idle total_count = 3
ok   empty dir busy_count = 0
ok   empty dir total_count = 0
ALL TESTS PASSED
```

覆盖点：
- 目录不存在 / NULL：不崩溃，统计为 0（离线）
- 活会话（用测试进程自身 pid）：`busy`、`idle` 分别正确计数
- 陈旧 pid（fork 后已退出的子进程 pid）：被 `/proc/<pid>` 过滤
- 非 `.kv` 文件、格式损坏文件、缺 `pid` 文件：忽略
- `busy` → `idle` 重写后计数更新
- 三种状态的图标名、label 文本、tooltip 文本精确匹配 PLAN
- 状态目录：`XDG_RUNTIME_DIR=/run/user/1000` → `/run/user/1000/pi-status`；未设/为空 → `/tmp/pi-status-1000/pi-status`
- 测试结束后临时目录与文件全部删除（已确认 `tmp/` 下只剩 `test_pi_status` 与 `test_pi_status.c`）

### ASan/UBSan 复跑

```
gcc -g -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -Wall -Wextra \
    -o /tmp/test_pi_status_asan tmp/test_pi_status.c \
    $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0)
ASAN_OPTIONS=detect_leaks=1 /tmp/test_pi_status_asan "$PWD/tmp"
```

结果：`ALL TESTS PASSED`，exit 0，无 ASan/UBSan 报错、无泄漏报告（临时可执行已删除）。

## 4. 与 PLAN 的偏差 / 实现说明

1. **状态目录回退路径**：子项目 PLAN 写“`g_get_user_runtime_dir()` … 若结果为空再回退 `/tmp/pi-status-<uid>`”。实测 GLib 2.90 在 `XDG_RUNTIME_DIR` 未设置时 `g_get_user_runtime_dir()` 返回 `~/.cache` 而非空；而根 PLAN 契约与已实现的 `pi-extension/src/pi-status.ts` 都是 `${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status`。为与扩展实际写入路径一致，插件直接读 `XDG_RUNTIME_DIR`，未设/为空时回退 `/tmp/pi-status-<uid>/pi-status`。本机 `XDG_RUNTIME_DIR=/run/user/1000`，主路径为 `/run/user/1000/pi-status`，与契约一致。
2. **GKeyFile 组头**：`pi-extension` 写的是无组头的纯 `key=value` 行，而 GKeyFile 要求文件以 `[group]` 开头（实测 `g_key_file_load_from_file` 会报 `Key file does not start with a group`）。插件读取时若首个非空白字符不是 `[`，则在内存中补 `[pi-status]\n` 再交给 `g_key_file_load_from_data`；若文件已带组头也照常解析。两种格式均有测试覆盖。
3. **about 信号**：libxfce4panel-2.0 头文件里没有 `xfce_panel_plugin_about()` 函数，改为 `xfce_panel_plugin_menu_show_about()` + 连接 `about` 信号，回调里调用 `gtk_show_about_dialog()`（仅用户点菜单时弹出，无配置对话框）。

## 5. 未做的验证（留给主代理安装后）

- 未安装 `.so` 到 `/usr/lib/xfce4/panel/plugins/`，未复制 desktop 到 `~/.local/share/xfce4/panel/plugins/`
- 未重载或修改运行中的 xfce4-panel / xfconf 配置
- 未做面板内实际显示/截图/目视确认（忙/闲/离线切换、垂直模式只显示图标）
- 2026-12-29 红绿灯改版：显示改为 Cairo 自绘竖排三灯（红=离线、黄=闲、绿=忙），面板无文字；`test_format` 改为断言 `PiStatusKind` 与 tooltip，复测 `ALL TESTS PASSED`；面板三态实测见 `review/traffic-light.png`

## 多轮审改 Round 1 复测（2026-12-29 18:38）

- 问题记录：`../../review/round-1.md`（R1-1 PLAN 同步；R1-2 monitor 失败日志只提示一次；R1-3 free-data 断开 plugin/monitor 信号；R1-4 仅 busy/idle 计入统计；R1-5 测试补充 fork 失败与 `.kv.tmp`/非法 state 用例）。
- 注：上文第 4 节记录的 PLAN 偏差（`g_get_user_runtime_dir`、GKeyFile 组头、about 函数）已在 Round 1 同步修正到 `PLAN.md`，实现行为未变。
- 命令与结果：
  - `cd src && make clean && make CC=gcc` → exit 0，零警告。
  - `nm -D ../output/libpi-status.so | grep xfce_panel_module_construct` → `0000000000002f00 T xfce_panel_module_construct`。
  - `ldd -r ../output/libpi-status.so 2>&1 | grep -iE "undefined|not found"` → 无输出。
  - `gcc -fsyntax-only -fanalyzer -Wall -Wextra -fPIC $(pkg-config --cflags libxfce4panel-2.0 gtk+-3.0 glib-2.0) pi-status.c` → exit 0 无告警。
  - 重新编译 `tmp/test_pi_status`（`-O2 -Wall -Wextra`，exit 0 零警告）并运行 `./tmp/test_pi_status "$PWD/tmp"` → `ALL TESTS PASSED`；新增 `ok tmp/bad state ignored busy_count = 1`、`ok tmp/bad state ignored total_count = 2`。
- `output/libpi-status.so` 为上述 make 重建产物。

## 多轮审改 Round 2 复测（2026-12-29 18:42）

- 问题记录：`../../review/round-2.md`（R2-2 PLAN 中 Makefile `clean`/`.PHONY` 片段修正；面板源码本轮未改）。
- 命令与结果：
  - `cd src && make clean && make CC=gcc` → exit 0，零警告；`nm -D ../output/libpi-status.so | grep xfce_panel_module_construct` → `0000000000002f00 T xfce_panel_module_construct`；`ldd -r` 无未解析符号；`gcc -fsyntax-only -fanalyzer -Wall -Wextra` exit 0。
  - `tmp/test_pi_status` 重编（零警告）并运行 → `ALL TESTS PASSED`（含 `tmp/bad state ignored` 与 `grouped` 等检查）。

## 多轮审改 Round 3 复测（2026-12-29 18:45）

- 问题记录：`../../review/round-3.md`（本轮只改扩展测试脚本，面板源码未改；按流程重跑面板验证）。
- 命令与结果：
  - `cd src && make clean && make CC=gcc` → exit 0，零警告；`nm -D ../output/libpi-status.so | grep xfce_panel_module_construct` → `0000000000002f00 T xfce_panel_module_construct`；`ldd -r` 无未解析符号；`gcc -fsyntax-only -fanalyzer -Wall -Wextra` exit 0。
  - `tmp/test_pi_status` 重编并运行 → `ALL TESTS PASSED`；ASan/UBSan 重跑 → `ALL TESTS PASSED`（exit 0，无告警/泄漏）。

## 多轮审改 Round 4（2026-12-29，最终零发现轮）

- 详见 `../../review/round-4.md`：逐项复核 Round 3 已修复，整轮无新发现；以 Round 3 18:45 复测为最终验证结果。

## 优化/仓库包装复测（2026-12-29 19:16）

- 源码改动：仅头部增加 SPDX MIT / 版权行与少量说明注释、移除 draw 回调中多余的 `(void) tooltip;`；绘制、tooltip、扫描、monitor、清理逻辑与显示行为均未改。
- 命令与结果：
  - `cd subs/xfce-panel-plugin/src && make clean && make CC=gcc` → exit 0，零警告（grep warning/error 无匹配）。
  - `nm -D ../output/libpi-status.so | grep xfce_panel_module_construct` → `00000000000033d0 T xfce_panel_module_construct`。
  - `ldd -r ../output/libpi-status.so 2>&1 | grep -iE "undefined|not found"` → 无输出。
  - `gcc -fsyntax-only -fanalyzer -Wall -Wextra -fPIC ... pi-status.c` → exit 0 无告警。
  - `gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c ... && ./tmp/test_pi_status "$PWD/tmp"` → exit 0，`ALL TESTS PASSED`（33 项 ok）。
  - ASan/UBSan 重跑（临时 `/tmp/test_pi_status_asan`，已删除）→ exit 0，`ALL TESTS PASSED`，无 ASan/UBSan/泄漏报告。
  - `output/libpi-status.so` 为上述 `make` 最新产物（19:16）。

## 2027-01-02 两灯改版

- 显示改为竖排两灯：上绿＝忙、下黄＝闲；离线（无会话）时两灯都熄灭；`PiStatusKind` 与 tooltip 文案不变。
- 初始尺寸 18×24；`make clean && make CC=gcc` 零警告，`nm -D` 导出 `xfce_panel_module_construct`，`ldd -r` 无未解析符号，`-fanalyzer` 通过。
- `tmp/test_pi_status`（`-O2 -Wall -Wextra`）与 ASan/UBSan 复跑均 `ALL TESTS PASSED`。
- 源码许可证头改为 `SPDX-License-Identifier: LicenseRef-MITNC-1.1`。
- 安装并重载面板后实拍 `review/two-lamps.png`（忙绿灯/闲黄灯）。
