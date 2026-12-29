#!/usr/bin/env bash
# linghud 协议冒烟测试（dry-run，不碰硬件）。用法: tests/test.sh [build-dir]
set -euo pipefail
BIN_DIR="${1:-./build}"
SOCK="$(mktemp -u /tmp/linghud-test.XXXXXX.sock)"
STATE="$(mktemp /tmp/linghud-state.XXXXXX)"
fail() { echo "FAIL: $*"; exit 1; }
trap 'rm -f "$SOCK" "$STATE"' EXIT

LINGHUD_SOCKET="$SOCK" LINGHUD_STATE="$STATE" LINGHUD_DRYRUN=1 \
  "$BIN_DIR/linghud" >/dev/null 2>&1 &
DAEMON_PID=$!
for _ in $(seq 1 50); do [ -S "$SOCK" ] && break; sleep 0.1; done
[ -S "$SOCK" ] || fail "socket not created"

c() { LINGHUD_SOCKET="$SOCK" "$BIN_DIR/llctl" "$@"; }

c deps.get | grep -q '"deps"' && c deps.get | grep -q 'libc.so.6' || fail deps.get
c state.get | grep -q '"sensors"' || fail state.get
c mode.set '{"mode":"smart"}' | grep -q '"ok":true' || fail mode.set
c style.set '{"style":"quiet"}' | grep -q '"ok":true' || fail style.set
c mode.get | grep -q '"mode":"smart"' || fail mode.get
c mode.get | grep -q '"style":"quiet"' || fail style.get
c profiles.get | grep -q '"perf"' || fail profiles.get
c hotspot.get | grep -q '"active"' || fail hotspot.get
c vdisplay.get | grep -q '"active"' || fail vdisplay.get
c profile.set '{"which":"battery","stapm_mw":11000}' | grep -q '"ok":true' || fail profile.set
c profiles.get | grep -q '11000' || fail profile.set-effect
c policy.apply | grep -q '"ok":true' || fail policy.apply
c calibrate.start '{"step_ms":200,"steps":"10000,15000"}' | grep -q '"started":true' || fail calibrate.start
sleep 0.8
c calibrate.status | grep -q '"running":false' || fail calibrate.finish
c calibrate.start '{"step_ms":200,"steps":"10000,15000"}' >/dev/null
c calibrate.cancel | grep -q '"ok":true' || fail calibrate.cancel
c mode.set '{"mode":"bogus"}' | grep -q '"ok":false' || fail mode.invalid
c shutdwn | grep -q '"ok":false' || fail unknown.method
c shutdown | grep -q '"ok":true' || fail shutdown
wait "$DAEMON_PID" 2>/dev/null || true
echo "PROTOCOL: OK"
