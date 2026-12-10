#!/usr/bin/env python3
"""entryevo_phone.py: an emulated iPhone for librghook-entry.so (src/rgentry.c) in an emulated Entry Evo.

Listens on TCP (default 127.0.0.1:5299; the guest reaches it as 10.0.2.2:5299 through QEMU's user network). The head-unit side sends
StartRouteGuidanceUpdates (0x5200); this script answers with a route as an iPhone does on NBT Evo: every maneuver (0x5202) and lane set
(0x5204) once, then a RouteGuidanceUpdate (0x5201) every second, the distance counting down, Arrived and NoRouteSet at the end. The
messages are bare iAP2 control messages (no link packets around them). The route and the message layout are IDEmu's
tools/iap2/fakephone.py (Phone.rg_start / rg_tick), imported from --fakephone (default ~/Work/MINIHU/tools/iap2).

Usage: entryevo_phone.py [--port 5299] [--speed 50] [--seconds 240] [--fakephone DIR]"""
import argparse
import os
import socket
import struct
import sys
import time


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--port', type=int, default=5299)
    ap.add_argument('--speed', type=int, default=50, help='metres per update (one a second)')
    ap.add_argument('--seconds', type=float, default=240)
    ap.add_argument('--fakephone', default=os.path.expanduser('~/Work/MINIHU/tools/iap2'))
    a = ap.parse_args()
    sys.path.insert(0, a.fakephone)
    import fakephone as fp

    def log(t):
        print('%.1f %s' % (time.time() - t0, t), flush=True)

    class Phone(fp.Phone):
        def send_msg(self, mid, params=()):              # bare messages: the link packet is the transport's business
            self.s.sendall(fp.message(mid, params))
            if mid != 0x5201:
                log('-> %s %s' % (fp.mname(mid), ' '.join('%d:%s' % (p, v.hex()[:40]) for p, v in params)))

    t0 = time.time()
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((a.host, a.port)); srv.listen(1); srv.settimeout(1.0)
    log('listening on %s:%d' % (a.host, a.port))
    end = t0 + a.seconds
    while time.time() < end:
        try:
            c, peer = srv.accept()
        except socket.timeout:
            continue
        log('head unit connected from %s:%d' % peer)
        c.settimeout(0.2)
        ph = Phone(c, log, rg_speed=a.speed)
        buf = b''
        try:
            while time.time() < end:
                try:
                    d = c.recv(65536)
                    if not d:
                        break
                    buf += d
                except socket.timeout:
                    pass
                while len(buf) >= 6 and buf[:2] == b'\x40\x40':
                    n, mid = struct.unpack_from('>HH', buf, 2)
                    if len(buf) < n:
                        break
                    params = fp.parse_params(buf[6:n]); buf = buf[n:]
                    ph.on_message(mid, params)
                ph.rg_tick()
                if ph.rg and ph.rg.get('end', 0) >= 2:
                    log('route done (%d updates)' % ph.rg_updates)
                    ph.rg = None
        except OSError as e:
            log('link: %s' % e)
        c.close()
        log('head unit gone')
    srv.close()


if __name__ == '__main__':
    main()
