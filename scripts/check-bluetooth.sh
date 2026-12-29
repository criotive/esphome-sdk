#!/usr/bin/env bash
#
# check-bluetooth.sh — Bluetooth is in the image only when a firmware asks for it, and never in safe mode.
#
# Off, neither the generated main.cpp nor the ESP-IDF options have it: its flash and memory are not
# spent. On, setup_bluetooth starts only after should_enter_safe_mode(), the last thing a device in a
# boot loop runs.
#
# Usage:
#   check-bluetooth.sh off|on FIXTURE     # generates its code with `esphome compile --only-generate`
#   check-bluetooth.sh --self-test
set -uo pipefail

# Prints the first problem of a build folder, or nothing.
check() {
  local wanted="$1" main options in_code in_options
  main="$(find "$2" -name main.cpp | head -1)"
  options="$(find "$2" -maxdepth 1 -name 'sdkconfig.*' | head -1)"
  if [ -z "$main" ] || [ -z "$options" ]; then echo "the code was not generated"; return; fi
  in_code="$(grep -ciE 'setup_bluetooth::|esp32_ble' "$main")"
  in_options="$(grep -cx 'CONFIG_BT_ENABLED=y' "$options")"
  if [ "$wanted" = off ]; then
    [ "$in_code" -eq 0 ] || echo "the code has Bluetooth"
    [ "$in_options" -eq 0 ] || echo "the ESP-IDF options have Bluetooth"
    return
  fi
  [ "$in_options" -gt 0 ] || echo "the ESP-IDF options do not have Bluetooth"
  awk '
    /new\(.*setup_bluetooth::SetupBluetooth/ { if (!bluetooth) bluetooth = NR }
    /should_enter_safe_mode\(/ { if (!safe) safe = NR }
    END {
      if (!bluetooth) print "setup_bluetooth is missing"
      else if (!safe) print "safe_mode is missing"
      else if (bluetooth < safe) print "setup_bluetooth starts before safe_mode"
    }' "$main"
}

self_test() {
  local rc=0 dir bt='  new(b) setup_bluetooth::SetupBluetooth();' safe='  if (safe->should_enter_safe_mode(50)) return;'
  dir="$(mktemp -d)"
  mkdir -p "$dir/src"
  expect() {
    local wanted="$1" mode="$2" option="$3" got
    shift 3
    printf '%s\n' "$@" >"$dir/src/main.cpp"
    echo "$option" >"$dir/sdkconfig.x"
    got="$(check "$mode" "$dir")"
    if { [ "$wanted" = ok ] && [ -z "$got" ]; } || { [ "$wanted" = bad ] && [ -n "$got" ]; }; then
      echo "self-test: PASS — ${mode} ${wanted}: ${got:-as it must be}"
    else
      echo "self-test: FAILED — ${mode}: expected ${wanted}, got '${got}'"; rc=1
    fi
  }
  expect ok off '' "$safe"
  expect bad off '' "$safe" "$bt"
  expect bad off '' "$safe" '  new(e) esp32_ble::ESP32BLE();'
  expect bad off 'CONFIG_BT_ENABLED=y' "$safe"
  expect ok on 'CONFIG_BT_ENABLED=y' "$safe" "$bt"
  expect bad on 'CONFIG_BT_ENABLED=y' "$bt" "$safe"
  expect bad on 'CONFIG_BT_ENABLED=y' "$safe"
  expect bad on 'CONFIG_BT_ENABLED=y' "$bt"
  expect bad on '' "$safe" "$bt"
  rm "$dir/src/main.cpp"
  if [ -n "$(check off "$dir")" ]; then echo "self-test: PASS — no code"; else echo "self-test: FAILED — no code"; rc=1; fi
  rm -rf "$dir"
  return "$rc"
}

main() {
  case "${1:-}" in
    --self-test) self_test; return ;;
    on|off) [ -n "${2:-}" ] || { echo "usage: check-bluetooth.sh off|on FIXTURE" >&2; return 2; } ;;
    *) echo "usage: check-bluetooth.sh off|on FIXTURE | --self-test" >&2; return 2 ;;
  esac
  local data problem
  data="$(mktemp -d)"
  if ! ESPHOME_DATA_DIR="$data" "${ESPHOME:-esphome}" compile --only-generate "$2" >"$data/log" 2>&1; then
    tail -20 "$data/log"
    problem="the code was not generated"
  else
    problem="$(check "$1" "$(find "$data/build" -mindepth 1 -maxdepth 1 -type d | head -1)")"
  fi
  rm -rf "$data"
  if [ -n "$problem" ]; then
    echo "check-bluetooth: FAIL — $2 ($1): $problem"
    return 1
  fi
  echo "check-bluetooth: ok — $2 ($1)"
}

main "$@"
