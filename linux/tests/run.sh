#!/usr/bin/env bash
# Behavior tests for linux-sandbox. Run inside the Linux VM: `make test`.
# Each check runs linux-sandbox, then compares its exit status (and output where
# relevant) with what a shell would report for the same command.
set -u

BIN="$(realpath "${1:-out/linux-sandbox}")"
[[ "$(uname -s)" == Linux ]] || { echo "run this inside the Linux VM" >&2; exit 2; }
[[ -x "$BIN" ]] || { echo "no binary at $BIN (run make)" >&2; exit 2; }

# Work in a scratch dir: core dumps land in the crashing process's cwd.
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
cd "$TMP"

if [[ -t 1 ]]; then GREEN=$'\e[32m' RED=$'\e[31m' DIM=$'\e[2m' RESET=$'\e[0m'
else GREEN='' RED='' DIM='' RESET=''; fi

pass=0 fail=0

# check <name> <expected status> <expected stdout or "-" to skip> -- <cmd...>
# stdin comes from $STDIN (empty by default).
check() {
  local name="$1" want_status="$2" want_out="$3"
  shift 4
  local out status
  out="$(printf '%s' "${STDIN:-}" | "$BIN" "$@" 2>"$TMP/stderr")"
  status=$?
  if [[ "$status" == "$want_status" && ( "$want_out" == - || "$out" == "$want_out" ) ]]; then
    pass=$((pass + 1))
    echo "${GREEN}PASS${RESET} $name"
  else
    fail=$((fail + 1))
    echo "${RED}FAIL${RESET} $name"
    echo "     status: want $want_status, got $status"
    [[ "$want_out" == - ]] || echo "     stdout: want $(printf '%q' "$want_out"), got $(printf '%q' "$out")"
    [[ -s "$TMP/stderr" ]] && sed 's/^/     stderr: /' "$TMP/stderr"
  fi
}

echo "${DIM}# normal exits${RESET}"
check "exit 0"                 0   -   -- sh -c 'exit 0'
check "exit 3"                 3   -   -- sh -c 'exit 3'
check "exit 255"               255 -   -- sh -c 'exit 255'

echo "${DIM}# killed by a signal (shell convention: 128 + signal number)${RESET}"
check "SIGTERM -> 143"         143 -   -- sh -c 'kill -TERM $$'
check "SIGKILL -> 137"         137 -   -- sh -c 'kill -KILL $$'
check "SIGINT  -> 130"         130 -   -- sh -c 'trap - INT; kill -INT $$'
# Core dump sets an extra bit in wstatus; only the right macro gets this right.
check "SIGQUIT + core -> 131"  131 -   -- sh -c 'ulimit -c unlimited; kill -QUIT $$'

echo "${DIM}# exec failures (same as env(1))${RESET}"
check "not found -> 127"       127 -   -- ./no-such-command
printf 'echo hi\n' > not-executable
check "not executable -> 126"  126 -   -- ./not-executable

echo "${DIM}# arguments, stdio, default command${RESET}"
check "args passed as-is"      0 "a|b c|" -- printf '%s|' a 'b c'
check "output not duplicated"  0 "once"   -- echo once
STDIN=$'echo from-default-sh\nexit 4\n' \
check "no args runs /bin/sh"   4 "from-default-sh" --

echo "${DIM}# process structure${RESET}"
check "command is linux-sandbox's child" 0 "linux-sandbox" -- sh -c 'cat /proc/$PPID/comm'

echo
echo "$pass passed, $fail failed"
[[ $fail -eq 0 ]]
