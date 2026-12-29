# pi-extension 实测记录

日期：2026-12-29 17:56-17:57
Pi 版本：1.10.0（`/home/teacat/.pi/agent/bin/pi`）
状态目录：`/run/user/1000/pi-status`（`XDG_RUNTIME_DIR=/run/user/1000`）
扩展：`/home/teacat/Agent/Core/应用/Pi状态面板/subs/pi-extension/src/pi-status.ts`
测试脚本：`tmp/test_rpc.py`（cwd 使用空目录 `tmp/rpc-test`）

## 结论

通过（`OVERALL PASSED=True`）。状态序列实测为 `idle → busy → idle`，退出后状态文件被删除；
补充验证 SIGTERM 后状态文件立即删除，提前到达的信号不会吞掉进程退出。

## 主测试（RPC，prompt `只回复 ok`）

启动命令（由脚本以 `cwd=tmp/rpc-test` 执行，增加了 `--thinking off` 避免长思考）：

```
pi --mode rpc --no-session --no-tools --thinking off --extension /home/teacat/Agent/Core/应用/Pi状态面板/subs/pi-extension/src/pi-status.ts
```

发送的 RPC 命令：

```json
{"id": "prompt-1", "type": "prompt", "message": "只回复 ok"}
```

关键输出（`tmp/test-run.log` 节选）：

```
[17:56:59] main: status state=idle pid=432264 cwd=.../tmp/rpc-test session=01a2c13b-4cac-70aa-9cb8-c52b92a22a4e updated=1798538219236
[17:56:59] main: status dir mode=0o700 file mode=0o600
[17:56:59] main: <- response {"id": "prompt-1", "type": "response", "command": "prompt", "success": true, "data": {"disposition": "started"}}
[17:56:59] main: <- event {"type": "agent_start"}
[17:56:59] main: status state=busy pid=432264 ... updated=1798538219739
...
[17:57:02] main: <- event {"type": "agent_end", "willRetry": false}
[17:57:02] main: <- event {"type": "agent_settled", "aborted": false}
[17:57:02] main: status state=idle pid=432264 ... updated=1798538222313
[17:57:02] main: closing stdin
[17:57:02] main: status file absent
[17:57:02] main: exit code=0
```

验证点（均来自 `tmp/test-result.json`）：

| 验证点 | 结果 |
|---|---|
| 启动后、发送 prompt 前出现 `<pid>.kv` 且 `state=idle` | 通过（pid=432264，cwd/session/updated 字段齐全） |
| 状态目录权限 0700、状态文件权限 0600 | 通过 |
| 发送 prompt 返回 `success: true, disposition: started` | 通过 |
| `agent_start` 后状态变 `busy` | 通过 |
| `agent_settled` 后状态回 `idle` | 通过 |
| 观测到的状态序列 | `["idle", "busy", "idle"]` |
| 关闭 stdin 退出后状态文件删除 | 通过（exit code 0，`/run/user/1000/pi-status` 无残留） |
| 归一化写入 | 状态目录已存在临时文件替换后最终只剩目标文件；未出现残留 `.tmp` |

说明：stdout 里的 3 条 `extension_ui_request`（`setStatus`，qqbot/weixin）来自本机全局 npm 包扩展
`pi-qq-connect` / `pi-weixin-connect`，与本扩展无关；扩展自身未输出 `[pi-status]` 错误。

## 补充验证：SIGTERM 清理

同一命令起第二个进程（pid=432280），出现 `idle` 状态文件后等待约 1 秒再发送 SIGTERM：

```
[17:57:03] sigterm: status state=idle pid=432280 ...
[17:57:04] sigterm: sending SIGTERM
[17:57:04] sigterm: status file absent
[17:57:04] sigterm: exit code=143
```

结果：状态文件立即删除，进程正常退出（Pi RPC 对 SIGTERM 的退出码 143）。

## 补充验证：提前信号（避免吞信号）

单独手动验证在不同启动延迟（0.05s/0.2s/0.4s/0.6s/0.9s/2.0s）发送 SIGTERM，
进程均在 1 秒内退出（早期信号 -15，Pi 处理器注册后 143），状态文件无残留。
细节见 `AGENTS.md` 的“坑”一节（`signal-exit` 监听计数）。

## 清理

- 测试只删除了脚本自己启动的 pi 子进程（432264、432280）对应的状态文件；
  测试结束时 `/run/user/1000/pi-status` 为空目录（该目录由本测试首次创建）。
- 未触碰其它正在运行的 Pi 进程（658、659、421331、429821 等）及其配置。
- 未安装到 `~/.pi/agent/extensions/`。

## 多轮审改 Round 1 复测（2026-12-29 18:38）

- 问题记录：`../../review/round-1.md`（R1-6：`tmp/test_rpc.py` 未重建专用空 cwd；已改脚本 `main()` 清理并重建 `tmp/rpc-test`）。
- 命令与结果：
  - `cd subs/pi-extension && python3 tmp/test_rpc.py` → exit 0，`OVERALL PASSED=True`。
  - `tmp/test-run.log`：`setup: rpc-test ... entries=[]`；状态序列 `idle → busy → idle`；`agent_settled` 后 `state=idle`；关闭 stdin 退出后状态文件删除；SIGTERM 测试 `exit_code=143`、`deleted_after_sigterm=true`。
  - 测试后 `/run/user/1000/pi-status` 仅有其它 Pi 进程的 `435143.kv`、`435345.kv`；本次测试 pid `437599` / `437617` 无残留文件。
- `output/pi-status.ts` 与 `src/pi-status.ts` 保持逐字节一致（本轮未改扩展源码）。

## 多轮审改 Round 2 复测（2026-12-29 18:42）

- 问题记录：`../../review/round-2.md`（R2-1 PLAN 信号说明同步；R2-3 `statusDir` 缓存一致；R2-4 退出清理 `<pid>.kv.tmp`；R2-5 RPC 启动字段校验）。
- 源码与输出：`src/pi-status.ts` 已修改并同步到 `output/pi-status.ts`（`diff -u` 无差异）。
- 命令与结果：
  - `python3 tmp/test_rpc.py` → exit 0，`OVERALL PASSED=True`；`startup_fields_ok=True`；`state_sequence=['idle','busy','idle']`；`deleted_after_exit=True`；`dir_mode=0o700`、`file_mode=0o600`；SIGTERM `exit_code=143`、`deleted_after_sigterm=True`。
  - 测试后 `/run/user/1000/pi-status` 仅剩其它进程 `435345.kv`，无本次测试 pid（437876/437900 等）残留。
  - 补充临时脚本验证 R2-4：人为创建 `<childpid>.kv.tmp` 后 SIGTERM，`status_left=False tmp_left=False`。

## 多轮审改 Round 3 复测（2026-12-29 18:45）

- 问题记录：`../../review/round-3.md`（R3-1 `tmp/test_rpc.py` 清理与断言补充 `<pid>.kv.tmp`）。
- 命令与结果：
  - `python3 tmp/test_rpc.py` → exit 0，`OVERALL PASSED=True`；`startup_fields_ok=True`；`state_sequence=['idle','busy','idle']`；`deleted_after_exit=True`、`deleted_tmp_after_exit=True`；SIGTERM `passed=True`、`deleted_after_sigterm=True`、`deleted_tmp_after_sigterm=True`、`exit_code=143`。
  - 测试后 `/run/user/1000/pi-status` 仅剩其它进程 `435345.kv`，无本次测试 pid 的 `.kv` 或 `.kv.tmp` 残留。

## 多轮审改 Round 4（2026-12-29，最终零发现轮）

- 详见 `../../review/round-4.md`：逐项复核 Round 3 已修复，整轮无新发现；以 Round 3 18:45 复测为最终验证结果。

## 优化/仓库包装复测（2026-12-29 19:16-19:17）

- 源码改动：仅文件头部增加 SPDX MIT / 版权行；写状态失败时尽力清理残留 `<pid>.kv.tmp`；协议/事件/路径/权限/文案均未改。
- 命令与结果：
  - `cd subs/pi-extension && python3 tmp/test_rpc.py` → exit 0，`OVERALL PASSED=True`。
  - `main` 通过：`startup_fields_ok=True`、`dir_mode=0o700`、`file_mode=0o600`、`state_sequence=['idle','busy','idle']`、`deleted_after_exit=True`、`deleted_tmp_after_exit=True`、`exit_code=0`。
  - `sigterm` 通过：`startup_idle=True`、`exit_code=143`、`deleted_after_sigterm=True`、`deleted_tmp_after_sigterm=True`。
  - 测试 pid `445545` / `445561` 无 `.kv` 或 `.kv.tmp` 残留；`/run/user/1000/pi-status` 仅剩其它 Pi 进程的 `429821.kv`、`445168.kv`。
  - `subs/pi-extension/output/pi-status.ts` 已与 `src/pi-status.ts` 同步（`diff -u` 无差异）。
