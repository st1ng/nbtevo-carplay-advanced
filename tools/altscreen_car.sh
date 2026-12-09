#!/bin/sh
# altscreen_car.sh: the CarPlay alternate-screen (cluster) probe in the car, from the computer, in three steps.
#
#   sh tools/altscreen_car.sh try "640 480 2 1 2"   write the switch alt_screen, install this checkout's plugin/ and reboot
#                                                   (one reboot); then connect the iPhone and start an Apple Maps route
#   sh tools/altscreen_car.sh fetch                  copy the probe log and, if the stream was taken, altscreen.raw / .key into
#                                                   BACKUP/altscreen-<time>/ (car data, gitignored) and decode them
#   sh tools/altscreen_car.sh restore                remove the switch and reboot: plain CarPlay again
#   sh tools/altscreen_car.sh log                    the probe's lines so far, summarised (no copy)
#   sh tools/altscreen_car.sh live [options]         the cluster map on the F54 HUD as C05 pictures (tools/altscreen_live.py;
#                                                   "CarPlay directions in HUD" on; Ctrl-C to stop)
#   sh tools/altscreen_car.sh survey                 read-only: what the unit offers for decoding the stream there
#
# The switch: "<width> <height> <description 0|1|2> <main type 0|1> <stream 111: 0 stock, 1 refused, 2 taken> [MB kept, 1..32]
# [show 0|1|2] [dpi, default 200]" (src/altscreen.h), e.g. "640 480 2 1 2 16 1" or "248 116 2 1 2 16 1 100". dpi: the cluster
# display's dots an inch the iPhone is told (widthPhysical / heightPhysical); it sizes labels and lines by it.
# Description 2 is the one the iPhone accepted (2026-11-30: it then asked for stream 111). Show (default 1 with stream 111 taken):
# once 111 and the main screen 110 are set up, ask the iPhone for its cluster map there (showUI with the URL, then forceKeyFrame,
# for our alternate display's uuid; log lines "showUI ..." / "forceKeyFrame ..."); 2 also puts initialURL in the display entry;
# 0 asks nothing. The URL: maps:/car/instrumentcluster/map, or CPA_ALT_URL=<url> on try (written to the switch file
# alt_screen_url; try without it and restore remove that file). CPA_ALT_LIVE=1 on try also writes alt_screen_url_live: the probe
# then reads alt_screen_url every second while the session runs and sends showUI again on a change (tools/car_session.py url).
# The install keeps the sender the installer chooses (clusterhud, "chs", by default); CPA_CLUSTER=most|kombi|both picks another.
# Needs the head unit on ENET.
set -e
HOST=${CPA_HOST:-root@169.254.199.99}
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SW=/var/opt/hmi/data/rw/carplaymenu/alt_screen
SWURL=/var/opt/hmi/data/rw/carplaymenu/alt_screen_url
SWLIVE=/var/opt/hmi/data/rw/carplaymenu/alt_screen_url_live
PW=$(sed -n "s/^SSH_PASSWORD='\(.*\)'.*/\1/p" "$ROOT/carplay-advanced.sh" | head -n 1)
TMP=$(mktemp -d /tmp/cpa-alt.XXXXXX)
SOCK=$TMP/s
cleanup() { ssh -o ControlPath="$SOCK" -O exit "$HOST" >/dev/null 2>&1 || true; rm -rf "$TMP"; }
trap cleanup EXIT

connect() {
  printf '#!/bin/sh\necho "$CPA_ALT_PW"\n' >"$TMP/ap"
  chmod 700 "$TMP/ap"
  CPA_ALT_PW=$PW SSH_ASKPASS=$TMP/ap SSH_ASKPASS_REQUIRE=force DISPLAY=none \
    ssh -o LogLevel=ERROR -o HostKeyAlgorithms=+ssh-rsa -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null \
    -o ConnectTimeout=10 -o ServerAliveInterval=10 -o ControlMaster=yes -o ControlPath="$SOCK" -fN "$HOST" ||
    { echo "cannot reach $HOST (ignition on, ENET cable, a 169.254.x.x address on this computer?)"; exit 1; }
}
omap() { ssh -o ControlPath="$SOCK" "$HOST" "on -f hu-omap $1"; }

case "$1" in
try)
  [ -n "$2" ] || { echo 'usage: altscreen_car.sh try "<w> <h> <desc> <main type> <111 mode> [MB] [show]"'; exit 1; }
  connect
  omap "ksh -c 'echo \"$2\" > $SW; cat $SW'"
  if [ -n "$CPA_ALT_LIVE" ]; then
    omap "ksh -c ': > $SWLIVE'"   # hu-omap has no touch
  else
    omap "rm -f $SWLIVE"
  fi
  if [ -n "$CPA_ALT_URL" ]; then
    omap "ksh -c 'echo \"$CPA_ALT_URL\" > $SWURL; cat $SWURL'"
  else
    omap "rm -f $SWURL"
  fi
  ssh -o ControlPath="$SOCK" -O exit "$HOST" >/dev/null 2>&1 || true
  (cd "$ROOT" && ./carplay-advanced.sh install --yes --restart-hmi ${CPA_CLUSTER:+--cluster "$CPA_CLUSTER"})
  echo
  echo "alt_screen \"$2\" is set; the head unit reboots. Connect the iPhone, start an Apple Maps route, then: $0 fetch"
  ;;
fetch)
  connect
  D=$ROOT/BACKUP/altscreen-$(date +%Y%m%d-%H%M%S)
  mkdir -p "$D"
  omap 'cat /dev/shmem/cppinch.log' >"$D/cppinch.log" || true
  omap 'cat /var/opt/hmi/data/rw/carplaymenu/alt_screen' >"$D/alt_screen" 2>/dev/null || true
  for f in altscreen.raw altscreen.key cluster.h264; do
    omap "cat /dev/shmem/$f" >"$D/$f" 2>/dev/null || rm -f "$D/$f"
    [ -s "$D/$f" ] || rm -f "$D/$f"
  done
  echo "copied to $D:"
  ls -l "$D"
  echo
  grep altscreen "$D/cppinch.log" | grep -v '^altscreen: +[0-9]*   ' | grep -E 'probe|SETUP (session|streams)|stream 111|derive|TEARDOWN|CONTROL [a-zA-Z]* ->|showUI|forceKeyFrame' |
    cut -c1-180 | head -60
  if [ -s "$D/cluster.h264" ]; then
    echo
    ffmpeg -v error -y -f h264 -i "$D/cluster.h264" -update 1 "$D/cluster-newest.png" && echo "newest picture: $D/cluster-newest.png"
  fi
  if [ -s "$D/altscreen.raw" ] && [ -s "$D/altscreen.key" ]; then
    echo
    python3 "$ROOT/tools/altscreen_decode.py" "$D/altscreen.raw" "$D/altscreen.key" -o "$D/cluster-from-raw.h264" --png
  fi
  ;;
restore)
  connect
  omap "rm -f $SW $SWURL $SWLIVE"
  ssh -o ControlPath="$SOCK" -O exit "$HOST" >/dev/null 2>&1 || true
  (cd "$ROOT" && ./carplay-advanced.sh restart --yes)
  echo "alt_screen removed; the head unit reboots to plain CarPlay"
  ;;
log)
  connect
  omap 'cat /dev/shmem/cppinch.log' | grep altscreen | grep -v '^altscreen: +[0-9]*   ' | cut -c1-180 | tail -60
  ;;
survey)
  exec python3 "$ROOT/tools/altscreen_unit_survey.py" --host "$HOST"
  ;;
live)
  shift
  exec python3 "$ROOT/tools/altscreen_live.py" --host "$HOST" "$@"
  ;;
*)
  sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
  exit 1
  ;;
esac
