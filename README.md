# tinybox

A tiny Linux sandbox written in C, built from scratch to learn how
containers work under the hood.

Run a shell inside tinybox and you'll appear as root and see only your own
processes, without ever using sudo. That's user, PID, and mount namespaces
doing their job.

> This is a learning project, not a secure sandbox. Don't run untrusted
> code in it.

