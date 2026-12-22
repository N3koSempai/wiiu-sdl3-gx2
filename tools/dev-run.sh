#!/usr/bin/env bash
# Remote development loop: sends an app to the console with wiiload and shows what it logs over UDP (wut's WHBLogUdp, port 4405).
#   tools/dev-run.sh <console-ip> <app.rpx> [seconds_to_listen]      (default 30)
# The console must be on the same network and at the Aroma menu that accepts wiiload. The app must call WHBLogUdpInit()
# (see examples/net_probe). The UDP log is saved in workspace/dev/udp-<time>.log. If nothing arrives, check that the PC firewall
# lets UDP 4405 in. Per-application firewalls (e.g. Portmaster) can also drop it even when tcpdump sees the packets: allow incoming LAN
# traffic for udplogserver, or pause them while testing. Needs devkitPro's wiiload and udplogserver (tools/bin). Send an .rpx: it is what wiiload has always carried.
set -euo pipefail
cd "$(dirname "$0")/.."
. tools/wiiu-env.sh
IP="${1:?usage: tools/dev-run.sh <console-ip> <app.rpx> [seconds]}"; APP="${2:?missing app.rpx}"; SECS="${3:-30}"
[ -f "$APP" ] || { echo "no such file: $APP" >&2; exit 1; }
WIILOAD_BIN="$DEVKITPRO/tools/bin/wiiload"; SRV_BIN="$DEVKITPRO/tools/bin/udplogserver"
mkdir -p workspace/dev; LOG="workspace/dev/udp-$(date +%H%M%S).log"
"$SRV_BIN" > "$LOG" 2>&1 &
SRV=$!
trap 'kill $SRV 2>/dev/null || true; wait $SRV 2>/dev/null || true' EXIT
sleep 1
echo "sending $APP to $IP ..."
WIILOAD="tcp:$IP" "$WIILOAD_BIN" "$APP"
echo "listening on UDP 4405 for ${SECS}s (log: $LOG)"
sleep "$SECS"
echo "---- received ----"; cat "$LOG"
