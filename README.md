# sandboxing

The same threats, tested on three operating systems. Small programs, built from
scratch, to learn how each OS confines a process. Each gets its own directory,
because each has its own model.

| Directory | Mechanism | Status |
|---|---|---|
| [`linux/`](linux/) | Namespaces (what a process can see), later cgroups (what it can use) | in progress |
| `macos/` | Seatbelt: policy on what a process can do | planned |
| `windows/` | AppContainer: restrict a process's identity | planned |

## Linux: `linux-sandbox`

The goal is a shell where you appear as root and see only your own processes,
without ever using sudo. That's user, PID, and mount namespaces doing their
job.

Inside a Linux machine, `make run` starts it and `make test` checks it.

The name is shared with Bazel's own `linux-sandbox`; this one is unrelated.

> This is a learning project, not a secure sandbox. Don't run untrusted
> code in it.
