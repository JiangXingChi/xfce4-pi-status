# xfce-panel-plugin 子项目 计划 v1

## 目标
写一个 Xfce 4.20 外挂面板插件（GTK3 + libxfce4panel-2.0），读取 Pi 扩展写的状态文件，在面板用竖排两盏灯（绿/黄）显示 Pi 的忙闲状态（会话数量只在 tooltip）。

## 文件
```
subs/xfce-panel-plugin/
├── src/pi-status.c               # 插件源码 + 聚合/格式化逻辑（头部 SPDX LicenseRef-MITNC-1.1 / 版权行）
├── src/pi-status.desktop.in      # 插件描述文件（安装时改名为 pi-status.desktop）
├── src/Makefile                  # gcc + pkg-config，产物 ../output/libpi-status.so
├── output/libpi-status.so        # 编译产物（本地副本，.gitignore 忽略，由 make 重新生成）
├── review/                       # 审查/测试记录
├── tmp/                          # 假状态文件测试用（仅 test_pi_status.c 保留入库）
├── PLAN.md
└── AGENTS.md
```

安装：根目录 `install.sh` 编译并安装 `.so` 与 `.desktop`（需要时 sudo，支持 `--dry-run`）；`uninstall.sh` 删除已安装文件；两者不修改 xfconf 面板配置。

## 状态文件契约（见 ../pi-extension/PLAN.md）
- 目录：直接读取环境变量 `XDG_RUNTIME_DIR`（非空时）拼 `pi-status`；未设置或为空时回退 `/tmp/pi-status-<uid>/pi-status`（与根 PLAN 及 `pi-extension` 一致；不用 `g_get_user_runtime_dir()`，因为 GLib 2.90 在 `XDG_RUNTIME_DIR` 未设置时返回 `~/.cache`）
- 文件：`<pid>.kv`，扩展写入无组头的纯 `key=value` 行（`state=busy|idle`、`pid=...`、`cwd=...`、`session=...`、`updated=...`）；读取时 `pi_status_load_key_file()` 在内存中为无组头文件补 `[pi-status]` 组头后再交给 GLib GKeyFile 解析，同时兼容已带组头的文件
- 只统计 `/proc/<pid>` 存在的会话；陈旧文件忽略（不要求删除，写测试时注意）。

## 插件实现
- `XFCE_PANEL_PLUGIN_REGISTER (pi_status_construct)`，模块名 `pi-status` → `libpi-status.so`。
- 构造：
  - 创建 GtkDrawingArea（初始尺寸 18×24，"draw" 回调里用 Cairo 自绘竖排两灯）；`gtk_container_add(GTK_CONTAINER(plugin), area)`；`xfce_panel_plugin_add_action_widget(plugin, area)`（无点击动作，仅保证 tooltip/事件正常）；`gtk_widget_set_has_tooltip(area, TRUE)`
  - `xfce_panel_plugin_menu_show_about(plugin)`；接 `about` 信号，回调里用 `gtk_show_about_dialog(NULL, ...)`（libxfce4panel-2.0 没有 `xfce_panel_plugin_about()`）。
  - 接 `size-changed`（重绘并返回 TRUE）、`mode-changed`（记录模式并重绘；两灯始终竖排）、`free-data`（断开 plugin/monitor 信号、移除 source、取消 monitor、释放状态结构）。
  - 不读写 xfconf，无配置项。
- 数据刷新：
  - 1 秒 `g_timeout_add_seconds(1, ...)` 全量扫描目录；
  - `GFileMonitor` monitor 目录变化也触发立即重扫（monitor 回调里调用同一个 refresh 函数；注意 refresh 在 GTK 主线程做）；
  - 扫描：`g_dir_open(dir)`，只处理 `.kv` 结尾；`pi_status_load_key_file()`（`g_file_get_contents` + 补组头 + `g_key_file_load_from_data`）；解析 `pid`、`state`（仅 `busy`/`idle` 计入）；`g_file_test("/proc/<pid>", G_FILE_TEST_EXISTS)` 判断存活；统计 `busy_count` 与 `total_count`。
  - 目录不存在：视为离线（不报错、不刷屏日志）。
- 显示规则（2027-01-02 由三灯红绿灯改为两灯）：
  - 面板上用 Cairo 自绘竖排两灯（GtkDrawingArea，18×24 起），外壳深色圆角，未点亮灯用对应颜色低透明度，亮灯用径向渐变 + 光晕
  - 灯序（上到下）：绿＝忙（`busy_count > 0`）、黄＝闲（有会话但都不忙）；离线（无会话）时两灯都熄灭（因 QQ/微信常驻会话让 Pi 几乎总在线，不再画红灯）
  - 面板上不显示任何文字/数字；数字只在 tooltip 里
  - tooltip：`Pi：工作中 N / 共 M 个会话` / `Pi：空闲，共 M 个会话` / `Pi：没有运行中的会话`
  - `mode-changed` / `size-changed` 只触发重绘（两灯始终竖排，按 allocation 自适应尺寸）。
- 代码风格：C99、GLib 内存管理规范、无编译警告（`-Wall -Wextra`）；日志用 `g_message`/`g_debug`，不刷屏。
- Makefile：
  ```make
  CC ?= gcc
  PKGS = libxfce4panel-2.0 gtk+-3.0 glib-2.0
  CFLAGS ?= -O2 -Wall -Wextra -fPIC $(shell pkg-config --cflags $(PKGS))
  LDFLAGS ?= -shared $(shell pkg-config --libs $(PKGS))
  all: ../output/libpi-status.so
  ../output/libpi-status.so: pi-status.c
  	mkdir -p ../output && $(CC) $(CFLAGS) -o $@ $< $(LDFLAGS)
  clean:
  	rm -f ../output/libpi-status.so
  .PHONY: all clean
  ```
  （路径按 src/ 下运行 make：产物 `../output/libpi-status.so`）
- desktop 文件 `pi-status.desktop.in`：
  ```
  [Xfce Panel]
  Type=X-XFCE-PanelPlugin
  Encoding=UTF-8
  Name=Pi 状态
  Comment=显示 Pi 的工作状态
  Icon=utilities-system-monitor
  X-XFCE-Module=pi-status
  X-XFCE-Internal=false
  X-XFCE-API=2.0
  ```

## 验收
1. `cd src && make` 零警告（-Wall -Wextra），产物 `output/libpi-status.so`。
2. `nm -D output/libpi-status.so | grep xfce_panel_module_construct` 有定义；`ldd` 无未解析库。
3. 代码自查：无内存泄漏/越界（GKeyFile、GList、GError 释放正确）；`free-data` 清理 timer + monitor 并断开相关信号。
4. 不安装到系统目录（主代理统一安装与重载面板）；本地只编译。
5. 可在 `review/` 记录编译输出与符号检查结果。
