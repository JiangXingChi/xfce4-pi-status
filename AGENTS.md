# Pi 状态面板 AGENTS.md

## 项目
Xfce 面板以竖排两盏灯显示本机 Pi（pi-coding-agent）忙闲状态（上绿=忙、下黄=闲；离线时两灯都熄灭），面板无文字，数量在 tooltip；无配置、无弹窗。

## 结构
- `subs/pi-extension/`：Pi 扩展，监听生命周期事件写状态文件
- `subs/xfce-panel-plugin/`：Xfce GTK3 外挂面板插件，读状态文件显示
- `README.md` / `LICENSE`（MITNC-1.1, 2026 JiangXingChi）/ `.gitignore`：仓库文档、许可与忽略规则
- `install.sh` / `uninstall.sh`：本机安装/卸载脚本（bash，支持 `--dry-run`/`--help`，不修改 xfconf、不重启面板）
- `review/`：安装/端到端验证记录、截图与 Round 1-4 及两灯改版 Round 5-7 审改历史（保留不删）
- 契约、目标、安装与验证见 `PLAN.md` 与两个子项目的 `PLAN.md`

## 关键事实
- 状态目录：`${XDG_RUNTIME_DIR:-/tmp/pi-status-$UID}/pi-status`，文件 `<pid>.kv`（key=value：state/pid/cwd/session/updated），原子 rename 写入
- Pi 空闲信号必须用 `agent_settled`，不是 `agent_end`
- 扩展测试用 `pi --mode rpc --no-session --extension <abs> --no-tools`；不要把测试扩展留在 `~/.pi/agent/extensions/`
- 面板插件模块名 `pi-status` → `libpi-status.so`；系统模块目录 `/usr/lib/xfce4/panel/plugins/`（sudo），desktop 本次装 `/usr/share/xfce4/panel/plugins/`；`X-XFCE-Internal=false`、`X-XFCE-API=2.0`
- 无 meson，用 `src/Makefile` 直接 gcc；pkg-config 包 `libxfce4panel-2.0 gtk+-3.0 glib-2.0`
- 面板重载：本会话 `xfce4-panel -r` 不可靠，实测结束旧面板进程后由 xfce4-session 自动拉起（或 `setsid xfce4-panel`）；插件登记用 xfconf-query（先备份 `xfconf-query -c xfce4-panel -l -v`）
- 安装/端到端验证见 `review/install-verification.md`；新开 Pi 会话或 `/reload` 后扩展才生效
- 常驻桥接服务不一定会加载本扩展：`pi-weixin-connect` 以 `--no-extensions` 隔离启动（0.2.2 起可用 `~/.pi/agent/pi-weixin-connect.json` 的 `extensions` 数组显式加载 `~/.pi/agent/extensions/pi-status.ts`）；`pi-qq-connect` 虽为 auto 发现，但旧常驻 `pi` 子进程只保留启动时的扩展，装完扩展需 `systemctl --user restart pi-qq-connect`（微信同名服务同理）
- 验证各会话是否被面板统计：看 `$XDG_RUNTIME_DIR/pi-status/` 下是否有对应 `pi` 进程的 `<pid>.kv`（微信/QQ 常驻会话空闲时也应各有一份 `state=idle`）
- 参考项目：`~/Agent/Temp/pi-status-refs/`（仅终端实现，可参考事件用法）
- 文档：`~/.pi/agent/install/releases/1.10.0/node_modules/@earendil-works/pi-coding-agent/docs/`（extensions.md、rpc.md、rpc-commands.md、json.md）

## 开发约定
- 两个子项目各自维护 PLAN.md / AGENTS.md / src / output / review / tmp
- 两个源文件头部有 `SPDX-License-Identifier: LicenseRef-MITNC-1.1` 与 `Copyright (c) 2026 JiangXingChi`；仓库许可为根 `LICENSE`（MITNC-1.1）
- `.gitignore` 忽略 `tmp/` 产物、`subs/*/output/`、`*.so`、`*.kv`/`*.kv.tmp` 与 `output-xfce4-panel-backup.txt`，但保留两个测试源码（`subs/pi-extension/tmp/test_rpc.py`、`subs/xfce-panel-plugin/tmp/test_pi_status.c`）和 `review/` 文档截图
- `subs/*/output/` 为本地安装/构建副本（不入库）；修改 `src/pi-status.ts` 后仍需同步复制到 `subs/pi-extension/output/pi-status.ts` 并确保 `output/libpi-status.so` 为最新 `make` 产物
- `install.sh` 从 `src/pi-status.ts` 复制扩展到用户目录，编译面板并安装系统文件（需要时 sudo）；不自动改 xfconf，只打印下一步提示；本地不执行真实 sudo 安装
- 先按 PLAN 实现，再逐项验收；发现偏差先记录到对应 `review/`
- 安装到系统目录或改面板配置前需用户确认并输入 sudo 密码；不要记密码
