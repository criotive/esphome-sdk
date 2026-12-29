#!/usr/bin/env bash
#
# check-mandatory.sh — every way tests/mandatory/ takes a mandatory part away is refused, by name.
#
# Each case is one change on top of a validate fixture. It must fail `esphome config` with the text
# of its first line, `# expect: <text>`: a failed git fetch also exits non-zero and proves nothing.
# Needs the fixtures materialized (materialize-sdk-ref.sh).
#
# Usage:
#   check-mandatory.sh [ROOT]
#   check-mandatory.sh --self-test
set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
HEADER="missing what every criotive device must have"

check_case() {
  local file="$1" expect out
  expect="$(sed -nE '1s/^# expect: (.+)$/\1/p' "$file")"
  if [ -z "$expect" ]; then
    echo "check-mandatory: FAIL — $file does not start with '# expect: <text>'"; return 1
  fi
  if out="$("${ESPHOME:-esphome}" config "$file" 2>&1)"; then
    echo "check-mandatory: FAIL — $file was accepted"; return 1
  fi
  # ESPHome wraps nothing, but colours and indents: compare on one line without escapes.
  out="$(sed -E 's/\x1b\[[0-9;]*m//g' <<<"$out" | tr -s ' \n' ' ')"
  if [[ "$out" != *"$HEADER"* || "$out" != *"$expect"* ]]; then
    echo "check-mandatory: FAIL — $file failed for another reason:"; tail -c 600 <<<"$out"; return 1
  fi
  echo "check-mandatory: ok — $(basename "$file" .yaml)"
}
export -f check_case
export HEADER

check_root() {
  local data rc=0 files
  mapfile -t files < <(find "$1/tests/mandatory" -name '*.yaml' 2>/dev/null | sort)
  if [ "${#files[@]}" -eq 0 ]; then
    echo "check-mandatory: no cases in $1/tests/mandatory"; return 1
  fi
  # One data directory, so the SDK is fetched once: the first case alone, then the rest together.
  data="$(mktemp -d)"
  export ESPHOME_DATA_DIR="$data"
  check_case "${files[0]}" || rc=1
  [ "${#files[@]}" -eq 1 ] || printf '%s\0' "${files[@]:1}" | xargs -0 -r -P 4 -I{} bash -c 'check_case "$1"' _ {} || rc=1
  rm -rf "$data"
  return "$rc"
}

self_test() {
  local tmp rc=0
  tmp="$(mktemp -d)"
  mkdir -p "$tmp/tests/mandatory"
  printf '#!/usr/bin/env bash\ncat "$2"; exit "$(sed -n "s/^exit: //p" "$2")"\n' >"$tmp/esphome"
  chmod +x "$tmp/esphome"
  expect() {
    local wanted="$1" label="$2" got=pass
    printf '%b' "$3" >"$tmp/tests/mandatory/case.yaml"
    ESPHOME="$tmp/esphome" check_root "$tmp" >/dev/null 2>&1 || got=fail
    if [ "$got" = "$wanted" ]; then echo "self-test: PASS — $label"; else echo "self-test: FAILED — $label"; rc=1; fi
  }
  expect pass "a case refused with its text passes" "# expect: gone\n$HEADER\nexit: 2\n"
  expect fail "an accepted case is flagged" "# expect: gone\n$HEADER\nexit: 0\n"
  expect fail "a case that failed for another reason is flagged" "# expect: gone\nfetch failed\nexit: 2\n"
  expect fail "a case without its text is flagged" "$HEADER\nexit: 2\n"
  rm -f "$tmp/tests/mandatory/case.yaml"
  if ESPHOME="$tmp/esphome" check_root "$tmp" >/dev/null 2>&1; then
    echo "self-test: FAILED — no cases must be flagged"; rc=1
  else
    echo "self-test: PASS — no cases is flagged"
  fi
  rm -rf "$tmp"
  return "$rc"
}

case "${1:-}" in
  --self-test) self_test ;;
  *) check_root "${1:-$(dirname "$SCRIPT_DIR")}" ;;
esac
