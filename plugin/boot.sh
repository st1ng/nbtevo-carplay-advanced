#!/bin/ksh
# CarPlay Advanced Settings (plugin CarPlayMenu): the links its switches need, made before the HMI starts.
#
# The switches are files in $D (the plugin writes them; this script only reads them). Two of them work through path-manager links
# (ln -sP), which the system forgets at every reboot, so this runs at every boot, before the HMI and before the CarPlay drivers:
#   one line at the top of /bin/start_screen.sh (carplay-advanced.sh install); the HMI process needs /dev/screen, which that script
#   creates, so the line always runs first
# It is also run by restart.sh ("Restart to apply"). Running it twice is harmless: a link is replaced, never a real file.
# In the car /var (-> /fs/sda1), /opt/hmi/data and the HMI's rw (-> ID5) are path-manager links the launcher makes AFTER
# /bin/start_screen.sh runs (seen on HMI ID5_1703-490), so at boot the switches are read from the disk itself; the links made here
# point there too. The disk is mounted long before (devb-sdmmc, fs-qnx6 /fs/sda1).
D=${CPM_DIR:-/var/opt/hmi/data/rw/carplaymenu}          # CPM_DIR, CPM_PLUGIN_DIR, CPM_LOG: tests only
[ -d $D ] || D=/fs/sda1/opt/hmi/data/ID5/carplaymenu
PL=${CPM_PLUGIN_DIR:-${D%/carplaymenu}/Plugins/CarPlayMenu}
LOG=${CPM_LOG:-/dev/shmem/carplaymenu.log}
log() { echo "CarPlayMenu: boot.sh: $*" >> $LOG; }
on=; for f in fullscreen remap_knob remap_touchpad two_finger media_gestures hud_guidance; do [ -f $D/$f ] && on="$on $f"; done
log "start, switches in $D:${on:- none}"

# Older versions kept the route on disk. At boot, before either reader or writer starts, retire that legacy file too.
# Early QNX startup can precede the pipe manager. Even command substitution can stop ksh here.
route_idle() {
  pidin -p "$1" > "$route_check" 2>/dev/null || return 1
  grep -q "$1" "$route_check"
  [ "$?" -eq 1 ]  # only a confirmed absence, never a failed lookup
}
route_check=${LOG%/*}/carplaymenu-route-$$
if route_idle HmiMain3D && route_idle mm-ipod; then
  cpa_route="${CPM_ROUTE_PPS:-/fs/sda1/iap/pps/routeguidance}"
  rm -f "$cpa_route" "$cpa_route.tmp" "$cpa_route".carplaymenu.*
fi
rm -f "$route_check"

# Bootloop guard. This script writes $D/boot_pending at every boot; the plugin deletes it once the HMI has run with it for a minute
# (kStableS in cpm.cpp). Still there at the next boot = that boot failed (an HMI crash and watchdog reset, or a power cut within the
# first minute). The turn-by-turn install (hud_only) is guarded too: there the HMI may never start the menu (a car not coded for
# apps), so this script's own watcher deletes boot_pending once the HMI has run $HSTABLE s with the same process id (the EvoKit
# daemon's rule); longer than the plugin's minute, so that the first CarPlay connection after a start (Connectivity with the HUD
# picture's wrapper, mm-ipod with librghook) falls inside it. $D/boot_strikes counts failed boots in a row:
#   * 3 in a row: SAFE MODE ($D/safe_mode): no links from here (no mm-ipod or Connectivity wrapper, no carplay.ini copy), and the
#     plugin applies none of its switches (no code patches, no hooks); the menu still works. It stays until "Restart to apply" (the plugin deletes safe_mode) or `rm $D/safe_mode`.
#   * more failed boots in safe mode only go to the log: the plugin is never disabled (before 2.0.0-beta.4 3 more renamed its
#     manifest, which a tester's ID6 reached after several "Restart to apply" in a row, cause unknown).
# A restart asked for is never a failed boot: "Restart to apply" and the installer's restart write $D/restart_asked (and delete
# boot_pending) before the reboot; seen here, the count goes back to 0. Leaving safe mode without the menu: the installer's safe-off, or an
# install over it (it makes the settings folder again).
# Every decision also goes to $D/boot_guard.log on the disk (80 lines, then the older ones in boot_guard.log.old): /dev/shmem is gone
# after the reboot.
# One failed boot alone changes nothing. Only at boot: run while HmiMain3D is up (the installer's relink) it leaves everything alone.
glog() {
  log "$*"
  print -n -- "$* @ " >> $D/boot_guard.log           # the date after it, from date itself: $(...) needs a pipe, not there at boot
  date >> $D/boot_guard.log 2>/dev/null || echo >> $D/boot_guard.log
  if [ -f $D/boot_guard.log ]; then
    k=0; while read -r l; do k=$((k + 1)); done < $D/boot_guard.log
    [ $k -ge 80 ] && mv -f $D/boot_guard.log $D/boot_guard.log.old   # no tail at boot: the older lines go to .old
  fi
}
guard() {
  n=0; [ -f $D/boot_strikes ] && read n < $D/boot_strikes
  case "$n" in [0-9]|[0-9][0-9]) ;; *) n=0 ;; esac
  if [ -f $D/restart_asked ]; then
    n=0; glog "boot after a restart asked for (Restart to apply or the installer): not a failed boot"
  elif [ -f $D/boot_pending ]; then
    n=$((n + 1)); glog "the last boot was not counted as good: the HMI did not run its time (failed boots in a row: $n)"
  else
    [ "$n" != 0 ] && glog "the last boot was good: count back to 0"
    n=0
  fi
  rm -f $D/restart_asked
  if [ $n -ge 3 ]; then
    if [ ! -f $D/safe_mode ]; then
      echo 1 > $D/safe_mode && glog "SAFE MODE: $n failed boots in a row; the switches are not applied until Restart to apply or the installer's safe-off"
    else
      glog "still failing in safe mode ($n boots in a row); the plugin stays enabled"
    fi
    n=0
  fi
  echo $n > $D/boot_strikes
  rm -f $D/boot_pending
  [ -f $PL/CarPlayMenu.manifest ] && echo 1 > $D/boot_pending
}
# hmi_pid: HmiMain3D's process id in $P, empty when it does not run (pidin's lines "<pid> <tid> <name> ..."; a file, not a pipe)
hmi_pid() {
  P=; pidin -p HmiMain3D > ${LOG%/*}/carplaymenu-guard 2>/dev/null || return 0
  while read -r a b c; do case "$c" in *HmiMain3D*) P=$a; break ;; esac; done < ${LOG%/*}/carplaymenu-guard
}
HSTABLE=${CPM_HUD_STABLE_S:-120}; HSTEP=${CPM_HUD_STEP_S:-10}; HGIVEUP=${CPM_HUD_GIVEUP_S:-900}   # CPM_HUD_*: tests only
# watch (turn-by-turn install): boot_pending goes once the HMI has run $HSTABLE s with one process id; a new id starts the count
# again. Not within $HGIVEUP s: the boot stays marked (an HMI that keeps crashing counts as a failed boot too).
watch() {
  last=; t=0; s=0
  while [ -f $D/boot_pending ]; do
    hmi_pid
    if [ -n "$P" ] && [ "$P" = "$last" ]; then t=$((t + HSTEP)); else t=0; last=$P; fi
    if [ -n "$P" ] && [ $t -ge $HSTABLE ]; then
      rm -f $D/boot_pending
      log "boot guard: the HMI ran $HSTABLE s, this boot counts as good"
      break
    fi
    s=$((s + HSTEP))
    if [ $s -ge $HGIVEUP ]; then log "boot guard: the HMI did not run $HSTABLE s in $HGIVEUP s: this boot stays marked"; break; fi
    sleep $HSTEP
  done
  rm -f ${LOG%/*}/carplaymenu-guard
}
if pidin -p HmiMain3D > ${LOG%/*}/carplaymenu-pidin 2>/dev/null; grep -q HmiMain3D ${LOG%/*}/carplaymenu-pidin 2>/dev/null; then
  # (a file, not $(... | grep): without the pipe manager a pipe stops this script before any link; IDEmu's boot ran it before `pipe`)
  log "HMI running: not a boot, bootloop guard left as it is"
else
  guard
  # the turn-by-turn install: this script decides when the boot was good (the menu may never start); in the background, so the
  # HMI's start is not held up
  if [ -f $PL/hud_only ] && [ -f $D/boot_pending ]; then
    log "boot guard (turn-by-turn install): a good boot once the HMI runs $HSTABLE s"
    watch < /dev/null > /dev/null 2>&1 &
  fi
fi
rm -f ${LOG%/*}/carplaymenu-pidin
if [ -f $D/safe_mode ]; then log "safe mode: no links"; exit 0; fi

# The cluster's picture-in-picture on an Ethernet cluster (the installer's choice kombi or both, G-series): the clusterhud service talks
# to the cluster from an address of its own next to the unit's 160.48.199.119, which BMW's navigation holds (clusterhud 0.5.20,
# docs/PIP_MODELS.md section 5): 160.48.199.120, NBT-AAD's producer address, as Klepic95's G-series build keeps it. With NBT-AAD
# installed 160.48.199.121 instead: NBT-AAD adds .120 while it plays and refuses to start when .120 is already there. The choice goes
# to clusterhud's pref source_addr (read when the service starts; a value of someone else's is left alone), the alias onto vlan73
# once vlan73 has the unit's own address (it may come up after this script, and /opt, /var with it), in the background, so nothing
# here waits; not when another station answers ARP for it. Without it clusterhud keeps the unit's own address and says so in its log.
# No pipes (see above): the tools' answers go through a file.
CL=; [ -f $D/cluster ] && read CL < $D/cluster
case "$CL" in
  kombi*|both*)
    CHSP=${CPM_CHS_PREFS:-${D%/carplaymenu}/clusterhud/prefs}
    AADS=${CPM_NBTAAD:-"/opt/aa/nbt-aad /opt/aa/kombi-player /opt/hmi/ID5/data/ro/Plugins/NbtAad /var/opt/nbtapp/apps/com.github.sq00ky.android-auto"}
    ( F=${LOG%/*}/carplaymenu-vlan73; A=160.48.199.120; W=; i=0
      while [ $i -lt 120 ]; do
        ifconfig vlan73 > $F 2>/dev/null
        grep -q '160.48.199.119 ' $F && break
        sleep 1; i=$((i+1))
      done
      for X in $AADS; do
        V=${X#/var}
        if [ -e $X ] || [ -e /fs/sda0$X ] || { [ "$V" != "$X" ] && [ -e /fs/sda1$V ]; }; then W=$X; A=160.48.199.121; break; fi
      done
      [ -n "$W" ] && log "NBT-AAD installed ($W): clusterhud talks from $A, NBT-AAD keeps 160.48.199.120"
      P=; [ -f $CHSP/source_addr ] && read P < $CHSP/source_addr
      case "$P" in
        ''|160.48.199.120|160.48.199.121) [ "$P" = $A ] || { mkdir -p $CHSP 2>/dev/null; echo $A > $CHSP/source_addr; } ;;
        *) A=$P; log "clusterhud's address $A (its pref source_addr, not ours)" ;;
      esac
      if [ "${A%.*.*.*}" = "$A" ]; then :
      elif grep -q "$A " $F; then log "$A already on vlan73"
      elif arp -n $A > $F 2>&1; grep -q ':..:..:' $F; then log "$A not added: another station answers for it"
      elif ifconfig vlan73 inet $A netmask 255.255.255.255 alias > $F 2>&1; then log "$A added to vlan73 (clusterhud's address)"
      else E=; read E < $F; log "could not add $A to vlan73: $E"; fi
      rm -f $F ) &
    ;;
esac

# relink <file in $D> <system path> <switch>: the system path resolves to our file while the switch is on, to the original otherwise
relink() {
  [ -L "$2" ] && rm -f "$2"          # only an earlier path-manager link, never the real file
  [ -f "$D/$3" ] && [ -f "$D/$1" ] && ln -sP "$D/$1" "$2" && log "linked $2 -> $D/$1"
}

# Enable fullscreen: the MINI iDrive 5 layout with the wide CarPlay slot (written by the plugin, src/pbwpatch.h)
# The HMI reads it as /opt/hmi/data/ro/... (-ro=, starter.cfg); /opt/hmi/data may not exist yet at boot, so both spellings are linked
# (ln -sP does not need the path to exist; the longer registered path wins)
relink Spec_State_Merged.pbw /opt/hmi/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw fullscreen
relink Spec_State_Merged.pbw /opt/hmi/ID5/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw fullscreen
# ... on a BMW the HMI's common layout instead (the plugin writes one of the two files, by the car's brand)
relink Spec_State_Merged-common.pbw /opt/hmi/data/ro/common/widget/generated/Spec_State_Merged.pbw fullscreen
relink Spec_State_Merged-common.pbw /opt/hmi/ID5/data/ro/common/widget/generated/Spec_State_Merged.pbw fullscreen
# carplay.ini as the plugin wrote it for what is on (1180 wide for fullscreen, NudgeSupport for the knob directions; Connectivity reads
# it when it starts). The plugin deletes its copy when nothing needs it, so the file itself is the switch.
relink carplay.ini /opt/conn/data/carplay/carplay.ini carplay.ini
# ... and Connectivity's working copy, which is what CarPlay reads (once, when Connectivity starts): NudgeSupport, the touchpad. Connectivity
# writes it from the template only when coded values change, so the template above alone never reached CarPlay in the car (2026-11-12).
# /var is not there yet at boot: the link is registered anyway, and the longer path wins once the launcher links /var.
relink carplay-conn.ini /var/opt/conn/carplay/carplay.ini carplay-conn.ini

# Add route guidance to HUD: mm-ipod with librghook.so, so the iPhone sends route guidance (script and binary copy by the plugin)
[ -f $D/bin/mm-ipod ] && relink mm-ipod /opt/conn/bin/carplay/mm-ipod hud_guidance

# Knob directions and two-finger touchpad: Connectivity with libcppinch.so (the plugin writes the wrapper $D/Connectivity while a
# controller or touchpad option is on, and deletes it otherwise). Whether Connectivity was already running is logged: then it only gets
# the library from the next boot.
if [ -f $D/Connectivity ] && [ -f $D/bin/Connectivity ]; then
  pidin -p Connectivity > ${LOG%/*}/carplaymenu-pidin 2>/dev/null; grep -q Connectivity ${LOG%/*}/carplaymenu-pidin 2>/dev/null &&
    log "Connectivity was already running"
  relink Connectivity /opt/conn/bin/Connectivity Connectivity
fi
exit 0
