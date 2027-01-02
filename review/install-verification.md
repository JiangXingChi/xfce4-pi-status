# 安装与端到端验证记录（2026-12-29）

## 安装
- 扩展：`subs/pi-extension/output/pi-status.ts` → `~/.pi/agent/extensions/pi-status.ts`
- 模块：`subs/xfce-panel-plugin/output/libpi-status.so` → `/usr/lib/xfce4/panel/plugins/libpi-status.so`（root:root 755）
- 描述：`subs/xfce-panel-plugin/src/pi-status.desktop.in` → `/usr/share/xfce4/panel/plugins/pi-status.desktop`（root:root 644）
- 面板配置（已备份 `output-xfce4-panel-backup.txt`）：
  - `/plugins/plugin-34 = pi-status`
  - `/panels/panel-1/plugin-ids` 末尾追加 `34`
- 面板进程状态：`xfce4-panel --display :0.0 --sm-client-id ...`（由 xfce4-session 拉起），wrapper 子进程加载 `libpi-status.so`。

## 端到端验证（真实 Pi RPC + 真实面板 + 截图）
启动 `pi --mode rpc --no-session --no-tools --thinking off`（自动加载已安装扩展）→ 发 prompt「只回复 ok」→ 退出；面板显示截图见 `review/e2e-status.png`：

| 截图 | Pi 扩展状态文件 | 面板显示 |
|---|---|---|
| e2e-idle | `state=idle`（启动后） | 暂停图标 + `Pi 闲` |
| e2e-busy | `state=busy`（agent_start 后） | 圆点图标 + `Pi 忙 1` |
| e2e-idle2 | `state=idle`（agent_settled 后） | 暂停图标 + `Pi 闲` |
| e2e-offline | 退出后状态文件删除 | 方块图标 + `Pi 离线` |

状态序列 `idle → busy → idle → 文件删除`，RPC 进程 exit 0。

## 注意 / 坑
- 本次 `~/.local/share/xfce4/panel/plugins/pi-status.desktop` 放置期间面板未加载该插件；改放 `/usr/share/xfce4/panel/plugins/` 后重启面板生效（未单独隔离原因，最终采用系统路径）。
- `xfce4-panel -r` 在本会话中多次没有完成替换（旧实例仍存活）；有效做法：结束旧面板进程后由 xfce4-session 自动拉起（或新起 `setsid xfce4-panel`）。
- 已运行的旧 Pi 进程（扩展安装前启动）不会自动出现状态文件，需新开 Pi 会话或 `/reload`；验证时为离线属正常。


## 显示文案精简（2026-12-29）
- 需求：面板只显示数字，几个会话在跑就显示几；0 个也显示 `0`。
- 实现：`pi_status_format()` 的 `label_text` 固定为 `g_strdup_printf("%u", busy_count)`；三态图标与 tooltip 不变；垂直/deskbar 仍只显示图标。
- 验证：自测更新为 busy label=`2`、idle/offline label=`0`，`ALL TESTS PASSED`；重装 `.so` 并重启面板后，本会话忙碌时面板实际显示圆点图标 + `1`（`review/numeric-display.png`）。


## 红绿灯样式改版（2026-12-29）
- 需求：改为类似红绿灯的设计；选色 绿=忙、黄=闲、红=离线；面板不显示数字，数字放入 tooltip。
- 实现：`GtkDrawingArea` + Cairo 自绘竖排三灯（上绿/中黄/下红），暗灯保留低透明度本色，亮灯加径向渐变与光晕；`pi_status_format()` 改为返回 `PiStatusKind` + tooltip；不再使用 GtkImage/GtkLabel。
- 验证：重编译零警告、`ALL TESTS PASSED`（kind 断言 busy/idle/offline 与 tooltip 文案）；重装 `.so` 并重启面板后，用假状态文件分别验证三态：offline 红灯、idle 黄灯、busy 绿灯，见 `review/traffic-light.png`。


## 位置调整（2026-12-29）
- 需求：插件移到面板最左边。
- 操作：把 `/panels/panel-1/plugin-ids` 中的 `34` 从末尾移到首位（`[34,10,24,...,4]`）；重启面板后生效。
- 验证：截图 `review/leftmost.png`，红绿灯位于底栏最左侧。


## 项目包装优化与复测（2026-12-29）

- 新增根目录 `README.md`、`LICENSE`（MIT，2026 JiangXingChi）、`.gitignore`、`install.sh`、`uninstall.sh`；两个源文件头部补 SPDX/版权行；子项目 PLAN/AGENTS 补充仓库包装说明（历史 review 记录保留未删）。
- 本机已安装的系统文件（`/usr/lib/xfce4/panel/plugins/libpi-status.so`、`/usr/share/xfce4/panel/plugins/pi-status.desktop`、`~/.pi/agent/extensions/pi-status.ts`）、xfconf 面板配置与运行中的面板进程均**未改动**（未执行真实 sudo 安装、未重启面板）。
- 脚本验证：`bash -n install.sh uninstall.sh`、`./install.sh --help`、`./uninstall.sh --help`、`./install.sh --dry-run`、`./uninstall.sh --dry-run` 均通过；dry-run 仅打印操作，未调用 sudo、未写入文件。
- 代码验证：扩展 `python3 tmp/test_rpc.py` → `OVERALL PASSED=True`（`idle→busy→idle`、退出/SIGTERM 清理 `.kv` 与 `.kv.tmp`、无测试 pid 残留）；面板 `make clean && make CC=gcc` 零警告、导出 `xfce_panel_module_construct`、`ldd -r` 无未解析符号、`tmp/test_pi_status` → `ALL TESTS PASSED`（含 ASan/UBSan 复跑）；`src` 与 `output` 副本同步。
- 行为未变：状态目录/权限/协议字段/事件映射/原子写、面板三灯配色与顺序/tooltip 文案/1s+GFileMonitor 刷新/`/proc` 过滤/无文字无配置/about 菜单均保持原样。


## 两灯改版安装与验证（2027-01-02）

- 需求：因 QQ/微信常驻会话让 Pi 几乎一直在线，去掉红灯，只保留绿（忙）/黄（闲）；离线时两灯都熄灭（用户选方案 1）。
- 实现：`src/pi-status.c` 改为竖排两灯（初始尺寸 18×24），`PiStatusKind` 仍保留三态供 tooltip 使用；离线时两灯均暗。
- 验证：`make clean && make CC=gcc` 零警告；`nm -D` 导出 `xfce_panel_module_construct`；`ldd -r` 无未解析符号；`-fanalyzer` 通过；`tmp/test_pi_status` 与 ASan/UBSan 复跑 `ALL TESTS PASSED`；扩展 `tmp/test_rpc.py` → `OVERALL PASSED=True`。
- 安装：重编后安装 `libpi-status.so` 到 `/usr/lib/xfce4/panel/plugins/`、`pi-status.desktop` 到 `/usr/share/xfce4/panel/plugins/`，并更新 `~/.pi/agent/extensions/pi-status.ts`；结束旧 `xfce4-panel` 后 `setsid xfce4-panel` 拉起，确认 wrapper-2.0 进程加载 `libpi-status.so` 且 panel maps 含该库。
- 端到端截图：本机 Xfce 4.20 面板最左侧实际显示两灯，忙时上绿灯亮、闲时下黄灯亮，见 `review/two-lamps.png`。
