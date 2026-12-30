# 2026-12-30 QQ / 微信常驻会话不显示绿灯修复

## 现象
QQ、微信会话工作时面板仍为黄色（闲）。

## 原因
- `pi-weixin-connect` 启动 `pi --mode rpc` 时写死 `--no-extensions`，只加载自身；`pi-status.ts` 从未加载，状态目录没有它的 `.kv`。
- `pi-qq-connect` 走 `extensions="auto"`，但常驻 `pi` 子进程启动于扩展安装（2026-12-29）之前，进程内没有 `pi-status.ts`；残留的 `658.kv` 停在旧会话 `state=idle`，造成面板一直黄灯。

## 修复
- `pi-weixin-connect@0.2.2`（提交 `aa77965`，已推 GitHub 并发布 npm）：新增配置 `extensions: ["~/.pi/agent/extensions/pi-status.ts"]`，在 `--no-extensions` 基础上逐个 `--extension` 加载；无配置时行为不变（隔离）。新增 `test/extensions.test.mjs`，全套 47 项通过。
- 本机 `~/.pi/agent/pi-weixin-connect.json` 写入该 `extensions` 配置；`~/.pi/agent/npm` 更新到 0.2.2。
- `systemctl --user restart pi-qq-connect pi-weixin-connect`，两个常驻服务重新拉起 `pi` 子进程加载扩展。

## 验证
- 重启后状态目录出现微信/QQ 两个常驻会话的 `.kv`（新 pid，`state=idle`），旧的 `658.kv` 已随旧进程退出清理。
- `pi --mode rpc --no-extensions --extension ~/.pi/agent/extensions/pi-status.ts` 冒烟：`agent_start → busy`、`agent_settled → idle`、退出后 `.kv` 删除（与 `subs/pi-extension/tmp/test_rpc.py` 结论一致）。
- 面板逻辑未改（有任一 `busy` 即绿灯）。
