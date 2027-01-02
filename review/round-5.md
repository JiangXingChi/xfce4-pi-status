# 多轮审改 Round 5（两灯改版）

审查日期：2027-01-02
审查范围：通读两灯改版后的全部项目文件（根 PLAN/AGENTS/README/install.sh/uninstall.sh/.gitignore/LICENSE；`subs/pi-extension/{PLAN.md,AGENTS.md,src/pi-status.ts}`；`subs/xfce-panel-plugin/{PLAN.md,AGENTS.md,src/pi-status.c,src/pi-status.desktop.in,src/Makefile,tmp/test_pi_status.c}`）。

## 本轮发现的问题

1. **R5-1 许可证标识不一致**：`LICENSE` 已切到 MITNC-1.1（`SPDX-License-Identifier: LicenseRef-MITNC-1.1`），但两个源文件头部仍是 `SPDX-License-Identifier: MIT`；根 `AGENTS.md`/`PLAN.md` 与两个子项目的 PLAN/AGENTS 仍写 "MIT"。
2. **R5-2 README 截图缺失**：`README.md` 引用 `review/two-lamps.png`，但该截图尚未生成（需安装并重载面板后截图）。
3. **R5-3 旧口径残留**：`src/pi-status.c` 中 `traffic-light kind` / `traffic light drawing` 注释，以及 `subs/xfce-panel-plugin/PLAN.md` 第 31 行"红绿灯始终竖排"未随两灯改版更新。
4. **R5-4 子项目 PLAN 验收过时**：`subs/xfce-panel-plugin/PLAN.md` 验收第 3 条仍写"垂直模式隐藏 label"（当前已无 label）。
5. **R5-5 文档目录与记录描述过时**：根 `PLAN.md` 结构中的 `data/` 目录并不存在；根 `AGENTS.md` 写 review 仅含 Round 1-4 记录。

## 下一步

逐条修复 R5-1 ~ R5-5，随后进入 Round 6 复审。
