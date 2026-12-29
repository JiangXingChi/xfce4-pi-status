# Pi 状态面板 计划 v2

## 目标
Xfce 面板上实时显示本机 Pi（pi-coding-agent）的忙闲状态与数量（最简方案）：
- 忙：至少 1 个 Pi 会话正在跑 agent
- 闲：有 Pi 会话但都不在跑
- 离线：没有活着的 Pi 会话

不做：点击弹窗、会话明细、配置对话框、工具名/项目路径显示、blocked/done 状态。

## 项目结构（两个子项目）
```
/home/teacat/Agent/Core/应用/Pi状态面板/
├── README.md                # 仓库说明（功能/结构/安装/协议/构建测试）
├── LICENSE                  # MIT（Copyright (c) 2026 JiangXingChi）
├── .gitignore               # 忽略 tmp/、output/、*.so、*.kv 等本地产物
├── install.sh               # 本机安装脚本（支持 --dry-run / --help）
├── uninstall.sh             # 本机卸载脚本（不修改 xfconf）
├── review/                  # 安装/端到端验证记录、截图与多轮审改历史
└── subs/
    ├── pi-extension/        # Pi 扩展（写状态文件）
    │   ├── src/pi-status.ts
    │   ├── output/          # 本地安装副本（gitignore，可重新生成）
    │   ├── {data,review,tmp}/
    │   ├── PLAN.md
    │   └── AGENTS.md
    └── xfce-panel-plugin/   # Xfce 面板插件（读状态文件并显示）
        ├── src/{pi-status.c, pi-status.desktop.in, Makefile}
        ├── output/          # 本地编译产物 libpi-status.so（gitignore）
        ├── {data,review,tmp}/
        ├── PLAN.md
        └── AGENTS.md
```

## 子项目间契约（状态目录）
- 目录：`${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status`（本机即 `/run/user/1000/pi-status`）
- 每 Pi 进程一个文件：`<pid>.kv`，key=value 文本，UTF-8：
  ```
  state=busy        # busy | idle
  pid=12345
  cwd=/home/teacat/...
  session=<sessionId>
  updated=<unix ms>
  ```
- 写入：同目录临时文件 + `rename` 原子替换；读取方用 GLib GKeyFile。
- 生命周期：
  - `session_start` → 建目录(0700)，写 `idle`
  - `agent_start` → 写 `busy`
  - `agent_settled` → 写 `idle`（不用 `agent_end`）
  - `session_shutdown` → 删除文件
  - 进程退出/signal 兜底删除；读取方也按 `/proc/<pid>` 存活过滤陈旧文件

## 事实基础（2026-12-29 实测）
- Pi 1.10.0；扩展自动加载目录 `~/.pi/agent/extensions/*.ts`（当前为空）；`-e <path>` 可临时加载扩展测试。
- 事件可用：`session_start`、`agent_start`、`agent_settled`、`session_shutdown`（docs/extensions.md 明确 `agent_settled` 用于状态集成）。
- `ctx.cwd`、`ctx.sessionManager.getSessionId()` 可用。
- Xfce：xfce4-panel 4.20.9 运行中（PID 1739）；外挂插件 `.so` 放 `/usr/lib/xfce4/panel/plugins/`（需 sudo），`.desktop` 本次装 `/usr/share/xfce4/panel/plugins/`；glib/gtk3/libxfce4panel-2.0 开发文件齐全；无 meson，用 gcc + Makefile。
- 参考实现：`~/Agent/Temp/pi-status-refs/`（tmux-pi-status 等，均为终端宿主，无 Xfce 面板先例）。

## 交付与安装（主代理汇总后执行）
- 扩展：`subs/pi-extension` 通过测试后复制到 `~/.pi/agent/extensions/pi-status.ts`；运行中的 Pi 需 `/reload` 或重启生效。
- 面板：`subs/xfce-panel-plugin` 编译出 `libpi-status.so`，装到 `/usr/lib/xfce4/panel/plugins/`（sudo），desktop 装到 `/usr/share/xfce4/panel/plugins/`；重启面板使配置生效（本会话 `xfce4-panel -r` 不可靠，结束面板进程后由 xfce4-session 拉起）；备份后通过 xfconf-query 加入 `panel-1/plugin-ids`。安装与端到端结果见 `review/install-verification.md`。

## 仓库包装（2026-12-29 优化）
- 根目录补充 `README.md`（中文，含截图引用 `review/traffic-light.png`）、MIT `LICENSE`（2026 JiangXingChi，两个源文件头部已加 SPDX/版权行）、`.gitignore`。
- `.gitignore` 忽略 `tmp/` 运行产物、`subs/*/output/` 本地产物、`*.so`、`*.kv`/`*.kv.tmp` 测试残留与 `output-xfce4-panel-backup.txt`；保留 `review/` 文档截图和两个测试源码（`subs/pi-extension/tmp/test_rpc.py`、`subs/xfce-panel-plugin/tmp/test_pi_status.c`）。
- `install.sh`：复制扩展 `src/pi-status.ts` 到 `~/.pi/agent/extensions/pi-status.ts`，调用 `make` 编译面板插件并安装 `.so` 与 `.desktop`（必要时 sudo），支持 `--dry-run`/`--help`，可重复运行；**不修改 xfconf 面板配置、不重启面板**，只打印下一步提示。
- `uninstall.sh`：删除上述已安装文件（系统文件用 sudo），支持 `--dry-run`/`--help`，不修改 xfconf。
- 产物同步：`subs/pi-extension/output/pi-status.ts` 与 `src/pi-status.ts` 保持一致（本地副本，git 忽略）；`subs/xfce-panel-plugin/output/libpi-status.so` 由最新 `make` 生成（本地副本，git 忽略）。

## 验证（总）
1. 扩展：`pi --mode rpc --no-session --extension <abs path>` 发极短 prompt，观察状态文件 `idle → busy → idle`，退出后删除。
2. 面板：`make` 零警告、导出 `xfce_panel_module_construct`；重载面板后进程存活且插件登记；用假状态文件验证忙/闲/离线显示；截图或用户目视确认。
3. 清理测试假文件，不动其它面板插件配置。
4. 包装脚本：`bash -n install.sh uninstall.sh`、`./install.sh --help`、`./install.sh --dry-run`、`./uninstall.sh --help`、`./uninstall.sh --dry-run`（不执行真实 sudo 安装）。
