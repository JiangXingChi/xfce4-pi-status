#!/usr/bin/env python3
"""RPC smoke test for the pi-status extension.

Verifies: session_start -> idle, agent_start -> busy, agent_settled -> idle,
exit cleanup removes <pid>.kv, and SIGTERM cleanup removes <pid>.kv.
Only ever touches the status file named after the child process it starts.
"""

import json
import os
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

SUB = Path("/home/teacat/Agent/Core/应用/Pi状态面板/subs/pi-extension")
EXT = SUB / "src" / "pi-status.ts"
RPC_CWD = SUB / "tmp" / "rpc-test"
LOG_PATH = SUB / "tmp" / "test-run.log"
RESULT_PATH = SUB / "tmp" / "test-result.json"
PI = shutil.which("pi") or "/home/teacat/.pi/agent/bin/pi"

RUNTIME_DIR = os.environ.get("XDG_RUNTIME_DIR") or f"/tmp/pi-status-{os.getuid()}"
STATUS_DIR = Path(RUNTIME_DIR) / "pi-status"


def log(msg):
    line = f"[{time.strftime('%H:%M:%S')}] {msg}"
    print(line, flush=True)
    with open(LOG_PATH, "a", encoding="utf-8") as f:
        f.write(line + "\n")


def parse_kv(path):
    try:
        raw = path.read_text(encoding="utf-8")
    except FileNotFoundError:
        return None
    except Exception as exc:
        return {"_error": str(exc)}
    data = {}
    for line in raw.splitlines():
        if "=" in line:
            k, v = line.split("=", 1)
            data[k] = v
    return data


class RpcRunner:
    def __init__(self, label, extra_args=()):
        self.label = label
        self.extra_args = list(extra_args)
        self.events = []
        self.responses = []
        self.stderr_lines = []
        self._lock = threading.Lock()
        self._event_cond = threading.Condition(self._lock)
        self.proc = None
        self.status_path = None
        self.transitions = []
        self._last_recorded_sig = "__init__"

    def start(self):
        RPC_CWD.mkdir(parents=True, exist_ok=True)
        cmd = [
            PI,
            "--mode",
            "rpc",
            "--no-session",
            "--no-tools",
            "--thinking",
            "off",
            "--extension",
            str(EXT),
            *self.extra_args,
        ]
        log(f"{self.label}: spawn cwd={RPC_CWD} cmd={' '.join(cmd)}")
        env = os.environ.copy()
        self.proc = subprocess.Popen(
            cmd,
            cwd=str(RPC_CWD),
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            env=env,
            bufsize=0,
        )
        self.pid = self.proc.pid
        self.status_path = STATUS_DIR / f"{self.pid}.kv"
        log(f"{self.label}: child pid={self.pid} status_file={self.status_path}")
        threading.Thread(target=self._read_stdout, daemon=True).start()
        threading.Thread(target=self._read_stderr, daemon=True).start()
        threading.Thread(target=self._poll_status_forever, daemon=True).start()

    def _read_stdout(self):
        buf = b""
        stream = self.proc.stdout
        while True:
            chunk = stream.read(4096)
            if not chunk:
                break
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                line = line.rstrip(b"\r")
                if not line:
                    continue
                try:
                    rec = json.loads(line.decode("utf-8"))
                except Exception as exc:
                    log(f"{self.label}: non-json stdout line: {line[:200]!r} ({exc})")
                    continue
                rtype = rec.get("type")
                with self._lock:
                    if rtype == "response":
                        self.responses.append(rec)
                        log(f"{self.label}: <- response {json.dumps(rec, ensure_ascii=False)[:500]}")
                    else:
                        self.events.append(rec)
                        brief = {k: v for k, v in rec.items() if k in ("type", "aborted", "willRetry")}
                        log(f"{self.label}: <- event {json.dumps(brief, ensure_ascii=False)}")
                with self._event_cond:
                    self._event_cond.notify_all()

    def _read_stderr(self):
        buf = b""
        stream = self.proc.stderr
        while True:
            chunk = stream.read(4096)
            if not chunk:
                break
            buf += chunk
            while b"\n" in buf:
                line, buf = buf.split(b"\n", 1)
                text = line.rstrip(b"\r").decode("utf-8", "replace")
                if text:
                    with self._lock:
                        self.stderr_lines.append(text)
                    if "[pi-status]" in text or "error" in text.lower() or "warn" in text.lower():
                        log(f"{self.label}: stderr: {text[:300]}")

    def wait_for_event(self, predicate, timeout):
        deadline = time.monotonic() + timeout
        with self._event_cond:
            while True:
                for ev in self.events:
                    if predicate(ev):
                        return ev
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    return None
                self._event_cond.wait(min(remaining, 0.5))

    def send(self, obj):
        raw = json.dumps(obj, ensure_ascii=False) + "\n"
        log(f"{self.label}: -> {raw.strip()}")
        self.proc.stdin.write(raw.encode("utf-8"))
        self.proc.stdin.flush()

    def wait_for_response(self, req_id, timeout):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            with self._lock:
                for r in self.responses:
                    if r.get("id") == req_id:
                        return r
            time.sleep(0.05)
        return None

    def _record(self, kv):
        sig = None if kv is None else (kv.get("state"), kv.get("updated"))
        with self._lock:
            if sig == self._last_recorded_sig:
                return
            self._last_recorded_sig = sig
            self.transitions.append(
                {
                    "t": round(time.monotonic(), 3),
                    "wall": time.strftime("%H:%M:%S"),
                    "kv": kv,
                }
            )
        if kv is None:
            log(f"{self.label}: status file absent")
        else:
            log(
                f"{self.label}: status state={kv.get('state')} pid={kv.get('pid')} "
                f"cwd={kv.get('cwd')} session={kv.get('session')} updated={kv.get('updated')}"
            )

    def _poll_status_forever(self):
        while True:
            self._record(parse_kv(self.status_path))
            time.sleep(0.02)

    def poll_until(self, predicate, timeout, label):
        """Wait until predicate(kv) is truthy; a background thread records transitions."""
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            kv = parse_kv(self.status_path)
            self._record(kv)
            if predicate(kv):
                return kv
            time.sleep(0.03)
        return None

    def shutdown(self, signal_first=False):
        if self.proc.poll() is not None:
            return self.proc.returncode
        if signal_first:
            log(f"{self.label}: sending SIGTERM")
            self.proc.terminate()
        else:
            log(f"{self.label}: closing stdin")
            try:
                self.proc.stdin.close()
            except Exception:
                pass
        try:
            code = self.proc.wait(timeout=15)
        except subprocess.TimeoutExpired:
            log(f"{self.label}: graceful exit timed out, sending SIGTERM")
            self.proc.terminate()
            try:
                code = self.proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                log(f"{self.label}: SIGTERM timed out, sending SIGKILL")
                self.proc.kill()
                code = self.proc.wait(timeout=5)
        log(f"{self.label}: exit code={code}")
        return code


def cleanup_own_file(pid):
    # Safety: only remove files named after the test child pid (.kv and .kv.tmp).
    for name in (f"{pid}.kv", f"{pid}.kv.tmp"):
        path = STATUS_DIR / name
        if path.exists():
            log(f"cleanup: removing leftover test status file {path}")
            try:
                path.unlink()
            except OSError as exc:
                log(f"cleanup: failed to remove {path}: {exc}")


def run_main_test():
    result = {"passed": False, "checks": {}}
    runner = RpcRunner("main")
    runner.start()
    try:
        # 1) idle appears before any prompt is sent.
        kv_idle = runner.poll_until(lambda kv: kv and kv.get("state") == "idle", 30, "startup")
        result["checks"]["startup_idle"] = kv_idle if kv_idle is not None else None
        if kv_idle is None:
            log("main: FAIL: status file never reached idle at startup")
            return result
        log(
            f"main: status dir mode={oct(STATUS_DIR.stat().st_mode & 0o777)} "
            f"file mode={oct(runner.status_path.stat().st_mode & 0o777)}"
        )
        result["checks"]["dir_mode"] = oct(STATUS_DIR.stat().st_mode & 0o777)
        result["checks"]["file_mode"] = oct(runner.status_path.stat().st_mode & 0o777)
        startup_fields_ok = bool(
            kv_idle.get("pid") == str(runner.pid)
            and kv_idle.get("cwd") == str(RPC_CWD)
            and bool(kv_idle.get("session"))
            and kv_idle.get("updated", "").isdigit()
        )
        result["checks"]["startup_fields_ok"] = startup_fields_ok
        if not startup_fields_ok:
            log(f"main: FAIL: startup kv contract fields invalid: {kv_idle}")

        # 2) send short prompt.
        runner.send({"id": "prompt-1", "type": "prompt", "message": "只回复 ok"})
        resp = runner.wait_for_response("prompt-1", 30)
        result["checks"]["prompt_response"] = resp
        if not resp or not resp.get("success"):
            log(f"main: FAIL: prompt not accepted: {resp}")
            return result

        # 3) busy observed during run.
        kv_busy = runner.poll_until(lambda kv: kv and kv.get("state") == "busy", 20, "busy")
        result["checks"]["busy"] = kv_busy if kv_busy is not None else None

        # 4) wait for agent_settled event (up to 150s for a model response).
        settled = runner.wait_for_event(lambda ev: ev.get("type") == "agent_settled", 150)
        result["checks"]["agent_settled_event"] = settled
        if settled is None:
            log("main: FAIL: agent_settled not received within 150s")
            # Try aborting before giving up.
            try:
                runner.send({"id": "abort-1", "type": "abort"})
            except Exception:
                pass
            runner.poll_until(lambda kv: kv and kv.get("state") == "idle", 10, "post-abort")
            result["checks"]["idle_after_settled"] = parse_kv(runner.status_path)
            return result

        # 5) idle after settle.
        kv_idle2 = runner.poll_until(lambda kv: kv and kv.get("state") == "idle", 10, "settled-idle")
        result["checks"]["idle_after_settled"] = kv_idle2
        result["checks"]["transitions"] = runner.transitions
        result["checks"]["events"] = [e.get("type") for e in runner.events]

        # 6) exit cleanup.
        code = runner.shutdown(signal_first=False)
        result["checks"]["exit_code"] = code
        gone = runner.poll_until(lambda kv: kv is None, 5, "after-exit")
        time.sleep(0.1)
        result["checks"]["deleted_after_exit"] = not runner.status_path.exists()
        result["checks"]["deleted_tmp_after_exit"] = not (
            STATUS_DIR / f"{runner.pid}.kv.tmp"
        ).exists()

        # Validate idle -> busy -> idle ordering from observed transitions.
        states = []
        for tr in list(runner.transitions):
            kv = tr["kv"]
            if kv and kv.get("state") and (not states or states[-1] != kv["state"]):
                states.append(kv["state"])
        result["checks"]["state_sequence"] = states

        result["passed"] = bool(
            startup_fields_ok
            and kv_busy is not None
            and kv_busy.get("state") == "busy"
            and kv_idle2 is not None
            and kv_idle2.get("state") == "idle"
            and result["checks"]["deleted_after_exit"]
            and result["checks"]["deleted_tmp_after_exit"]
            and states == ["idle", "busy", "idle"]
        )
        return result
    finally:
        if runner.proc.poll() is None:
            runner.shutdown(signal_first=False)
        cleanup_own_file(runner.pid)


def run_sigterm_test():
    result = {"passed": False}
    runner = RpcRunner("sigterm")
    runner.start()
    try:
        kv_idle = runner.poll_until(lambda kv: kv and kv.get("state") == "idle", 30, "startup")
        result["startup_idle"] = kv_idle is not None
        if kv_idle is None:
            return result
        time.sleep(1.0)  # let Pi finish its own handler registration
        code = runner.shutdown(signal_first=True)
        result["exit_code"] = code
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline and runner.status_path.exists():
            time.sleep(0.05)
        result["deleted_after_sigterm"] = not runner.status_path.exists()
        result["deleted_tmp_after_sigterm"] = not (
            STATUS_DIR / f"{runner.pid}.kv.tmp"
        ).exists()
        result["passed"] = bool(
            result["deleted_after_sigterm"] and result["deleted_tmp_after_sigterm"]
        )
        return result
    finally:
        if runner.proc.poll() is None:
            runner.shutdown(signal_first=False)
        cleanup_own_file(runner.pid)


def main():
    LOG_PATH.write_text("", encoding="utf-8")
    # Rebuild our dedicated empty rpc cwd (inside this subproject's tmp/ only).
    preexisting = list(RPC_CWD.iterdir()) if RPC_CWD.exists() else []
    if preexisting:
        log(f"setup: clearing rpc-test dir={RPC_CWD} entries={[p.name for p in preexisting]}")
        shutil.rmtree(RPC_CWD)
    RPC_CWD.mkdir(parents=True, exist_ok=True)
    log(f"setup: rpc-test dir={RPC_CWD} entries={[p.name for p in RPC_CWD.iterdir()]}")
    log(f"setup: status dir exists={STATUS_DIR.exists()} path={STATUS_DIR}")
    log(f"setup: extension={EXT} exists={EXT.exists()}")

    main_result = run_main_test()
    log(f"MAIN RESULT: passed={main_result.get('passed')} checks={json.dumps(main_result.get('checks', {}), ensure_ascii=False)}")

    sig_result = run_sigterm_test()
    log(f"SIGTERM RESULT: {json.dumps(sig_result, ensure_ascii=False)}")

    out = {
        "timestamp": time.strftime("%Y-%m-%d %H:%M:%S"),
        "extension": str(EXT),
        "status_dir": str(STATUS_DIR),
        "main": main_result,
        "sigterm": sig_result,
        "overall_passed": bool(main_result.get("passed") and sig_result.get("passed")),
    }
    RESULT_PATH.write_text(json.dumps(out, ensure_ascii=False, indent=2), encoding="utf-8")
    log(f"OVERALL PASSED={out['overall_passed']}")
    return 0 if out["overall_passed"] else 1


if __name__ == "__main__":
    sys.exit(main())
