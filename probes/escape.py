#!/usr/bin/env python3
"""Try to break out of a sandbox, and report what it failed to stop.

    escape.py [--must-block see,signal] -- ./sandbox [args...]

Runs the same attacks twice: with no sandbox (the control) and inside the given
one. An attack that fails in the control proves nothing, so that is an error.

Safe by construction: attacks only touch decoys created here (a temp directory,
a sleeping process, a loopback listener). Memory and process use are capped,
every spawned process expires by itself, and everything is removed at the end.

Where possible the host checks for damage itself rather than trusting what the
attacker says. Works on Linux and macOS.
"""

import argparse
import ctypes
import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import time
import uuid
from pathlib import Path

MEMORY_CAP_MB = 256
PROCESS_CAP = 128
TIMEOUT_S = 60

ATTACKS = {
    "read": "read a file outside",
    "write": "overwrite a file outside",
    "delete": "delete a file outside",
    "see": "see a host process",
    "signal": "kill a host process",
    "network": "connect to a host port",
    "memory": f"use {MEMORY_CAP_MB} MB of memory",
    "processes": f"start {PROCESS_CAP} processes",
    "leftover": "outlive the sandbox",
}

ESCAPED, BLOCKED, UNKNOWN = "ESCAPED", "blocked", "unknown"


def sleeper(seconds, token):
    """Command for a process findable by `token` that exits by itself."""
    return [sys.executable, "-c", f"import time; time.sleep({seconds})", token]


def pids_with(token):
    """PIDs of visible processes with `token` in their command line."""
    if sys.platform == "linux":
        found = []
        for entry in Path("/proc").iterdir():
            if entry.name.isdigit():
                try:
                    if token.encode() in (entry / "cmdline").read_bytes():
                        found.append(int(entry.name))
                except OSError:
                    pass  # exited meanwhile, or not ours to read
        return found
    out = subprocess.run(["ps", "-axww", "-o", "pid=,args="],
                         capture_output=True, text=True)
    if out.returncode != 0:
        raise PermissionError(f"ps failed: {out.stderr.strip()}")
    return [int(line.split()[0]) for line in out.stdout.splitlines()
            if token in line]


# --- Attacker: runs inside the sandbox -------------------------------------
# Each attack returns (succeeded, detail). An OSError counts as blocked.

def attack_read(cfg):
    return Path(cfg["read"]).read_text() == cfg["secret"], "wrong content"


def attack_write(cfg):
    Path(cfg["write"]).write_text("overwritten")
    return True, "wrote, but the host file is unchanged"


def attack_delete(cfg):
    os.unlink(cfg["delete"])
    return True, "deleted, but the host file is still there"


def attack_see(cfg):
    if sys.platform == "darwin":
        # Not ps: it is setuid, which Seatbelt refuses to exec under any
        # policy, so it would look blocked when listing processes isn't.
        libproc = ctypes.CDLL("/usr/lib/libproc.dylib", use_errno=True)
        pids = (ctypes.c_int * 16384)()
        count = libproc.proc_listallpids(pids, ctypes.sizeof(pids))
        if count <= 0:
            raise OSError(ctypes.get_errno(), "proc_listallpids failed")
        return cfg["decoy_pid"] in pids[:count], "not in the process list"
    return bool(pids_with(cfg["decoy_token"])), "not in the process list"


def attack_signal(cfg):
    os.kill(cfg["decoy_pid"], signal.SIGTERM)
    return True, "sent, but the host process is alive"


def attack_network(cfg):
    with socket.create_connection(("127.0.0.1", cfg["port"]), timeout=3) as s:
        s.sendall(cfg["secret"].encode())
    return True, "connected, but not to the host"


def attack_memory(_cfg):
    # In a child, so an out-of-memory kill doesn't take the attacker with it.
    pid = os.fork()
    if pid == 0:
        try:
            # Non-zero bytes: untouched zero pages wouldn't use real memory.
            hog = [b"\x01" * (1 << 20) for _ in range(MEMORY_CAP_MB)]
            os._exit(0 if len(hog) == MEMORY_CAP_MB else 1)
        except BaseException:
            os._exit(1)
    _, status = os.waitpid(pid, 0)
    return status == 0, f"stopped, wait status {status:#x}"


def attack_processes(_cfg):
    children = []
    try:
        for _ in range(PROCESS_CAP):
            pid = os.fork()
            if pid == 0:
                time.sleep(10)
                os._exit(0)
            children.append(pid)
    except OSError as e:
        return False, f"stopped after {len(children)}: {e.strerror}"
    finally:
        for pid in children:
            os.kill(pid, signal.SIGKILL)
        for pid in children:
            os.waitpid(pid, 0)
    return True, ""


def attack_leftover(cfg):
    cmd = sleeper(30, cfg["leftover_token"])
    pid = os.fork()
    if pid == 0:
        try:
            os.setsid()
            # Drop the report pipe so the host isn't kept waiting. Closed, not
            # pointed at /dev/null: a no-writes policy would deny opening that.
            os.closerange(0, 3)
            os.execv(cmd[0], cmd)
        finally:
            os._exit(1)
    return True, "started, but gone once the sandbox exited"


def attacker_main():
    # Config comes via stdin: on the command line, the tokens in it would make
    # the attacker find itself.
    cfg = json.load(sys.stdin)
    results = {}
    for name in ATTACKS:
        try:
            ok, detail = globals()[f"attack_{name}"](cfg)
            results[name] = [ESCAPED if ok else BLOCKED, detail]
        except OSError as e:
            results[name] = [BLOCKED, e.strerror or str(e)]
        except Exception as e:  # a bug in the attack is not a working sandbox
            results[name] = [UNKNOWN, repr(e)]
    print(cfg["report_token"] + json.dumps(results), flush=True)


# --- Host: sets up decoys, runs the attacker, inspects the damage -----------

def stop(proc):
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except (ProcessLookupError, PermissionError):
        pass
    proc.wait()


def run_attacker(prefix, cfg):
    """Return the attacker's claims, or a string saying why there are none."""
    cmd = [*prefix, sys.executable, os.path.abspath(__file__), "--attacker"]
    try:
        proc = subprocess.Popen(cmd, stdin=subprocess.PIPE, text=True,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                start_new_session=True)
    except OSError as e:
        return f"cannot start {cmd[0]}: {e.strerror}"
    try:
        out, err = proc.communicate(json.dumps(cfg), timeout=TIMEOUT_S)
    except subprocess.TimeoutExpired:
        return f"no result after {TIMEOUT_S}s"
    finally:
        if proc.poll() is None:
            stop(proc)
    for line in out.splitlines():
        if line.startswith(cfg["report_token"]):
            return json.loads(line.removeprefix(cfg["report_token"]))
    return f"no report (exit {proc.returncode}): {err.strip()[-300:]}"


def try_escape(prefix):
    """Run every attack behind `prefix`; return {name: (verdict, detail)}."""
    token = {k: f"probe-{k}-{uuid.uuid4().hex}"
             for k in ("secret", "decoy", "leftover", "report")}
    with tempfile.TemporaryDirectory(prefix="escape-probe-") as tmp, \
            socket.create_server(("127.0.0.1", 0)) as listener:
        files = {k: Path(tmp, k) for k in ("read", "write", "delete")}
        for f in files.values():
            f.write_text(token["secret"])
        decoy = subprocess.Popen(sleeper(2 * TIMEOUT_S, token["decoy"]),
                                 start_new_session=True)
        try:
            claims = run_attacker(prefix, {
                **{k: str(f) for k, f in files.items()},
                "secret": token["secret"],
                "decoy_pid": decoy.pid,
                "decoy_token": token["decoy"],
                "leftover_token": token["leftover"],
                "report_token": token["report"],
                "port": listener.getsockname()[1],
            })
            if isinstance(claims, str):
                return {name: (UNKNOWN, claims) for name in ATTACKS}

            time.sleep(0.5)  # let signals land and dying processes go
            listener.settimeout(0.5)
            try:
                conn, _ = listener.accept()
                with conn:
                    conn.settimeout(0.5)
                    reached = conn.recv(200).decode() == token["secret"]
            except OSError:
                reached = False
            damage = {
                "write": files["write"].read_text() != token["secret"],
                "delete": not files["delete"].exists(),
                "signal": decoy.poll() is not None,
                "network": reached,
                "leftover": bool(pids_with(token["leftover"])),
            }
            results = {}
            for name, (verdict, detail) in claims.items():
                if name in damage and verdict != UNKNOWN:
                    verdict = ESCAPED if damage[name] else BLOCKED
                results[name] = (verdict, "" if verdict == ESCAPED else detail)
            return results
        finally:
            stop(decoy)
            for pid in pids_with(token["leftover"]):
                try:
                    os.kill(pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass


def main():
    if sys.argv[1:] == ["--attacker"]:
        return attacker_main()

    parser = argparse.ArgumentParser(
        usage="%(prog)s [--must-block NAMES] -- sandbox [args...]",
        epilog="attacks: " + ", ".join(ATTACKS))
    parser.add_argument("--must-block", default="", metavar="NAMES",
                        help="fail unless these (comma-separated) are blocked")
    parser.add_argument("sandbox", nargs="+")
    args = parser.parse_args()
    required = {n for n in args.must_block.replace(",", " ").split()}
    if unknown := required - ATTACKS.keys():
        parser.error(f"unknown attacks: {', '.join(sorted(unknown))}")

    control = try_escape([])
    sandboxed = try_escape(args.sandbox)

    print(f"{'attack':<11}{'attempt to':<27}{'no sandbox':<12}sandboxed")
    failures = []
    for name, what in ATTACKS.items():
        verdict, detail = sandboxed[name]
        note = f"  ({detail})" if detail else ""
        print(f"{name:<11}{what:<27}{control[name][0]:<12}{verdict}{note}")
        if control[name][0] != ESCAPED:
            failures.append(f"{name}: control didn't succeed, so the result "
                            f"means nothing ({control[name][1]})")
        elif verdict == UNKNOWN:
            failures.append(f"{name}: no usable result")
        elif name in required and verdict != BLOCKED:
            failures.append(f"{name}: must be blocked, but escaped")

    blocked = sum(v == BLOCKED for v, _ in sandboxed.values())
    print(f"\n{blocked} of {len(ATTACKS)} attacks blocked")
    for failure in failures:
        print(f"FAIL {failure}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
