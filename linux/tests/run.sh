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

# report <name> <expected status> <expected stdout or "-" to skip> <status> <stdout>
report() {
  local name="$1" want_status="$2" want_out="$3" status="$4" out="$5"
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

# check <name> <expected status> <expected stdout or "-" to skip> -- <cmd...>
# stdin comes from $STDIN (empty by default).
check() {
  local name="$1" want_status="$2" want_out="$3"
  shift 4
  local out status
  out="$(printf '%s' "${STDIN:-}" | "$BIN" "$@" 2>"$TMP/stderr")"
  status=$?
  report "$name" "$want_status" "$want_out" "$status" "$out"
}

# Something that should work but doesn't yet. Fails once it works, so that it gets
# turned into a normal check.
# known_failure <name> <expected status> -- <cmd...>
known_failure() {
  local name="$1" want_status="$2" status
  shift 3
  "$BIN" "$@" </dev/null >/dev/null 2>"$TMP/stderr"
  status=$?
  if [[ "$status" == "$want_status" ]]; then
    fail=$((fail + 1))
    echo "${RED}FAIL${RESET} $name: now works, make it a normal check"
  else
    echo "KNOWN FAILURE $name: want $want_status, got $status"
  fi
}

# Runs `sleep` in the sandbox in the background. Sets $sandbox and $child to the
# PIDs seen from outside. Finding $child at all shows that the command is
# linux-sandbox's direct child.
start_sleep() {
  child=''
  "$BIN" sleep 10 2>"$TMP/stderr" &
  sandbox=$!
  for _ in {1..50}; do
    child="$(pgrep -P "$sandbox" -x sleep)" && break
    sleep 0.1
  done
}

# Kills that `sleep` from outside and returns linux-sandbox's exit status.
kill_sleep() {
  [[ -n "$child" ]] && kill -KILL "$child"
  wait "$sandbox" 2>/dev/null
}

check_killed_from_outside() {
  start_sleep
  kill_sleep
  report "$1" 137 - $? ''
}

# The sandbox must have its own /proc mount, and the host must never see it.
check_mounts_dont_leak() {
  local before during after inside out=''
  before="$(cat /proc/self/mountinfo)"
  start_sleep
  during="$(cat /proc/self/mountinfo)"
  inside="$(grep -c ' /proc ' "/proc/$child/mountinfo")"
  kill_sleep
  after="$(cat /proc/self/mountinfo)"
  [[ "$inside" -gt "$(grep -c ' /proc ' <<<"$before")" ]] || out+='no new /proc inside;'
  [[ "$during" == "$before" ]] || out+='host changed during the run;'
  [[ "$after" == "$before" ]] || out+='host changed after the run;'
  report "$1" 0 '' 0 "$out"
}

echo "${DIM}# normal exits${RESET}"
check "exit 0"                 0   -   -- sh -c 'exit 0'
check "exit 3"                 3   -   -- sh -c 'exit 3'
check "exit 255"               255 -   -- sh -c 'exit 255'

echo "${DIM}# killed by a signal (shell convention: 128 + signal number)${RESET}"
# The command is PID 1 in its namespace, so it ignores signals it has no handler
# for (pid_namespaces(7), "The namespace init process"). Needs an init as PID 1.
known_failure "SIGTERM -> 143"        143 -- sh -c 'kill -TERM $$'
known_failure "SIGKILL -> 137"        137 -- sh -c 'kill -KILL $$'
known_failure "SIGQUIT + core -> 131" 131 -- sh -c 'ulimit -c unlimited; kill -QUIT $$'
check "SIGINT  -> 130"         130 -   -- sh -c 'trap - INT; kill -INT $$'
check_killed_from_outside "SIGKILL from outside -> 137"
# Core dump sets an extra bit in wstatus; only the right macro gets this right.
check "SIGSEGV + core -> 139"  139 -   -- \
  sh -c 'ulimit -c unlimited; exec python3 -c "import ctypes; ctypes.string_at(0)"'

echo "${DIM}# exec failures (same as env(1))${RESET}"
check "not found -> 127"       127 -   -- ./no-such-command
printf 'echo hi\n' > not-executable
check "not executable -> 126"  126 -   -- ./not-executable

echo "${DIM}# arguments, stdio, default command${RESET}"
check "args passed as-is"      0 "a|b c|" -- printf '%s|' a 'b c'
check "output not duplicated"  0 "once"   -- echo once
STDIN=$'echo from-default-sh\nexit 4\n' \
check "no args runs /bin/sh"   4 "from-default-sh" --

echo "${DIM}# PID namespace${RESET}"
check "command is PID 1"            0 "1"        -- sh -c 'echo $$'
check "parent isn't visible"        0 "0"        -- sh -c 'echo $PPID'
check "ps sees only the sandbox"    0 $'sh\nps' -- sh -c 'ps -e -o comm=; true'

echo "${DIM}# mount namespace${RESET}"
check_mounts_dont_leak "/proc mount stays in the sandbox"

echo
echo "$pass passed, $fail failed"
[[ $fail -eq 0 ]]
