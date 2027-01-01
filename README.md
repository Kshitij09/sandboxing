# sandboxing

Minimal process sandboxes for Linux, macOS and Windows, written in C to show how
each OS isolates a process: namespaces on Linux, Seatbelt on macOS, process
security environments on Windows.

A Python CLI will later wrap all three behind a common profile for filesystem
access, network access and resource limits.

Only Linux is in progress. This is for demonstration, not for running untrusted
code.

## Linux

[`linux/linux-sandbox.c`](linux/linux-sandbox.c) runs a given command, or a shell
by default, as root in its own user, PID and mount namespaces. It can't see or
signal other processes, but it can still use your files and the network.

On a Linux machine:

- `make run` starts a shell
- `make test` runs the tests
- `make probe` runs the escape tests

[`linux/steps/`](linux/steps) keeps a copy of the program at each earlier step,
as one file or a directory; `make 01-exec` builds one.

## Escape tests

[`probes/escape.py`](probes/escape.py) attempts to break out of the sandbox, and
repeats the same attempts unsandboxed as a control. It only touches files and
processes it creates.

| Can a sandboxed process | Linux |
|---|---|
| read or change files outside? | yes |
| see or signal other processes? | no |
| reach the network? | yes |
| exhaust memory or processes? | yes |
| leave processes behind? | only if `linux-sandbox` is killed |
