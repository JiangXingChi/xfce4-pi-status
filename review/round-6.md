# 多轮审改 Round 6（两灯改版）

审查日期：2027-01-02
审查范围：复查 Round 5 全部问题，并重新核对根/子项目文档与源码。

## 上轮问题核查

| 编号 | 核查结果 | 依据 |
|---|---|---|
| R5-1 | 已修好 | `LICENSE` 为 MITNC-1.1；`subs/pi-extension/src/pi-status.ts` 与 `subs/xfce-panel-plugin/src/pi-status.c` 头部均为 `SPDX-License-Identifier: LicenseRef-MITNC-1.1`；根 AGENTS/PLAN 与两个子项目 PLAN/AGENTS 的文字改为 MITNC-1.1。 |
| R5-2 | 已修好 | 已安装新 `.so` 并重载面板，实拍两灯截图保存为 `review/two-lamps.png`（忙绿灯 / 闲黄灯），README 引用有效。 |
| R5-3 | 已修好 | `pi-status.c` 注释改为 `lamp kind` / `two-lamp drawing`；`subs/xfce-panel-plugin/PLAN.md` 改为"两灯始终竖排"。 |
| R5-4 | 已修好 | `subs/xfce-panel-plugin/PLAN.md` 验收第 3 条删去"垂直模式隐藏 label"。 |
| R5-5 | 已修好 | 根 `PLAN.md` 结构去掉不存在的 `data/`；根 `AGENTS.md` review 描述更新。 |

## 本轮额外核对

- 构建与测试：`make clean && make CC=gcc` 零警告；`nm -D` 导出 `xfce_panel_module_construct`；`ldd -r` 无未解析；`-fanalyzer` 通过；`tmp/test_pi_status` 与 ASan/UBSan 均 `ALL TESTS PASSED`；扩展 `tmp/test_rpc.py` → `OVERALL PASSED=True`（状态序列 idle→busy→idle，退出/SIGTERM 清理正常）。
- 脚本：`bash -n install.sh uninstall.sh`、`--help`、`--dry-run` 均通过；真实安装已执行并生效。
- 面板实况：wrapper-2.0 加载 `/usr/lib/xfce4/panel/plugins/libpi-status.so`，面板最左侧两灯显示正常；`review/two-lamps.png` 已生成。
- 其余状态协议、tooltip 文案、刷新/过滤逻辑未改动。

## 本轮发现的问题

无（R5-1～R5-5 全部修复；Round 6 整轮零发现）。

## 已知限制

- 离线状态（两灯全灭）在 QQ/微信常驻时几乎不会出现，符合改版预期；tooltip 仍按无会话显示"Pi：没有运行中的会话"。
- 读取端仍只按 `/proc/<pid>` 存在性过滤陈旧文件（沿用旧契约）。
