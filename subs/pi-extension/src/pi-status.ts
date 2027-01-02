// SPDX-License-Identifier: LicenseRef-MITNC-1.1
// Copyright (c) 2026 JiangXingChi
//
// Pi extension that publishes this process's busy/idle state for the Xfce panel plugin.

import type { ExtensionAPI } from "@earendil-works/pi-coding-agent";
import * as fs from "node:fs";
import * as path from "node:path";

type StatusState = "busy" | "idle";

function getStatusDir(): string {
  const runtimeDir = process.env.XDG_RUNTIME_DIR;
  const base =
    runtimeDir && runtimeDir.length > 0
      ? runtimeDir
      : `/tmp/pi-status-${typeof process.getuid === "function" ? process.getuid() : "0"}`;
  return path.join(base, "pi-status");
}

function getStatusFile(statusDir: string): string {
  return path.join(statusDir, `${process.pid}.kv`);
}

function formatValue(value: string): string {
  return value.replace(/[\r\n]+/g, " ");
}

function logError(action: string, err: unknown): void {
  try {
    console.error(`[pi-status] ${action}: ${err instanceof Error ? err.message : String(err)}`);
  } catch {
    // Never let logging break Pi.
  }
}

export default function (pi: ExtensionAPI) {
  const statusDir = getStatusDir();
  const statusFile = getStatusFile(statusDir);
  const statusTmpFile = `${statusFile}.tmp`;
  let sessionCwd = process.cwd();
  let sessionId = "";

  function updateSessionInfo(ctx: unknown): void {
    try {
      const c = ctx as { cwd?: unknown; sessionManager?: { getSessionId?: () => unknown } } | undefined;
      if (c && typeof c.cwd === "string" && c.cwd.length > 0) {
        sessionCwd = c.cwd;
      }
      const id = c?.sessionManager?.getSessionId?.();
      if (typeof id === "string") {
        sessionId = id;
      }
    } catch (err) {
      logError("read session info failed", err);
    }
  }

  function writeState(state: StatusState): void {
    try {
      fs.mkdirSync(statusDir, { recursive: true, mode: 0o700 });
      const content =
        [
          `state=${state}`,
          `pid=${process.pid}`,
          `cwd=${formatValue(sessionCwd)}`,
          `session=${formatValue(sessionId)}`,
          `updated=${Date.now()}`,
        ].join("\n") + "\n";
      fs.writeFileSync(statusTmpFile, content, { encoding: "utf8", mode: 0o600 });
      fs.renameSync(statusTmpFile, statusFile);
    } catch (err) {
      try {
        fs.unlinkSync(statusTmpFile);
      } catch {
        // Best-effort cleanup of a partial temporary file.
      }
      logError(`write ${state} failed`, err);
    }
  }

  function removeState(): void {
    for (const file of [statusFile, statusTmpFile]) {
      try {
        fs.unlinkSync(file);
      } catch (err) {
        const code = (err as NodeJS.ErrnoException | undefined)?.code;
        if (code !== "ENOENT") {
          logError(`remove ${path.basename(file)} failed`, err);
        }
      }
    }
  }

  pi.on("session_start", async (_event, ctx) => {
    updateSessionInfo(ctx);
    writeState("idle");
  });

  pi.on("agent_start", async (_event, ctx) => {
    updateSessionInfo(ctx);
    writeState("busy");
  });

  pi.on("agent_settled", async (_event, ctx) => {
    updateSessionInfo(ctx);
    writeState("idle");
  });

  pi.on("session_shutdown", async () => {
    removeState();
  });

  try {
    process.on("exit", removeState);
    for (const signal of ["SIGINT", "SIGTERM", "SIGHUP"] as const) {
      const onSignal = (): void => {
        removeState();
        // Remove ourselves before later handlers run. signal-exit (loaded by
        // the Pi CLI) only re-raises the signal when its listener is the only
        // one left; leaving ours registered would swallow early signals
        // before Pi's own handlers are installed.
        try {
          process.removeListener(signal, onSignal);
        } catch (err) {
          logError(`signal ${signal} cleanup failed`, err);
        }
      };
      process.prependListener(signal, onSignal);
    }
  } catch (err) {
    logError("register cleanup failed", err);
  }
}
