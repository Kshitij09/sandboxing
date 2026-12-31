#!/usr/bin/env python3
"""Behavior tests for linux-sandbox. Run inside the Linux VM: `make test`.

    test_sandbox.py path/to/linux-sandbox [unittest args...]

Exit statuses should be what a shell would report for the same command.
"""

import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from contextlib import contextmanager
from pathlib import Path

TIMEOUT_S = 10
SANDBOX = None  # set from the command line


def mounts(pid="self"):
    return Path(f"/proc/{pid}/mountinfo").read_text().splitlines()


def proc_mounts(lines):
    return [line for line in lines if line.split()[4] == "/proc"]


class SandboxTest(unittest.TestCase):
    def setUp(self):
        # Core dumps land in the crashing process's working directory.
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = Path(tmp.name)

    def check(self, *command, status=0, stdout=None, stdin=""):
        """Runs a command in the sandbox and compares its status and stdout."""
        result = subprocess.run(
            [SANDBOX, *command],
            input=stdin,
            capture_output=True,
            text=True,
            cwd=self.dir,
            timeout=TIMEOUT_S,
        )
        self.assertEqual(result.returncode, status, f"stderr: {result.stderr}")
        if stdout is not None:
            self.assertEqual(result.stdout, stdout, f"stderr: {result.stderr}")

    @contextmanager
    def sleeping(self):
        """Runs `sleep` in the sandbox. Yields the sandbox process and the PID of
        `sleep` as seen from outside."""
        sandbox = subprocess.Popen([SANDBOX, "sleep", str(TIMEOUT_S)], cwd=self.dir)
        child = None
        try:
            child = self.wait_for_child(sandbox.pid, "sleep")
            yield sandbox, child
        finally:
            # Killing only the sandbox would leave its child running.
            if child is not None and sandbox.poll() is None:
                os.kill(child, signal.SIGKILL)
            sandbox.wait(timeout=2 * TIMEOUT_S)

    def wait_for_child(self, parent, name):
        deadline = time.monotonic() + TIMEOUT_S / 2
        while time.monotonic() < deadline:
            found = subprocess.run(
                ["pgrep", "-P", str(parent), "-x", name],
                capture_output=True,
                text=True,
            )
            if found.returncode == 0:
                return int(found.stdout)
            time.sleep(0.02)
        self.fail(f"{name} isn't a direct child of linux-sandbox")


class ExitStatus(SandboxTest):
    def test_passes_on_exit_code(self):
        for code in (0, 3, 255):
            with self.subTest(code=code):
                self.check("sh", "-c", f"exit {code}", status=code)

    def test_command_not_found(self):
        self.check("./no-such-command", status=127)

    def test_command_not_executable(self):
        (self.dir / "not-executable").write_text("echo hi\n")
        self.check("./not-executable", status=126)


class KilledBySignal(SandboxTest):
    # The command is PID 1 in its namespace, so it ignores signals it has no handler
    # for (pid_namespaces(7), "The namespace init process"). Needs an init as PID 1.
    # An expected failure that starts to pass fails the run.

    @unittest.expectedFailure
    def test_sigterm_to_itself(self):
        self.check("sh", "-c", "kill -TERM $$", status=128 + signal.SIGTERM)

    @unittest.expectedFailure
    def test_sigkill_to_itself(self):
        self.check("sh", "-c", "kill -KILL $$", status=128 + signal.SIGKILL)

    @unittest.expectedFailure
    def test_sigquit_to_itself_with_core_dump(self):
        self.check(
            "sh",
            "-c",
            "ulimit -c unlimited; kill -QUIT $$",
            status=128 + signal.SIGQUIT,
        )

    def test_sigint_to_itself(self):
        self.check("sh", "-c", "trap - INT; kill -INT $$", status=128 + signal.SIGINT)

    def test_sigkill_from_outside(self):
        with self.sleeping() as (sandbox, child):
            os.kill(child, signal.SIGKILL)
            status = sandbox.wait(timeout=TIMEOUT_S)
        self.assertEqual(status, 128 + signal.SIGKILL)

    def test_crash_with_core_dump(self):
        # A core dump sets an extra bit in wstatus, which mustn't leak into ours.
        crash = 'exec python3 -c "import ctypes; ctypes.string_at(0)"'
        self.check(
            "sh", "-c", f"ulimit -c unlimited; {crash}", status=128 + signal.SIGSEGV
        )


class Command(SandboxTest):
    def test_args_passed_as_is(self):
        self.check("printf", "%s|", "a", "b c", stdout="a|b c|")

    def test_output_not_duplicated(self):
        self.check("echo", "once", stdout="once\n")

    def test_default_command_is_sh(self):
        self.check(
            stdin="echo from-default-sh\nexit 4\n",
            status=4,
            stdout="from-default-sh\n",
        )


class PidNamespace(SandboxTest):
    def test_command_is_pid_1(self):
        self.check("sh", "-c", "echo $$", stdout="1\n")

    def test_parent_is_not_visible(self):
        self.check("sh", "-c", "echo $PPID", stdout="0\n")

    def test_ps_sees_only_the_sandbox(self):
        self.check("sh", "-c", "ps -e -o comm=; true", stdout="sh\nps\n")


class MountNamespace(SandboxTest):
    def test_proc_mount_stays_in_the_sandbox(self):
        before = mounts()
        with self.sleeping() as (_, child):
            during = mounts()
            inside = mounts(child)
        self.assertGreater(
            len(proc_mounts(inside)), len(proc_mounts(before)), "no new /proc inside"
        )
        self.assertEqual(during, before, "host mounts changed during the run")
        self.assertEqual(mounts(), before, "host mounts changed after the run")


if __name__ == "__main__":
    if sys.platform != "linux":
        sys.exit("run this inside the Linux VM")
    if len(sys.argv) < 2 or not os.access(sys.argv[1], os.X_OK):
        sys.exit(f"usage: {sys.argv[0]} path/to/linux-sandbox [unittest args...]")
    SANDBOX = os.path.realpath(sys.argv.pop(1))
    unittest.main()
