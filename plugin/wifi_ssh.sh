#!/bin/ksh
# CarPlay Advanced Settings: SSH over the head unit's own Wi-Fi (the wireless-CarPlay access point), for the iPhone installer app.
#
# The stock SSH (inetd, port 22, the well-known root password) is reachable only over the ENET cable: the packet filter
# (/etc/pf.conf, block all) lets in on the Wi-Fi (uap0, 172.16.224.1) only the CarPlay ports 5000-7100 and 49512-65535. This
# starts a second sshd on 172.16.224.1 port 61022 (inside that range, so the stock filter is not changed) that takes KEY LOGIN
# ONLY: no password, the keys in $D/wifi_ssh/authorized_keys, which only `carplay-advanced.sh wifi-key` over the cable writes.
# OpenSSH 5.2 on the unit takes ssh-rsa keys (no ed25519, no ecdsa).
#
#   wifi_ssh.sh watch    every 15 s: start sshd once uap0 has 172.16.224.1 (the access point comes up late, or only with CarPlay),
#                        start it again if it ended. boot.sh runs this in the background when there are keys (also in safe mode:
#                        a way back in without the cable).
#   wifi_ssh.sh stop     the watcher and its sshd
#   wifi_ssh.sh status   one line
# No pipes (boot.sh's note: without the pipe manager a pipe stops a script at boot): command output goes through files, and the
# watcher waits a minute before anything else (CPA_WIFI_NOW=1: at once, for the installer).
D=${CPM_DIR:-/var/opt/hmi/data/rw/carplaymenu}
[ -d $D ] || D=/fs/sda1/opt/hmi/data/ID5/carplaymenu
W=$D/wifi_ssh
KEYS=$W/authorized_keys
CFG=$W/sshd_config
ADDR=${CPA_WIFI_ADDR:-172.16.224.1}
PORT=${CPA_WIFI_PORT:-61022}
IFACE=${CPA_WIFI_IF:-uap0}           # CPA_WIFI_ADDR, _PORT, _IF, _HOSTKEY, CPM_DIR, CPM_LOG: tests only
RUN=${CPA_WIFI_RUN:-/dev/shmem/cpa-wifi-ssh}
LOG=${CPM_LOG:-/dev/shmem/carplaymenu.log}
log() { echo "CarPlayMenu: wifi_ssh: $*" >> $LOG; }

first() { for f in "$@"; do [ -f "$f" ] && { echo "$f"; return 0; }; done; return 1; }
alive() { [ -n "$1" ] && kill -0 "$1" 2>/dev/null; }
pid_of() { p=; [ -f "$1" ] && read p < "$1"; echo "$p"; }

config() {
  SSHD=$(first /bin/sshd /usr/sbin/sshd /net/hu-jacinto/bin/sshd /net/hu-jacinto/usr/sbin/sshd) || { log "no sshd binary found"; return 1; }
  HK=$(first $CPA_WIFI_HOSTKEY /etc/ssh/ssh_host_rsa_key /net/hu-jacinto/etc/ssh/ssh_host_rsa_key) || { log "no RSA host key found"; return 1; }
  cat > $CFG.new <<EOF
# written by wifi_ssh.sh at every start: key login only, on the Wi-Fi address only
Port $PORT
ListenAddress $ADDR
Protocol 2
HostKey $HK
PermitRootLogin without-password
PasswordAuthentication no
ChallengeResponseAuthentication no
PermitEmptyPasswords no
PubkeyAuthentication yes
AuthorizedKeysFile $KEYS
StrictModes no
UsePrivilegeSeparation no
UseDNS no
LoginGraceTime 60
MaxAuthTries 3
X11Forwarding no
AllowTcpForwarding no
PidFile $RUN.sshd.pid
EOF
  mv -f $CFG.new $CFG
}

up() {  # does uap0 have the address?
  ifconfig $IFACE > $RUN.if 2>/dev/null || { rm -f $RUN.if; return 1; }
  grep -q "inet $ADDR " $RUN.if; r=$?; rm -f $RUN.if; return $r
}

start_sshd() {
  [ -s $KEYS ] || return 1
  config || return 1
  $SSHD -t -f $CFG > $RUN.t 2>&1 || { log "sshd -t refused the config: $(cat $RUN.t)"; rm -f $RUN.t; return 1; }
  rm -f $RUN.t
  $SSHD -D -f $CFG < /dev/null > /dev/null 2>> $RUN.err &
  echo $! > $RUN.sshd
  log "sshd started on $ADDR:$PORT (key login only, $SSHD, pid $!)"
}

case "$1" in
watch)
  [ -n "$CPA_WIFI_NOW" ] || sleep 60  # at boot: the pipe manager and the network first ($(...) below needs them)
  w=$(pid_of $RUN.watch); if alive "$w" && [ "$w" != $$ ]; then exit 0; fi
  echo $$ > $RUN.watch
  [ -s $KEYS ] || { log "no keys in $KEYS: not started"; rm -f $RUN.watch; exit 0; }
  log "watching for $ADDR on $IFACE"
  while [ -s $KEYS ]; do
    s=$(pid_of $RUN.sshd)
    if ! alive "$s" && up; then start_sshd; fi
    sleep 15
  done
  log "keys removed: watcher ends"
  s=$(pid_of $RUN.sshd); alive "$s" && kill "$s"
  rm -f $RUN.watch $RUN.sshd ;;
stop)
  w=$(pid_of $RUN.watch); alive "$w" && kill "$w"
  s=$(pid_of $RUN.sshd); alive "$s" && kill "$s"
  rm -f $RUN.watch $RUN.sshd
  log "stopped" ;;
status)
  n=0; [ -f $KEYS ] && while read l; do case "$l" in ssh-rsa\ *) n=$((n + 1)) ;; esac; done < $KEYS
  w=$(pid_of $RUN.watch); s=$(pid_of $RUN.sshd)
  st="keys $n"; alive "$w" && st="$st, watcher $w" || st="$st, no watcher"
  alive "$s" && st="$st, sshd $s on $ADDR:$PORT" || st="$st, sshd not running"
  up && st="$st, $IFACE up" || st="$st, $IFACE down"
  echo "Wi-Fi SSH: $st" ;;
*)
  echo "usage: wifi_ssh.sh watch|stop|status" >&2; exit 2 ;;
esac
exit 0
