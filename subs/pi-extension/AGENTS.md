# pi-extension AGENTS.md

## 作用
Pi 扩展（单文件 TypeScript），监听会话/agent 生命周期事件，把当前 Pi 进程忙闲状态写到
状态目录供 Xfce 面板插件读取。状态只有 `busy` / `idle`。

## 文件
- `src/pi-status.ts`：唯一扩展源码（提交/测试对象，头部含 SPDX LicenseRef-MITNC-1.1 与版权行）
- `output/pi-status.ts`：实测通过后的源码副本（本地副本，已被 `.gitignore` 忽略；根 `install.sh` 直接从 `src/` 安装，也可手动复制此副本到 `~/.pi/agent/extensions/pi-status.ts`）
- `PLAN.md`：本子项目契约与验收
- `review/test-log.md`：RPC 实测记录（命令、关键输出、状态转换、清理）
- `tmp/test_rpc.py`：自动化 RPC 测试脚本（生成 `tmp/test-run.log`、`tmp/test-result.json`，已保留入库）
- `tmp/rpc-test/`：测试用空 cwd（不入库）

## 状态协议（与 xfce-panel-plugin 共用）
- 目录：`${XDG_RUNTIME_DIR:-/tmp/pi-status-<uid>}/pi-status`（本机 `/run/user/1000/pi-status`）
- 文件：`<pid>.kv`（`process.pid`，不依赖 ctx）
- 内容（UTF-8，`key=value`，每行一个，`\n` 结尾）：
  ```
  state=busy|idle
  pid=<pid>
  cwd=<当前会话 cwd>
  session=<sessionId>
  updated=<Date.now() 毫秒>
  ```
- 写入：`mkdirSync(dir, {recursive:true, mode:0o700})`；写 `<pid>.kv.tmp`（0600）后
  `renameSync` 原子替换；全部同步写，只在事件发生时写（无定时器）。
- 事件映射：
  - `session_start` → 写 `idle`
  - `agent_start` → 写 `busy`
  - `agent_settled` → 写 `idle`（不要用 `agent_end`）
  - `session_shutdown` → 删除 `<pid>.kv`
  - `process.on("exit")`、SIGINT/SIGTERM/SIGHUP → 同步兜底删除
- 所有文件操作与日志都包在 try/catch 内，出错只 `console.error("[pi-status] ...")`，绝不抛异常影响 Pi。
- 依赖：只用 `node:fs`、`node:path`；类型 `import type { ExtensionAPI } from "@earendil-works/pi-coding-agent"`；
  默认导出 `export default function (pi: ExtensionAPI)`。

## 测试方法
1. 直接跑脚本（脚本以 `tmp/rpc-test` 为空 cwd，启动 `pi --mode rpc --no-session --no-tools --thinking off --extension <src/pi-status.ts 绝对路径>`）：
   ```bash
   cd /home/teacat/Agent/Core/应用/Pi状态面板/subs/pi-extension
   rm -rf tmp/rpc-test && mkdir -p tmp/rpc-test
   python3 tmp/test_rpc.py
   ```
2. 脚本行为：发送 prompt 前开始记录状态文件变化；等 `state=idle` 后发
   `{"id":"prompt-1","type":"prompt","message":"只回复 ok"}`；等 RPC 事件 `agent_settled`；
   断言状态序列为 `idle → busy → idle` 且退出后文件删除；另起进程验证 SIGTERM 后删除。
3. 不改 `~/.pi/agent/extensions/`；测试结束只清理自己启动的 pid 对应的状态文件。
4. 结果看 `tmp/test-result.json`（`overall_passed`）与 `tmp/test-run.log`。

## 坑 / 注意
- **必须用 `agent_settled` 当空闲**：`agent_end` 之后 Pi 可能重试、压缩重试或继续处理队列消息。
- **`session_shutdown` 后 ctx 可能失效**：文件名只用 `process.pid`，删除只依赖固定路径。
- **删除忽略 ENOENT**：`session_shutdown`、`exit`、信号清理可能多次触发，重复删除无害。
- **不要用普通 `process.on(signal, ...)` 直接吞信号**：Pi CLI 依赖 `signal-exit`（它只在
  “自己是唯一监听者”时才重发信号触发默认退出）。如果扩展在 Pi 注册自己 SIGTERM/SIGHUP
  处理器之前就挂上普通监听器，提前到达的信号会被吞掉、进程不退出。当前实现用
  `process.prependListener` 并在处理器内同步 `process.removeListener` 自己（先删状态文件再注销），让 `signal-exit`
  或 Pi 的处理器继续完成退出。改这块必须重跑提前信号测试（见下）。
- **测试脚本提前 SIGTERM 验证**：可在启动后 0.05~2.0s 不同延迟 `terminate()`，确认每次都在 1s
  内退出且无状态文件残留。
- **模型耗时**：命令加 `--thinking off` 可避免长思考；prompt 用极短文本（“只回复 ok”）。
  stdout 里若出现 `extension_ui_request`（setStatus，qqbot/weixin）是全局扩展行为，与本扩展无关。
- **其它 Pi 进程**：测试清理只删自己 pid 的 `<pid>.kv`，不要清空整个状态目录。
- **安装由主代理负责**：根目录 `install.sh` 从 `src/pi-status.ts` 复制到 `~/.pi/agent/extensions/pi-status.ts`（或手动复制 `output/pi-status.ts`），运行中的 Pi 需 `/reload` 或重启生效；不要执行真实 sudo 安装除非任务明确要求。
