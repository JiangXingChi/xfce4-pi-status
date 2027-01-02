# pi-extension 子项目 计划 v1

## 目标
写一个 Pi 扩展，把当前 Pi 进程的工作状态写成状态文件，供 Xfce 面板插件读取。状态只有 `busy` / `idle`。

## 文件
```
subs/pi-extension/
├── src/pi-status.ts        # 扩展源码（唯一交付源码，头部 SPDX LicenseRef-MITNC-1.1 / 版权行）
├── output/                 # 通过测试后复制一份 pi-status.ts（本地副本，.gitignore 忽略）
├── review/                 # 审查记录
├── tmp/                    # 测试临时目录（RPC 测试的 cwd 等；仅 test_rpc.py 保留入库）
├── PLAN.md
└── AGENTS.md
```

安装：根目录 `install.sh` 直接从 `src/pi-status.ts` 复制到 `~/.pi/agent/extensions/pi-status.ts`（也可手动复制 `output/pi-status.ts`）。

## 契约（与 xfce-panel-plugin 子项目共用）
- 状态目录：`${process.env.XDG_RUNTIME_DIR || `/tmp/pi-status-${process.getuid()}`}/pi-status`
  - 本机 `XDG_RUNTIME_DIR=/run/user/1000`，即 `/run/user/1000/pi-status`
- 文件名：`<pid>.kv`（`process.pid`）
- 内容（每行 `key=value`，UTF-8，\n 换行）：
  ```
  state=busy|idle
  pid=<pid>
  cwd=<当前会话 cwd>
  session=<sessionId>
  updated=<Date.now() 毫秒>
  ```
- 写入：`fs.mkdirSync(dir, { recursive: true, mode: 0o700 })`；写 `<pid>.kv.tmp` 后 `fs.renameSync` 原子替换；全部同步写。
- 事件：
  - `session_start` → 写 `idle`
  - `agent_start` → 写 `busy`
  - `agent_settled` → 写 `idle`
  - `session_shutdown` → 删除 `<pid>.kv`
  - `process.on("exit")` 及 SIGINT/SIGTERM/SIGHUP 同步兜底删除；信号处理器用 `process.prependListener(signal, handler)` 注册，并在回调内同步 `process.removeListener(signal, handler)` 移除自己（不要用普通 `process.on`/`process.once` 吞信号；Pi 的 `signal-exit` 监听计数机制见 AGENTS.md“坑”一节），删除后不调用 `process.exit`，让 Pi 自己的处理器继续完成退出
  - 每秒/定时不需要：状态只在事件时写；`updated` 即最后事件时间
- 所有文件操作 try/catch 吞错并 `console.error("[pi-status] ...")`，绝不抛异常影响 Pi 主流程。
- 用 `import type { ExtensionAPI } from "@earendil-works/pi-coding-agent";`，默认导出函数 `export default function (pi: ExtensionAPI) { ... }`。
- 不依赖任何额外 npm 包（只用 node:fs / node:path）。

## 测试与验收
1. 用 `pi --mode rpc --no-session --extension <绝对路径> --no-tools` 起子进程（cwd 用 `subs/pi-extension/tmp/rpc-test` 空目录），发一条极短 prompt（如 `回复 ok 两个字母`），发送前先轮询状态目录：
   - 启动后出现 `<pid>.kv` 且 `state=idle`
   - prompt 过程中变为 `state=busy`
   - 完成后回到 `state=idle`
   - 结束 RPC 退出后文件被删除
   - 注意：发给 RPC 的 prompt 命令格式见 `docs/rpc-commands.md`（`{"id":"1","type":"prompt","message":"..."}`），事件行见 `docs/json.md`
   - 若模型调用太慢/超时可换更短 prompt；记录实测结果到 `review/test-log.md`
2. 不要安装到 `~/.pi/agent/extensions/`（主代理统一安装）；测试只用 `-e <路径>`。
3. 完成后复制源码到 `subs/pi-extension/output/pi-status.ts`。

## 注意
- 不要用 `agent_end` 当空闲信号；必须 `agent_settled`。
- `session_shutdown` 与 `process.on("exit")` 都可能触发，删除文件需忽略 ENOENT。
- `ctx.sessionManager` 在 `session_shutdown` 后可能失效，构造文件名用 `process.pid` 不依赖 ctx。
- 文件里不要存项目路径展示用；`cwd` 仅作为契约字段保留，面板不显示。
- 写状态失败时尽力删除残留的 `<pid>.kv.tmp`，但不要删除已写入的 `<pid>.kv`。
