# Pi 状态面板

在 Xfce 面板上用竖排两盏灯显示本机 Pi（pi-coding-agent）会话状态的轻量工具，由两个部分组成：

- **Pi 扩展**（`subs/pi-extension/`）：监听 Pi 生命周期事件，把当前进程的忙/闲状态写入状态文件。
- **Xfce 面板插件**（`subs/xfce-panel-plugin/`）：读取状态文件，在面板上自绘两灯。

面板上不显示任何文字或数字，会话数量只在鼠标悬停 tooltip 中显示。无配置项、无配置弹窗，保留 about 菜单。

![两灯状态](review/two-lamps.png)

（上绿 = 忙，下黄 = 闲；离线时两灯都熄灭。QQ/微信常驻会话让 Pi 几乎一直在线，故不再画红灯。截图来自本机 Xfce 4.20 实测。）

## 功能

- 三种状态：忙（至少 1 个 Pi 会话在跑 agent）、闲（有 Pi 会话但都不在跑）、离线（没有存活的 Pi 会话）。
- 面板自绘竖排两灯（绿、黄）：暗灯保留对应颜色低透明度，亮灯使用径向渐变和光晕；离线（没有存活的 Pi 会话）时两灯都熄灭。
- tooltip 文案：
  - `Pi：工作中 N / 共 M 个会话`
  - `Pi：空闲，共 M 个会话`
  - `Pi：没有运行中的会话`
- 面板插件每秒全量扫描状态目录，并用 `GFileMonitor` 监视目录变化触发立即重扫；按 `/proc/<pid>` 过滤陈旧状态文件。
- 状态目录尚未创建（还没有 Pi 会话）时视为离线，不报错、不刷屏日志。
- 扩展只用 Node 内置模块，所有文件操作失败都不会影响 Pi 主流程；状态文件原子写入（临时文件 + `rename`）。

## 项目结构

```
Pi状态面板/
├── README.md
├── LICENSE                    # MITNC-1.1
├── AGENTS.md / PLAN.md        # 开发约定与计划
├── install.sh / uninstall.sh  # 本机安装/卸载脚本（不修改 xfconf）
├── review/                    # 安装/验证记录与截图
└── subs/
    ├── pi-extension/          # Pi 扩展（单文件 TypeScript，无 npm 依赖）
    │   ├── src/pi-status.ts
    │   ├── tmp/test_rpc.py    # RPC 自动化测试
    │   ├── review/test-log.md
    │   ├── PLAN.md / AGENTS.md
    │   └── output/            # 本地安装副本（已 gitignore，可由安装脚本重新生成）
    └── xfce-panel-plugin/     # Xfce 4.20 外挂面板插件（GTK3 + Cairo）
        ├── src/pi-status.c
        ├── src/pi-status.desktop.in
        ├── src/Makefile
        ├── tmp/test_pi_status.c  # 逻辑自测程序
        ├── review/test-log.md
        ├── PLAN.md / AGENTS.md
        └── output/            # 本地编译产物 libpi-status.so（已 gitignore）
```

## 状态协议

- 状态目录：`${XDG_RUNTIME_DIR:-/tmp/pi-status-<uid>}/pi-status`（例如 `/run/user/1000/pi-status`）
- 每个 Pi 进程一个文件：`<pid>.kv`（目录权限 0700，文件权限 0600），内容为无组头的纯 `key=value` 行：

  ```
  state=busy        # busy | idle
  pid=12345
  cwd=/home/user/project
  session=<sessionId>
  updated=<unix 毫秒>
  ```

- 原子写入：先写 `<pid>.kv.tmp`，再 `rename` 为 `<pid>.kv`。
- 事件映射：`session_start` → `idle`；`agent_start` → `busy`；`agent_settled` → `idle`；`session_shutdown`、进程退出、SIGINT/SIGTERM/SIGHUP → 删除 `<pid>.kv` 与 `<pid>.kv.tmp`。
- 读取端兼容带 `[group]` 组头的 key file；忽略非 `.kv`、`.kv.tmp`、损坏文件、非 `busy`/`idle` 状态和 `/proc/<pid>` 不存在的会话。

## 安装

依赖：Pi CLI、Node（运行扩展）、GCC、GNU make、pkg-config，以及 pkg-config 包 `libxfce4panel-2.0 gtk+-3.0 glib-2.0`（开发头文件）。本机在 Xfce 4.20.9 / GTK 3.24 / GLib 2.90 / gcc 16.2 上验证。

```bash
./install.sh --dry-run   # 只打印将执行的操作，不写入、不调用 sudo
./install.sh             # 实际安装（写入系统目录时会调用 sudo）
```

脚本做两件事：

1. 复制 `subs/pi-extension/src/pi-status.ts` 到 `~/.pi/agent/extensions/pi-status.ts`；
2. 编译面板插件，并安装：
   - `libpi-status.so` → `/usr/lib/xfce4/panel/plugins/libpi-status.so`
   - `pi-status.desktop` → `/usr/share/xfce4/panel/plugins/pi-status.desktop`

脚本可重复运行；**不会**修改 xfconf 面板配置，也**不会**重启面板。安装后手动完成：

1. 新开 Pi 会话，或在 Pi 中执行 `/reload`，让扩展生效；
2. 在 Xfce 面板首选项里添加新项「Pi 状态」，或用 `xfconf-query` 把插件 id 加入 `panel-1/plugin-ids`；
3. 重启面板（本机实测结束旧 `xfce4-panel` 进程后由 `xfce4-session` 拉起即可）。

手动安装等价命令：

```bash
install -D -m 0644 subs/pi-extension/src/pi-status.ts ~/.pi/agent/extensions/pi-status.ts
make -C subs/xfce-panel-plugin/src CC=gcc
sudo install -D -m 0755 subs/xfce-panel-plugin/output/libpi-status.so /usr/lib/xfce4/panel/plugins/libpi-status.so
sudo install -D -m 0644 subs/xfce-panel-plugin/src/pi-status.desktop.in /usr/share/xfce4/panel/plugins/pi-status.desktop
```

## 卸载

```bash
./uninstall.sh --dry-run
./uninstall.sh
```

删除已安装的扩展、`.so` 和 `.desktop` 文件（系统目录需要 sudo）。脚本**不会**修改 xfconf 面板配置；如面板上仍显示该插件，请在面板首选项里移除对应项或手动编辑 `panel-1/plugin-ids`，然后重启面板。

## 构建与测试

扩展（需要可用的 Pi CLI 和模型配置）：

```bash
cd subs/pi-extension
python3 tmp/test_rpc.py
# 结果见 tmp/test-result.json 的 overall_passed 与 tmp/test-run.log
```

面板插件：

```bash
cd subs/xfce-panel-plugin/src
make clean && make CC=gcc
# 零警告要求：-Wall -Wextra
nm -D ../output/libpi-status.so | grep xfce_panel_module_construct

cd ..   # subs/xfce-panel-plugin
gcc -O2 -Wall -Wextra -o tmp/test_pi_status tmp/test_pi_status.c \
    $(pkg-config --cflags --libs libxfce4panel-2.0 gtk+-3.0 glib-2.0)
./tmp/test_pi_status "$PWD/tmp"
# 预期输出 ALL TESTS PASSED
```

安装脚本检查：

```bash
bash -n install.sh uninstall.sh
./install.sh --help
./install.sh --dry-run
```

测试脚本只清理自己启动的 Pi 子进程对应的 `<pid>.kv`，不会清空状态目录或改动其它 Pi 进程。`tmp/`、`output/`、`*.so` 等本地产物已在 `.gitignore` 中忽略。

## 已知限制

- 读取端按契约只检查 `/proc/<pid>` 是否存在来过滤陈旧文件；若 Pi 被 `SIGKILL` 留下状态文件且该 pid 之后被无关进程复用，在该进程存活期间可能被误计。
- 安装路径沿用本机验证过的 `/usr/lib/xfce4/panel/plugins/` 与 `/usr/share/xfce4/panel/plugins/`；不同发行版的插件目录可能不同，需按需调整。
- 详细安装/端到端记录见 `review/install-verification.md`，多轮审改记录见 `review/round-*.md`。

## 许可

MITNC-1.1，见 [LICENSE](LICENSE)。Copyright (c) 2026 JiangXingChi.
