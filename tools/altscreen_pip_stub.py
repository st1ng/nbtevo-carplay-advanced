#!/usr/bin/env python3
"""altscreen_pip_stub.py: play CarPlay's cluster screen (stream 111, as tools/altscreen_decode.py writes it) into HMIEmu's emulated
G30 "IC High" picture-in-picture input, without LIVI and without a phone. Runs on the computer, next to a running HMIEmu family.

HMIEmu's `bridge livi <family> --video-source aa-cluster` is a head unit for the cluster's PiP input: it opens the guidance session, does the
display-sink hand-over (service B009), and sends the picture that a video tap gives it. Its two inputs come from LIVI. This tool stands in for both:

  - LIVI's core socket (unix, 4-byte little-endian length + JSON; HMIEmu's hmiemu/ports/livi_core.py): a welcome whose state has an active
    navigation (a fixed right turn, so that the cluster reaches the guiding step that switches its video input on) and no telemetry;
  - LIVI's video tap (127.0.0.1, default 47980; record = u32 LE length of the rest | u8 channel | u64 LE time in ns | H.264 Annex B, channel 19 =
    the cluster screen): a clip played in a loop, one picture per --fps. A client that connects late first gets the last parameter sets and
    the pictures since the last key frame.

  python3 tools/altscreen_pip_stub.py BACKUP/.../cluster.h264            # the decoded capture from the car
  python3 tools/altscreen_pip_stub.py --test-card                        # no capture: a 640 x 480 test card made with ffmpeg
  python3 -m hmiemu bridge livi g30-high --socket /tmp/pipstub/core.sock --ignition --guidance --video-source aa-cluster --aa-tap 47980
  (the cluster asks for the picture only some minutes after the run's start; the bridge waits and repeats)

The clip must be H.264 in Annex B form (what altscreen_decode.py writes for an H.264 session; an H.265 capture is not played).
Nothing here touches the car or the unit. Standard library only; --test-card needs ffmpeg.
"""
import argparse
import json
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

CLUSTER_CHANNEL = 19
PROTOCOL = 11
GOP_LIMIT = 8 << 20
NAV = dict(active=True, roadName='Sample street', afterRoadName='Sample street', maneuverType=7, turnAngle=90,
           maneuverDistanceText='300 m', maneuverText='Turn right', etaText='12:00')


def split_nals(data):
    """[(type, bytes of the NAL unit without its start code)] of an Annex B stream"""
    out = []; i = data.find(b'\x00\x00\x01')
    while i >= 0:
        j = data.find(b'\x00\x00\x01', i + 3); end = len(data) if j < 0 else j
        nal = data[i + 3:end]
        if j >= 0: nal = nal.rstrip(b'\x00')                    # the zero of a four-byte start code belongs to the next unit
        if nal: out.append((nal[0] & 31, nal))
        i = j
    return out


def pictures(data):
    """[(is_key, Annex B bytes of one picture with the parameter sets in front of it)]: a picture starts at each slice whose first_mb_in_slice
    is 0 (the first bit of the slice data after the NAL header is 1: ue(0)); parameter sets, SEI and delimiters join the next picture"""
    out = []; cur = []; has_slice = False
    for t, n in split_nals(data):
        if t in (1, 5) and len(n) > 1 and n[1] & 0x80 and has_slice:
            out.append(cur); cur = []; has_slice = False
        cur.append((t, n))
        if t in (1, 5): has_slice = True
    if cur and has_slice: out.append(cur)
    return [(any(t == 5 for t, _ in p), b''.join(b'\x00\x00\x00\x01' + n for _, n in p)) for p in out]


def record(ch, ts_ns, payload):
    return struct.pack('<IBQ', 9 + len(payload), ch, ts_ns) + payload


class Tap(threading.Thread):
    """The video tap: listens, and plays the pictures in a loop to every client"""

    def __init__(self, port, pics, fps, host='127.0.0.1'):
        super().__init__(daemon=True)
        self.pics = pics; self.dt = 1.0 / fps; self.clients = []; self.lock = threading.Lock(); self.stop = False
        self.config = None; self.gop = []; self.gop_bytes = 0; self.sent = 0; self.joined = 0
        self.srv = socket.socket(); self.srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); self.srv.bind((host, port)); self.srv.listen(4)
        self.port = self.srv.getsockname()[1]

    def accepting(self):
        while not self.stop:
            try: c, _ = self.srv.accept()
            except OSError: return
            c.settimeout(0.5)
            with self.lock:
                try:
                    for r in ([self.config] if self.config else []) + self.gop: c.sendall(r)
                except OSError: c.close(); continue
                self.clients.append(c); self.joined += 1

    @staticmethod
    def nal_types(annex_b): return [n[0] & 31 for _, n in split_nals(annex_b)]

    def note(self, rec, annex_b):
        t = self.nal_types(annex_b)
        if 7 in t or 8 in t:
            sps_pps = b''.join(b'\x00\x00\x00\x01' + n for ty, n in split_nals(annex_b) if ty in (7, 8))
            self.config = record(CLUSTER_CHANNEL, 0, sps_pps)
        if 5 in t: self.gop = []; self.gop_bytes = 0
        if self.gop or 5 in t:
            self.gop.append(rec); self.gop_bytes += len(rec)
            if self.gop_bytes > GOP_LIMIT: self.gop = []; self.gop_bytes = 0

    def run(self):
        threading.Thread(target=self.accepting, daemon=True).start()
        t0 = time.monotonic(); n = 0
        while not self.stop:
            for _, pic in self.pics:
                if self.stop: return
                rec = record(CLUSTER_CHANNEL, int((time.monotonic() - t0) * 1e9), pic)
                with self.lock:
                    self.note(rec, pic)
                    for c in list(self.clients):
                        try: c.sendall(rec)
                        except OSError: c.close(); self.clients.remove(c)
                    self.sent += 1
                n += 1; time.sleep(max(0.0, t0 + n * self.dt - time.monotonic()))

    def close(self):
        self.stop = True; self.srv.close()
        for c in self.clients: c.close()


def encode_msg(msg):
    b = json.dumps(msg, separators=(',', ':')).encode(); return struct.pack('<I', len(b)) + b


class Core(threading.Thread):
    """LIVI's core socket: answers each hello with a welcome with an active navigation; takes and drops the actions"""

    def __init__(self, path):
        super().__init__(daemon=True)
        os.makedirs(os.path.dirname(path) or '.', exist_ok=True)
        if os.path.exists(path): os.unlink(path)
        self.path = path; self.srv = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM); self.srv.bind(path); self.srv.listen(4)
        self.hellos = []; self.actions = []; self.stop = False

    def run(self):
        while not self.stop:
            try: c, _ = self.srv.accept()
            except OSError: return
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        buf = b''; welcomed = False
        try:
            while not self.stop:
                d = c.recv(65536)
                if not d: return
                buf += d
                while len(buf) >= 4:
                    n, = struct.unpack_from('<I', buf, 0)
                    if len(buf) < 4 + n: break
                    body, buf = buf[4:4 + n], buf[4 + n:]
                    try: m = json.loads(body)
                    except ValueError: continue
                    if m.get('type') == 'hello' and not welcomed:
                        self.hellos.append(m); welcomed = True
                        c.sendall(encode_msg(dict(type='welcome', protocol=PROTOCOL, version='pip-stub', rev=1,
                                                  state=dict(telemetry={}, navigation=dict(NAV), sessions={}, front=dict(cluster='livi')))))
                    elif m.get('type') == 'action': self.actions.append(m.get('action'))
        except OSError: pass
        finally: c.close()

    def close(self):
        self.stop = True; self.srv.close()
        try: os.unlink(self.path)
        except OSError: pass


def test_card(path, seconds=6, fps=10):
    ff = shutil.which(os.environ.get('HMIEMU_FFMPEG', 'ffmpeg'))
    if not ff: sys.exit('--test-card needs ffmpeg on the PATH (or HMIEMU_FFMPEG)')
    r = subprocess.run([ff, '-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc2=size=640x480:rate=%d' % fps, '-t', str(seconds),
                        '-c:v', 'libx264', '-profile:v', 'baseline', '-g', str(fps * 2), '-bf', '0', '-bsf:v', 'h264_mp4toannexb', '-f', 'h264', path])
    if r.returncode != 0 or not os.path.getsize(path): sys.exit('this ffmpeg cannot make an H.264 test card')


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('clip', nargs='?', help='H.264 in Annex B form (altscreen_decode.py -o cluster.h264)')
    ap.add_argument('--test-card', action='store_true', help='no capture: play a 640 x 480 test card made with ffmpeg')
    ap.add_argument('--socket', default=os.path.join(tempfile.gettempdir(), 'pipstub', 'core.sock'), help="the stand-in of LIVI's core socket (default %(default)s)")
    ap.add_argument('--tap-port', type=int, default=47980, help="the video tap's port (HMIEmu's --aa-tap, default %(default)s)")
    ap.add_argument('--fps', type=float, default=10.0, help='pictures per second (the cluster map of a phone is about 8..30)')
    ap.add_argument('--for', dest='for_s', type=float, help='stop after this many seconds')
    a = ap.parse_args(argv)
    if bool(a.clip) == a.test_card: ap.error('give a clip or --test-card')
    path = a.clip
    if a.test_card:
        path = os.path.join(tempfile.mkdtemp(prefix='pipcard'), 'card.h264'); test_card(path)
    data = open(path, 'rb').read(); pics = pictures(data)
    if not pics: sys.exit('%s: no H.264 pictures in Annex B form (an H.265 capture is not played)' % path)
    if not any(k for k, _ in pics): sys.exit('%s: no key frame' % path)
    tap = Tap(a.tap_port, pics, a.fps); core = Core(a.socket); core.start(); tap.start()
    print('%d pictures (%d key frames) from %s at %g a second' % (len(pics), sum(1 for k, _ in pics if k), path, a.fps), flush=True)
    print('core socket %s, video tap 127.0.0.1:%d' % (a.socket, tap.port), flush=True)
    print('now: python3 -m hmiemu bridge livi g30-high --socket %s --ignition --guidance --video-source aa-cluster --aa-tap %d' % (a.socket, tap.port), flush=True)
    try:
        t_end = time.time() + a.for_s if a.for_s else None
        while t_end is None or time.time() < t_end: time.sleep(0.5)
    except KeyboardInterrupt: pass
    finally: tap.close(); core.close()
    print('sent %d pictures, %d tap clients, %d hellos' % (tap.sent, tap.joined, len(core.hellos)))


if __name__ == '__main__':
    main()
