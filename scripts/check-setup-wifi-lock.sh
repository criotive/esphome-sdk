#!/usr/bin/env bash
#
# check-setup-wifi-lock.sh — the setup Wi-Fi is locked before anything can start it.
#
# In safe mode a device runs only what the generated main.cpp does before should_enter_safe_mode().
# The access point is there, so setup_wifi's lock() must be too, after the last set_ap(): otherwise a
# device in a boot loop raises an open network whose portal accepts a firmware upload.
#
# Usage:
#   check-setup-wifi-lock.sh FIXTURE     # generates its code with `esphome compile --only-generate`
#   check-setup-wifi-lock.sh --self-test
set -uo pipefail

# Prints the first problem of a generated main.cpp, or nothing.
check() {
  awk '
    /->set_ap\(/ { ap = NR }
    /->lock\(\);/ { if (!lock) lock = NR }
    /should_enter_safe_mode\(/ { if (!safe) safe = NR }
    END {
      if (!ap) print "no access point is configured"
      else if (!lock) print "the access point is never locked"
      else if (lock < ap) print "it is locked before its last set_ap(), which replaces the password"
      else if (!safe) print "safe_mode is missing"
      else if (safe < lock) print "it is locked only after safe_mode"
    }' "$1"
}

self_test() {
  local rc=0 file ap='  wifi->set_ap(ap);' lock='  setup->lock();' safe='  if (safe->should_enter_safe_mode(50)) return;'
  file="$(mktemp)"
  expect() {
    local wanted="$1" got
    shift
    printf '%s\n' "$@" >"$file"
    got="$(check "$file")"
    if { [ "$wanted" = ok ] && [ -z "$got" ]; } || { [ "$wanted" = bad ] && [ -n "$got" ]; }; then
      echo "self-test: PASS — ${wanted}: ${got:-in order}"
    else
      echo "self-test: FAILED — expected ${wanted}, got '${got}'"; rc=1
    fi
  }
  expect ok "$ap" "$lock" "$safe"
  expect bad "$ap" "$safe" "$lock"
  expect bad "$lock" "$ap" "$safe"
  expect bad "$ap" "$safe"
  expect bad "$lock" "$safe"
  expect bad "$ap" "$lock"
  rm -f "$file"
  return "$rc"
}

main() {
  case "${1:-}" in
    --self-test) self_test; return ;;
    "") echo "usage: check-setup-wifi-lock.sh FIXTURE | --self-test" >&2; return 2 ;;
  esac
  local data problem rc=0
  data="$(mktemp -d)"
  if ! ESPHOME_DATA_DIR="$data" "${ESPHOME:-esphome}" compile --only-generate "$1" >"$data/log" 2>&1; then
    tail -20 "$data/log"
    problem="the code was not generated"
  else
    problem="$(check "$(find "$data/build" -name main.cpp | head -1)")"
  fi
  rm -rf "$data"
  if [ -n "$problem" ]; then
    echo "check-setup-wifi-lock: FAIL — $1: $problem"
    return 1
  fi
  echo "check-setup-wifi-lock: ok — $1"
}

main "$@"
