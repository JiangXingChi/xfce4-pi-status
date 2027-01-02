# xfce-panel-plugin AGENTS.md

## 项目
Xfce 4.20 外挂面板插件（GTK3 + libxfce4panel-2.0），读取 `pi-extension` 写的状态文件，显示本机 Pi 的忙/闲/离线。无配置项、无点击弹窗。

## 文件
```
subs/xfce-panel-plugin/
├── src/pi-status.c           # 插件源码 + 聚合/格式化逻辑（头部含 SPDX LicenseRef-MITNC-1.1 与版权行）
├── src/pi-status.desktop.in  # 插件描述文件（安装时改名为 pi-status.desktop）
├── src/Makefile              # gcc + pkg-config，产物 ../output/libpi-status.so
├── output/libpi-status.so    # 本地编译产物（.gitignore 忽略，由 make 重新生成）
├── tmp/test_pi_status.c      # 逻辑自测程序（include ../src/pi-status.c，已保留入库）
├── review/test-log.md        # 编译/符号/自测记录
├── PLAN.md
└── AGENTS.md
```

## 构建
```bash
cd subs/xfce-panel-plugin/src
make            # 产物 ../output/libpi-status.so
make clean
```
依赖 pkg-config 包：`libxfce4panel-2.0 gtk+-3.0 glib-2.0`。要求 `-Wall -Wextra` 零警告。

## 自测
```bash
cd subs/xfce-panel-plugin
gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c \
    $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0)
./tmp/test_pi_status "$PWD/tmp"
```
测试只在 `tmp/pi-status-test-XXXXXX` 里创建/删除自己的文件，不触碰 `/run/user/1000/pi-status` 和其它文件。测试程序用 `#include "../src/pi-status.c"` 直接调用 static 的 `pi_status_scan_dir` / `pi_status_format` / `pi_status_get_dir` 等，不依赖面板实例。

## 安装（主代理统一执行，子代理不要动）
- 推荐用根目录 `/home/teacat/Agent/Core/应用/Pi状态面板/install.sh`：先 `--dry-run` 看步骤，再实际运行；脚本编译并安装下列文件，不修改 xfconf，不重启面板，支持 `--help`；`uninstall.sh` 反向删除
- `.so` → `/usr/lib/xfce4/panel/plugins/libpi-status.so`（需 sudo）
- `pi-status.desktop.in` → `/usr/share/xfce4/panel/plugins/pi-status.desktop`（root:root 644）
- 本会话 `xfce4-panel -r` 不可靠；实测结束旧面板进程后由 xfce4-session 自动拉起（也可 `setsid xfce4-panel`）；加插件前先备份 `xfconf-query -c xfce4-panel -l -v`
- 实测端到端：面板显示竖排两灯（上绿=忙、下黄=闲，离线两灯都熄灭），无面板文字，数字在 tooltip；旧三灯截图见 `review/traffic-light.png`，两灯截图见 `review/two-lamps.png`
- 不要安装到系统目录/重载面板，除非任务明确要求

## 状态文件契约
- 目录：`${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status`（本机 `/run/user/1000/pi-status`）
- 文件：`<pid>.kv`，纯 `key=value` 行（`state=busy|idle`、`pid`、`cwd`、`session`、`updated`），扩展端原子 rename 写入
- 只统计 `/proc/<pid>` 存在的会话；目录不存在视为离线

## API 要点（libxfce4panel-2.0 / 4.20.9）
- `XFCE_PANEL_PLUGIN_REGISTER(pi_status_construct)` 展开后导出 `xfce_panel_module_construct`；模块名 `pi-status` 对应 `libpi-status.so`；desktop 里 `X-XFCE-Module=pi-status`、`X-XFCE-API=2.0`、`X-XFCE-Internal=false`
- 构造里 `gtk_container_add(GTK_CONTAINER(plugin), area)` + `xfce_panel_plugin_add_action_widget(plugin, area)`（XfcePanelPlugin 本身是 GtkEventBox）；`area` 为 `GtkDrawingArea`，"draw" 回调用 Cairo 根据 allocation 自绘竖排两灯
- `size-changed` 回调重绘并返回 `TRUE`；`mode-changed` 回调第二参数是 `XfcePanelPluginMode`（HORIZONTAL / VERTICAL / DESKBAR），当前只记录模式并重绘（两灯始终竖排）
- `free-data` 回调里必须移除 timer（`g_clear_handle_id(&id, g_source_remove)`）、`g_file_monitor_cancel()` + `g_clear_object()`、释放状态结构
- 刷新：`g_timeout_add_seconds(1, ...)` 全量扫描 + `GFileMonitor` 监听状态目录立即重扫；状态目录在首个 Pi 会话启动前可能不存在，monitor 创建失败不报错，timer 回调里按需重试
- 菜单只有 `xfce_panel_plugin_menu_show_about(plugin)` + `about` 信号；libxfce4panel-2.0 **没有** `xfce_panel_plugin_about()`，回调里用 `gtk_show_about_dialog(NULL, ...)`
- 不读写 xfconf，不调用 `xfce_panel_plugin_menu_show_configure`

## 坑
- **GKeyFile 必须有组头**：`g_key_file_load_from_file()` 读纯 `key=value` 会失败（`Key file does not start with a group`）。`pi-status_load_key_file()` 会在内存中给无组头文件补 `[pi-status]\n` 再 `g_key_file_load_from_data()`，同时兼容已带组头的文件
- `g_key_file_get_start_group()` 返回**新分配**的字符串（`G_GNUC_MALLOC`），用完要 `g_free()`
- `g_get_user_runtime_dir()` 在 `XDG_RUNTIME_DIR` 未设置时返回 `~/.cache`（实测 GLib 2.90），不是空；要匹配扩展契约必须直接读 `XDG_RUNTIME_DIR`，回退 `/tmp/pi-status-<uid>/pi-status`
- `g_mkdtemp_full()` 返回的就是传入 template 的指针本身，不要先 `g_free(tmpl)` 再使用返回值（会 double free）
- 2026-12-29 起不用主题图标/文本：Cairo 自绘竖排灯，GtkDrawingArea `draw` 回调按 allocation 自适应尺寸；`PiStatusKind` 仍区分三态，`pi_status_format()` 只返回 kind + tooltip
- 2027-01-02 起改为竖排两灯（上绿忙、下黄闲，离线两灯都熄灭），初始尺寸 18×24；枚举保留 OFFLINE 只为 tooltip 与测试兼容
- tooltip 固定格式：`Pi：工作中 N / 共 M 个会话`、`Pi：空闲，共 M 个会话`、`Pi：没有运行中的会话`（面板本身不显示数字/文字）
- 不要在 `src/` 里用 meson（本机无 meson，PLAN 要求 Makefile + gcc）
