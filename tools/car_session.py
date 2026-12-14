#!/usr/bin/env python3
"""car_session.py: the next car session's steps from the computer (docs/NEXT_CAR_SESSION.md), one SSH connection a command.

Everything it copies lands in BACKUP/session-<YYYYMMDD>/ (car data: gitignored, never committed). The head unit as in hud_c05.py
(root@169.254.199.99, the installer's password; commands on hu-omap).

  clusterhud (section "First: clusterhud on the F54"):
    python3 tools/car_session.py prefs log=2 keep=1          clusterhud prefs (one file per key); key=- removes it; no args: list
    python3 tools/car_session.py snap <label>                 the service's state: pid, pid file, exefile, preloaded libraries, home,
                                                              prefs, kept state (state/), clusterhud-state's text, the log's head and
                                                              tail, mm-ipod's start; saved as chs/<nn>-<label>.txt, the raw state and
                                                              log beside it
    python3 tools/car_session.py tx <0|1|2|3|4|auto>          force the transmission type (prefs/most_tx; auto removes it), then restart the service (it reads the switch at start)
    python3 tools/car_session.py term                         SIGTERM to the pid of /dev/shmem/clusterhud-pid; pid file gone?
                                                              the log's last lines; then waits up to 20 s for a new service
    python3 tools/car_session.py kill9                        kill -9 the service (exefile checked: /bin/cat); times until the
                                                              client's new service (new pid file) and its first drawing
    python3 tools/car_session.py log [n]                      the last n (40) lines of /dev/shmem/clusterhud.log
    python3 tools/car_session.py mmipod                       mm-ipod's pid and start (item 9: a reset shows as a new pid)
    python3 tools/car_session.py caps                         clusterhud's chs_tool on the unit: chs_caps, area_info and
                                                              chs_bitmap_probe for the HUD (libchs-tool.so into /dev/shmem, run as
                                                              CHS_TOOL=caps LD_PRELOAD=... /bin/cat; app id chs-tool)
    python3 tools/car_session.py bitmap <pattern|picture.png> [WxH] [x,y] [ext] [count] [hold s] [map|side]
                                                              test pictures through the service (items 3 / 11, steps 4.2 / 4.6 with
                                                              `tx`): bands, checker, ramp, frame, or a PNG (converted to BGRA here);
                                                              default 248x116 at 0,0, 3 pictures, 10 s up; the service log's times
    python3 tools/car_session.py fps <style> [WxH] [x,y] [count 40] [frames 20]
                                                              gauge fps through the service: hud_gauge.py's style (speed, rpm-solid,
                                                              rpm-seg10, combo-lean, ...) as <frames> different pictures in one BGRA
                                                              file, <count> sends in turn; how many the service took (chs_tool's
                                                              "taken:" line; the rest refused busy) and the HUD's own time a
                                                              picture (caps: "N ms a picture")
  cluster scene URLs (step 5; needs alt_screen_url_live, set by: CPA_ALT_LIVE=1 sh tools/altscreen_car.sh try ...):
    python3 tools/car_session.py url list                     the numbered URLs
    python3 tools/car_session.py url <nr | next | URL>        write alt_screen_url, wait for the probe's showUI line and 10 s of
                                                              stream figures, print them and the photo's file name
    python3 tools/car_session.py offers                       the iPhone's altScreenURLs / suggestUI lines in the probe log
    python3 tools/car_session.py ultra [<version> | off]      CarPlay Ultra check: writes cp_source_version (e.g. 950.7.1, LIVI's
                                                              receiver; off removes it; needs the alt_screen probe on), applied at
                                                              the iPhone's next /info (reconnect it); no argument: the iAP2
                                                              identification line (rghook.log), the /info version line, the
                                                              iPhone's SETUP requests and responses, teardowns and any Ultra key
                                                              (vehicleState, uiSync, theme, type 130, enabledFeatures)
    python3 tools/car_session.py hudcall [@0|@2] '<fkt> <hex>' ...
                                                              HUDTerminal calls by hand through the test channel (#v2, ack pacing),
                                                              e.g. hudcall @0 'c04 0018' 'c04 001801' (ImageGetSize of the 6WB
                                                              cluster's top strip, both forms); prints the answers from the plugin
                                                              log (needs the plugin's HUD debug log for the "fkt" lines)
    python3 tools/car_session.py samples [<label>]            image samples for HMIEmu offline: the iPhone's alternate-screen stream
                                                              (cluster.h264: parameter sets + every picture since the last keyframe),
                                                              the player's picture as reduced for the HUD (hudvideo.bgra -> .png)
                                                              and the alt_screen / hud_video / alt_screen2 switches, into
                                                              samples/<WxH>-<label>-<time>/ (WxH = the alt_screen size)
    python3 tools/car_session.py ultra theme <id> | theme off writes / removes cp_theme: a car maker's theme asset id (LIVI's
                                                              "44C9FA31EC:985:19.0" form or the id alone) in the iAP2 identification
                                                              (librghook.so, Wi-Fi and USB CarPlay transports), from the next
                                                              identification (reconnect the iPhone)
  1.6.0-beta.3:
    python3 tools/car_session.py bootlog [pattern]            sloginfo since boot into BACKUP/ (Wi-Fi credentials, BT addresses blanked);
                                                              prints the CarPlay connection lines (or those matching pattern)
    python3 tools/car_session.py cpcmd '<type> [@main|@alt] key=value ...'
                                                              a CarPlay command by hand (turns cp_cmds on: Restart to apply once);
                                                              prints the send's result and the iPhone's answer
  at the end:
    python3 tools/car_session.py fetch                        the logs (carplaymenu, cppinch, cppip, clusterhud, its state, rghook) and
                                                              a filtered sloginfo (no Wi-Fi name / passphrase, no BT addresses)
    python3 tools/car_session.py report                       clusterhud-report.md: the clusterhud session's 11 items to fill in, with
                                                              the collected lines (check it for street names before sending)
"""
import os
import re
import shlex
import sys
import time

TOOLS = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)
import hud_c05 as C  # noqa: E402

HOME = '/var/opt/hmi/data/rw/clusterhud'
SW = '/var/opt/hmi/data/rw/carplaymenu'
SHM = '/dev/shmem'
PIDF = SHM + '/clusterhud-pid'
SESSION = os.path.join(ROOT, 'BACKUP', 'session-' + time.strftime('%Y%m%d'))

M = 'maps:/car/instrumentcluster'
NG = 'nextGenHostedContent:'
URLS = [
    # A. base paths
    M, M + '/map', M + '/instructioncard', 'maps:/', 'nowplaying://',
    # C. other projects' variants
    M + '?showETA=yes&maneuverLayout=leftAligned&showSpeedLimit=no',
    M + '?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=no',
    M + '?showETA=yes&maneuverLayout=rightAligned&showSpeedLimit=no',
    M + '/map?showETA=no&maneuverLayout=topAligned&showSpeedLimit=no',
    M + '/map?showETA=no&maneuverLayout=no&showSpeedLimit=no',
    M + '?showETA=no&showSpeedLimit=no&showCompass=no',
    M + '?showETA=yes&showSpeedLimit=yes&showCompass=yes',
    M + '/map?showETA=yes&maneuverLayout=topAligned&showSpeedLimit=yes&showCompass=yes',
    M + '/map?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=',
    M + '?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=leftaligned',
    M + '?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=topaligned',
    M + '?showSpeedLimit=user&showCompass=user&showETA=no&maneuverLayout=rightaligned',
    # D. nextGenHostedContent (last: may drop the session)
    NG + '/?altScreenPresentation=',
    NG + '/?altScreenPresentation=deck',
    NG + '/?altScreenPresentation=passengerDisplay',
    NG + '/maps/?altScreenPresentation=dcaCarousel',
    NG + '/maps/?altScreenPresentation=dcaCarousel&maneuverLayout=topAligned',
    NG + '/maps/?altScreenPresentation=mapsMediaCarousel&showETA=yes&maneuverLayout=leftAligned',
]
URLS += [u + ('&' if '?' in u else '?') + 'mapsPresentation=anyContent' for u in URLS[17:23]]  # 24..29
URLS += ['altScreenPresentation:/passengerDisplay']                                            # 30


def photo_name(nr, url, app='apple'):
    s = re.sub(r'_+', '_', re.sub(r'[:/?&=]', '_', url)).strip('_')
    return '%02d_%s_%s.png' % (nr, s, app)


def private(text):
    """drops what must not leave the car: Wi-Fi names / passphrases, BT and MAC addresses, phone names"""
    out = []
    for l in text.splitlines():
        if re.search(r'ssid|passphrase|psk|wpa|password|devicename|device name|iphone', l, re.I):
            out.append('[line removed: private]')
            continue
        out.append(re.sub(r'\b[0-9A-Fa-f]{2}([:-][0-9A-Fa-f]{2}){5}\b', 'xx:xx:xx:xx:xx:xx', l))
    return '\n'.join(out) + '\n'


def text_part(raw):
    """clusterhud-state: the printable runs (the text part after the struct)"""
    return '\n'.join(m.decode('latin1') for m in re.findall(rb'[\x20-\x7e\t\n]{4,}', raw))


class Car(object):
    def __init__(self, host=None):
        self.hu = C.HeadUnit(host or os.environ.get('CPA_HOST', C.DEFAULT_HOST))

    def sh(self, cmd):
        return self.hu.omap(cmd)

    def raw(self, path):
        r = C.subprocess.run(['ssh', '-o', 'LogLevel=ERROR', '-o', 'ControlPath=' + self.hu.sock, '-o', 'BatchMode=yes',
                              self.hu.host, self.hu.on + 'cat ' + shlex.quote(path)], capture_output=True)
        return r.stdout if r.returncode == 0 else b''

    def pid(self):
        return self.sh('cat %s 2>/dev/null' % PIDF).strip()

    def close(self):
        self.hu.close()


def save(sub, name, data):
    d = os.path.join(SESSION, sub)
    os.makedirs(d, exist_ok=True)
    p = os.path.join(d, name)
    with open(p, 'wb' if isinstance(data, bytes) else 'w') as f:
        f.write(data)
    return p


def next_no(sub):
    d = os.path.join(SESSION, sub)
    os.makedirs(d, exist_ok=True)
    return 1 + len([n for n in os.listdir(d) if n.endswith('.txt')])


def cmd_prefs(car, args):
    for a in args:
        k, _, v = a.partition('=')
        if not re.match(r'^[a-z0-9_]+$', k):
            sys.exit('bad key %r' % k)
        if v == '-':
            car.sh('rm -f %s/prefs/%s' % (HOME, k))
        else:
            car.sh('echo %s > %s/prefs/%s' % (shlex.quote(v), HOME, k))
    print(car.sh('cd %s/prefs 2>/dev/null && for f in *; do [ -f "$f" ] && echo "$f=$(cat $f)"; done' % HOME) or '(no prefs)')


def snapshot(car, label):
    pid = car.pid()
    parts = ['# %s  %s' % (label, time.strftime('%Y-%m-%d %H:%M:%S')),
             '## pid file: %s' % (pid or '(none)')]
    if pid:
        parts.append('## exefile: ' + (car.sh('cat /proc/%s/exefile 2>&1' % pid).strip() or '(empty)'))
        parts.append('## pidin -p %s mem (clusterhud lines):\n' % pid +
                     car.sh('pidin -p %s mem 2>&1 | grep -i -e clusterhud -e "^ *%s" ' % (pid, pid)))
    parts.append('## pidin arg (clusterhud / cat lines):\n' + car.sh('pidin arg 2>/dev/null | grep -i -e clusterhud -e "/bin/cat"'))
    parts.append('## mm-ipod:\n' + car.sh('pidin -p mm-ipod times 2>&1 | head -5'))
    parts.append('## home:\n' + car.sh('ls -lR %s 2>&1' % HOME))
    parts.append('## prefs:\n' + car.sh('cd %s/prefs 2>/dev/null && for f in *; do [ -f "$f" ] && echo "$f=$(cat $f)"; done' % HOME))
    parts.append('## kept state (state/):\n' + car.sh('cd %s/state 2>/dev/null && for f in *; do [ -f "$f" ] && echo "== $f" && cat "$f" && echo; done' % HOME))
    parts.append('## carplaymenu/cluster: ' + car.sh('cat %s/cluster 2>&1' % SW).strip())
    st = car.raw(SHM + '/clusterhud-state')
    parts.append('## clusterhud-state (%d bytes), text part:\n%s' % (len(st), text_part(st)))
    log = car.raw(SHM + '/clusterhud.log').decode('latin1')
    ll = log.splitlines()
    parts.append('## clusterhud.log: %d lines; first 30:\n%s\n## last 30:\n%s' % (len(ll), '\n'.join(ll[:30]), '\n'.join(ll[-30:])))
    n = next_no('chs')
    base = '%02d-%s' % (n, re.sub(r'[^A-Za-z0-9_.-]', '_', label))
    if st:
        save('chs', base + '.state', st)
    save('chs', base + '.log', log)
    p = save('chs', base + '.txt', private('\n'.join(parts)))
    return p, '\n'.join(parts)


def cmd_snap(car, args):
    p, text = snapshot(car, args[0] if args else 'snap')
    print(private(text))
    print('saved:', p)


def cmd_tx(car, args):
    v = args[0] if args else ''
    if v == 'auto':
        cmd_prefs(car, ['most_tx=-'])
    elif v in ('0', '1', '2', '3', '4'):
        cmd_prefs(car, ['most_tx=' + v])
    else:
        sys.exit('tx 0 | 1 | 2 | 3 | 4 | auto')
    # the service reads its MOST switches only when it starts (car 2026-12-09: a reconnect kept the old type while keep was set)
    pid = car.pid()
    if pid:
        car.sh('kill -TERM %s' % pid)
        p, t = wait_new_service(car, pid)
        print('service restarted for the switch: %s' % ('pid %s after %.1f s' % (p, t) if p else 'no new one within 20 s (reconnect CarPlay)'))
    else:
        print('no service running: it takes the switch when CarPlay starts it')


def wait_new_service(car, old, limit=20.0):
    t0 = time.time()
    while time.time() - t0 < limit:
        p = car.pid()
        if p and p != old:
            return p, time.time() - t0
        time.sleep(0.5)
    return '', None


def cmd_term(car, args):
    pid = car.pid()
    if not pid:
        sys.exit('no /dev/shmem/clusterhud-pid: no service running')
    t0 = time.time()
    car.sh('kill -TERM %s' % pid)
    gone = None
    while time.time() - t0 < 5:
        if car.pid() != pid:
            gone = time.time() - t0
            break
        time.sleep(0.2)
    print('SIGTERM to %s: pid file %s' % (pid, 'removed after %.1f s' % gone if gone is not None else 'STILL THERE after 5 s'))
    print('alive?', car.sh('pidin -p %s 2>&1 | tail -1' % pid).strip())
    print('log tail:\n' + '\n'.join(car.raw(SHM + '/clusterhud.log').decode('latin1').splitlines()[-8:]))
    print('HUD cleared? (look now)')
    p, t = wait_new_service(car, pid)
    print('new service: %s' % ('pid %s after %.1f s' % (p, t) if p else 'none within 20 s'))
    snapshot(car, 'after-term')


def cmd_kill9(car, args):
    pid = car.pid()
    if not pid:
        sys.exit('no /dev/shmem/clusterhud-pid: no service running')
    exe = car.sh('cat /proc/%s/exefile 2>/dev/null' % pid).strip()
    if exe and exe != '/bin/cat':
        sys.exit('pid %s is %s, not /bin/cat: left alone' % (pid, exe))
    t0 = time.time()
    car.sh('kill -9 %s' % pid)
    print('kill -9 %s (exefile %s); HUD cleared? (look now)' % (pid, exe or 'unreadable'))
    p, t = wait_new_service(car, pid)
    print('new service: %s' % ('pid %s after %.1f s' % (p, t) if p else 'none within 20 s'))
    if p:
        time.sleep(3)
        print('log tail:\n' + '\n'.join(car.raw(SHM + '/clusterhud.log').decode('latin1').splitlines()[-12:]))
    snapshot(car, 'after-kill9')


TOOL_LIB = os.environ.get('CHS_TOOL_LIB', os.path.expanduser('~/Trees/clusterhud-car/plugin/libchs-tool.so'))


def run_tool(car, cmd, secs):
    if not os.path.exists(TOOL_LIB):
        sys.exit('no %s: build it (clusterhud branch car-tools: ./build.sh) or set CHS_TOOL_LIB' % TOOL_LIB)
    car.hu.omap('cat > %s/libchs-tool.so && chmod 755 %s/libchs-tool.so' % (SHM, SHM), open(TOOL_LIB, 'rb').read())
    t0 = time.time()
    out = car.sh('CHS_TOOL=%s LD_PRELOAD=%s/libchs-tool.so /bin/cat </dev/null 2>&1; echo "exit $?"' % (shlex.quote(cmd), SHM))
    if not out.strip():
        out = car.sh('cat %s/chs-tool.out' % SHM)
    print(out.rstrip())
    print('(%.1f s)' % (time.time() - t0))
    return out


def cmd_caps(car, args):
    out = run_tool(car, 'caps', 30)
    print('saved:', save('chs', '%02d-caps.txt' % next_no('chs'), out))


def cmd_bitmap(car, args):
    if not args:
        sys.exit('bitmap <bands|checker|ramp|frame|picture.png> [WxH] [x,y] [ext 0|1] [count] [hold s] [map|side]')
    src = args[0]
    w, h = (int(v) for v in (args[1] if len(args) > 1 else '248x116').lower().split('x'))
    x, y = (int(v) for v in (args[2] if len(args) > 2 else '0,0').split(','))
    ext = args[3] if len(args) > 3 else ('1' if x < 0 or y < 0 else '0')
    count = args[4] if len(args) > 4 else '3'
    hold = args[5] if len(args) > 5 else '10'
    area = args[6] if len(args) > 6 else 'map'
    if os.path.exists(src):
        C.need_pil()
        from PIL import Image
        im = Image.open(src).convert('RGBA').resize((w, h))
        r, g, b, a = im.split()
        car.hu.omap('cat > %s/chs-tool.bgra' % SHM, Image.merge('RGBA', (b, g, r, a)).tobytes())
        src = SHM + '/chs-tool.bgra'
    cmd = ' '.join(['bitmap', src, str(w), str(h), str(x), str(y), ext, count, hold, area])
    start = len(car.raw(SHM + '/clusterhud.log').splitlines())
    out = run_tool(car, cmd, int(hold) + 40)
    log = car.raw(SHM + '/clusterhud.log').decode('latin1').splitlines()[start:]
    print('--- clusterhud.log meanwhile (%d lines):' % len(log))
    print('\n'.join(log[-40:]))
    print('saved:', save('chs', '%02d-bitmap-%dx%d.txt' % (next_no('chs'), w, h), out + '\n--- clusterhud.log\n' + '\n'.join(log) + '\n'))


def cmd_fps(car, args):
    """gauge pictures through clusterhud as fast as it takes them: fps <style> [WxH] [x,y] [count] [frames]"""
    import hud_gauge as G
    if not args or args[0] not in G.STYLES:
        sys.exit('fps <%s> [WxH] [x,y] [count 40] [frames 20]' % '|'.join(sorted(G.STYLES)))
    style = args[0]
    w, h = (int(v) for v in args[1].lower().split('x')) if len(args) > 1 else G.STYLES[style][0]
    x, y = (int(v) for v in (args[2] if len(args) > 2 else '0,0').split(','))
    count = int(args[3]) if len(args) > 3 else 40
    frames = int(args[4]) if len(args) > 4 else 20
    C.need_pil()
    from PIL import Image
    data, sizes = b'', []
    for k in range(frames):
        im = G.render(style, G.values(style, k, frames), w, h)
        sizes.append(len(G.coded(im)))
        r, g, b, a = im.split()
        data += Image.merge('RGBA', (b, g, r, a)).tobytes()
    car.hu.omap('cat > %s/chs-tool.bgra' % SHM, data)
    ext = '1' if x < 0 or y < 0 else '0'
    cmd = ' '.join(['bitmap', SHM + '/chs-tool.bgra', str(w), str(h), str(x), str(y), ext, str(count), '3', 'map'])
    start = len(car.raw(SHM + '/clusterhud.log').splitlines())
    out = run_tool(car, cmd, count + 40)
    log = car.raw(SHM + '/clusterhud.log').decode('latin1').splitlines()[start:]
    m = re.search(r'taken: (\d+) of (\d+) picture\(s\) in (\d+) ms \((\d+) refused busy\)', out)
    # the HUD's own pace: the service's time for the last picture (chs_tool caps, "N ms a picture"); the hand-over rate alone said
    # 55 fps where the HUD drew 4 (car 2026-12-09)
    k = re.search(r'map:.*?limits: [^\n]*?(\d+) calls, (\d+) ms a picture', run_tool(car, 'caps', 30), re.S)
    head = '%s %dx%d at %d,%d: %d frames, coded %d..%d bytes (%d..%d calls of 2002)' % (
        style, w, h, x, y, frames, min(sizes), max(sizes), G.calls(min(sizes), 2002), G.calls(max(sizes), 2002))
    rate = ('%s of %s pictures taken by the service (%s refused busy)' % (m.group(1), m.group(2), m.group(4))) if m else 'no taken line'
    if k:
        rate += '; the HUD: %s ms a picture, %s calls (about %.1f fps)' % (k.group(2), k.group(1), 1000.0 / max(1, int(k.group(2))))
    busy = len([l for l in out.splitlines() if re.match(r'picture \d+: (?!0 )', l)])
    print('--- clusterhud.log meanwhile (%d lines, last 20):' % len(log))
    print('\n'.join(log[-20:]))
    print(head)
    print('  ' + rate + ('; %d picture(s) refused' % busy if busy else ''))
    print('saved:', save('chs', '%02d-fps-%s-%dx%d.txt' % (next_no('chs'), style, w, h),
                         head + '\n' + rate + '\n' + out + '\n--- clusterhud.log\n' + '\n'.join(log) + '\n'))


def cmd_log(car, args):
    n = int(args[0]) if args else 40
    print('\n'.join(car.raw(SHM + '/clusterhud.log').decode('latin1').splitlines()[-n:]))


def cmd_mmipod(car, args):
    print(car.sh('pidin -p mm-ipod times 2>&1; pidin -p mm-ipod 2>&1 | head -3'))


def url_state(nr=None):
    p = os.path.join(SESSION, 'cluster-urls', '.last')
    if nr is None:
        try:
            return int(open(p).read())
        except (OSError, ValueError):
            return 0
    save('cluster-urls', '.last', str(nr))


def cmd_url(car, args):
    if not args or args[0] == 'list':
        for k, u in enumerate(URLS, 1):
            print('%2d  %s' % (k, u))
        return
    a = args[0]
    if a == 'next':
        nr = url_state() + 1
    elif a.isdigit():
        nr = int(a)
    else:
        nr = 0
    url = URLS[nr - 1] if 1 <= nr <= len(URLS) else a
    if nr and nr > len(URLS):
        sys.exit('no URL %d (1..%d)' % (nr, len(URLS)))
    if len(url) > 159:
        sys.exit('longer than the probe takes (159)')
    start = len(car.raw(SHM + '/cppinch.log').splitlines())
    car.sh('echo %s > %s/alt_screen_url' % (shlex.quote(url), SW))
    print('%s -> alt_screen_url' % url)
    t0, lines = time.time(), []
    while time.time() - t0 < 16:
        new = car.raw(SHM + '/cppinch.log').decode('latin1').splitlines()[start:]
        lines = [l for l in new if 'showUI' in l or 'forceKeyFrame' in l or 'TEARDOWN' in l]
        if any('+10 s' in l for l in lines) or any('TEARDOWN' in l for l in lines):
            break
        time.sleep(1)
    print('\n'.join(lines) or 'no showUI line: is alt_screen_url_live set (CPA_ALT_LIVE=1 on try) and stream 111 up?')
    if nr:
        url_state(nr)
    save('cluster-urls', '%02d.log' % nr if nr else 'adhoc-%d.log' % int(time.time()), '\n'.join(lines) + '\n')
    print('photo: BACKUP/session-%s/cluster-urls/%s  (or _google)' % (time.strftime('%Y%m%d'), photo_name(nr, url)))


def cmd_offers(car, args):
    log = car.raw(SHM + '/cppinch.log').decode('latin1')
    print('\n'.join(l[:220] for l in log.splitlines() if re.search(r'altScreenURLs|suggestUI|altScreen', l))[-6000:])


ULTRA_RE = (r'sourceVersion|SETUP request|SETUP response|SETUP streams|teardown|TEARDOWN|vehicleState|uiSync|[Tt]heme|clientType|'
            r'enabledFeatures|"type": ?130|type 130|features')


def cmd_ultra(car, args):
    if args and args[0] == 'theme':
        if args[1:2] == ['off']:
            car.sh('rm -f %s/cp_theme' % SW)
            print('cp_theme removed: no theme id from the next identification (reconnect the iPhone)')
            return
        if len(args) < 2 or not re.fullmatch(r'[A-Za-z0-9._-]{1,40}(:[0-9]{1,9}(:[0-9.]{1,15})?)?', args[1]):
            sys.exit('a theme is an id (letters, digits, . _ -), optionally :version:sdk, e.g. 44C9FA31EC:985:19.0')
        car.sh('echo %s > %s/cp_theme' % (args[1], SW))
        print('cp_theme = %s: reconnect the iPhone, then `cs ultra`' % args[1])
        return
    if args and args[0] == 'off':
        car.sh('rm -f %s/cp_source_version' % SW)
        print('cp_source_version removed: the stock sourceVersion from the next /info (reconnect the iPhone)')
        return
    if args:
        if not re.fullmatch(r'[0-9.]{1,15}', args[0]):
            sys.exit('a version is digits and dots, e.g. 950.7.1')
        car.sh('echo %s > %s/cp_source_version' % (args[0], SW))
        print('cp_source_version = %s: reconnect the iPhone (screen away from CarPlay and back is not enough: unplug / Wi-Fi off and on),'
              ' then `cs ultra`' % args[0])
        return
    ident = car.raw('/var/iap/rghook.log').decode('latin1')
    lines = [l[:220] for l in ident.splitlines() if 'IdentificationInformation' in l or 'IdentificationRe' in l][-4:]
    log = car.raw(SHM + '/cppinch.log').decode('latin1')
    lines += [l[:220] for l in log.splitlines() if re.search(ULTRA_RE, l)]
    print('\n'.join(lines)[-8000:] or 'nothing yet: is the alt_screen probe on, did the iPhone connect since?')


def png_rgba(w, h, bgra):
    """a BGRA buffer as PNG bytes (no PIL on purpose: the tools run with a plain Python)"""
    import struct
    import zlib
    rows = b''.join(b'\0' + bytes(x for i in range(y * w * 4, (y + 1) * w * 4, 4)
                                  for x in (bgra[i + 2], bgra[i + 1], bgra[i], bgra[i + 3])) for y in range(h))

    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


def nums(text, n):
    out = []
    for t in text.split()[:n]:
        try:
            out.append(int(t, 0))
        except ValueError:
            break
    return out


def cmd_hudcall(car, args):
    term = [a for a in args if a in ('@0', '@2')]
    calls = [a for a in args if a not in ('@0', '@2')]
    if not calls or not all(re.fullmatch(r'[0-9a-fA-F]{3} [0-9a-fA-F ]*', c) for c in calls):
        sys.exit("calls are '<fkt hex> <data hex>', e.g. 'c04 0018'")
    before = len(car.raw(SHM + '/carplaymenu.log'))
    car.hu.push('#v2\n#pace ack 300\n%s%s\n#end\n' % (term[0] + '\n' if term else '', '\n'.join(calls)))
    time.sleep(1.0)
    log = car.raw(SHM + '/carplaymenu.log')[before:].decode('latin1')
    lines = [l for l in log.splitlines() if re.search(r'fkt|test channel|ErrorAck|Error|answer', l)]
    print('\n'.join(lines) or '(no answer lines: HUD debug log on? the plugin log may have been rotated)')


def cmd_samples(car, args):
    sw = {f: car.raw('%s/%s' % (SW, f)).decode('latin1') for f in ('alt_screen', 'hud_video', 'alt_screen2')}
    a = nums(sw['alt_screen'], 2)
    size = '%dx%d' % tuple(a) if len(a) == 2 else 'default'
    label = re.sub(r'[^A-Za-z0-9_.-]', '_', args[0]) if args else 'sample'
    d = 'samples/%s-%s-%s' % (size, label, time.strftime('%H%M%S'))
    save(d, 'switches.txt', ''.join('%s: %s\n' % (k, v.strip() or '(absent)') for k, v in sw.items()))
    h264 = car.raw(SHM + '/cluster.h264')
    if h264:
        print('saved', save(d, 'cluster.h264', h264), len(h264), 'bytes (replay: HMIEmu / ffmpeg -i cluster.h264 frame%03d.png)')
    else:
        print('no cluster.h264: is the alternate screen taken (alt_screen 5th number 2) and streaming?')
    bgra = car.raw(SHM + '/hudvideo.bgra')
    hv = nums(sw['hud_video'], 2) or [248, 116]
    # the player writes its 1st picture and every 100th: right after a (re)start that is the black first one, so wait for the next
    t0 = time.time()
    while bgra and not any(bgra[i] or bgra[i + 1] or bgra[i + 2] for i in range(0, len(bgra) - 3, 4)) and time.time() - t0 < 40:
        if t0 == time.time() or not hasattr(cmd_samples, 'said'):
            print('hudvideo.bgra is black (the player\'s first picture?): waiting up to 40 s for its next one (every 100th)')
            cmd_samples.said = True
        time.sleep(3)
        bgra = car.raw(SHM + '/hudvideo.bgra')
    if bgra and len(hv) == 2 and len(bgra) == hv[0] * hv[1] * 4:
        print('saved', save(d, 'hudvideo-%dx%d.png' % tuple(hv), png_rgba(hv[0], hv[1], bgra)), '(the picture as the player sized it)')
        save(d, 'hudvideo-%dx%d.bgra' % tuple(hv), bgra)
    elif bgra:
        print('hudvideo.bgra is %d bytes, not %s x 4: saved raw' % (len(bgra), 'x'.join(map(str, hv))))
        save(d, 'hudvideo.bgra', bgra)
    pip = car.raw(SHM + '/cppip.log')
    if pip:
        save(d, 'cppip.log', pip)
    print('in', os.path.join(SESSION, d))


def cmd_fetch(car, args):
    d = time.strftime('logs-%H%M%S')
    for f in ('carplaymenu.log', 'cppinch.log', 'cppip.log', 'clusterhud.log', 'clusterhud-state', 'clusterhud-pid'):
        b = car.raw(SHM + '/' + f)
        if b:
            print('saved', save(d, f, b), len(b))
    b = car.raw('/var/iap/rghook.log')
    if b:
        print('saved', save(d, 'rghook.log', b), len(b))
    sl = car.sh('sloginfo 2>/dev/null | tail -3000')
    print('saved', save(d, 'sloginfo-filtered.txt', private(sl)))
    print('saved', save(d, 'cluster', car.sh('cat %s/cluster 2>&1' % SW)))


ITEMS = [
    ('service start from mm-ipod; QNX assumptions (vsnprintf / signal imports, SOCK_DGRAM 2, libsocket.so.3 calls, EAGAIN, '
     '/dev/shmem write-in-place)', r'start|listen|socket|bind|error|fail'),
    ('detection: mini-f5x-hud, HUD installed/allowed/available, handles, buffer 120x72 (C04), arrow box (35,15) 50x50, text roles',
     r'family|profile|measured|c04|handle|caps|role|box'),
    ('type 4 on the DSI link; fall-back to 0 once, remembered (most_tx_00); points 40 -> 96 with CAPS_CHANGED; most_tx forcing',
     r'type|batch|most_tx|points|CAPS'),
    ('picture through chs_draw same as 1.5.3; lanes, roundabouts; time per drawing vs refresh_ms', r'draw|refresh|ms'),
    ('effects: fill, blink phases, hud_colour / _day, day vs night colour, palette index 0 transparent or white',
     r'palette|tone|colour|color|blink|fill|night|day'),
    ('factory take-over: BMW navigation / check-control silence the service; drawing back after', r'factory|FACTORY'),
    ('lease and recovery: kill mid-route, session end (areas released after 3 s), SIGTERM clears and removes the pid file',
     r'lease|release|SIGTERM|term|exit|claim'),
    ('installer: home, version, users/carplay, exefile, pidin mem, upgrade -> chs, --cluster most, uninstall removes the home', None),
    ('worker stack in mm-ipod: crash or reset of mm-ipod?', None),
    ('text: 32-character limit, UTF-16 / fall-back coding, comma rule', r'text|210|coding|comma'),
    ('bitmaps: chs_bitmap_probe (250x116 nominal, ~410x119 extended at x=-158): no bitmap client', r'bitmap'),
]


def cmd_report(car, args):
    d = os.path.join(SESSION, 'chs')
    snaps = sorted(n for n in os.listdir(d) if n.endswith('.txt')) if os.path.isdir(d) else []
    logs = sorted(n for n in os.listdir(d) if n.endswith('.log')) if os.path.isdir(d) else []
    log = open(os.path.join(d, logs[-1]), encoding='latin1').read() if logs else ''
    out = ['# clusterhud on the MINI F54 (HU 1703): car results %s' % time.strftime('%Y-%m-%d'), '',
           'For the "Cluster/HUD service library design" session. Build: branch car-session-next (clusterhud b886949, client '
           '7d5c151 merged with claude/altscreen-showui). CHECK FOR STREET NAMES before sending.', '',
           '| # | item | result (pass / fail / not reached) | notes |', '|---|---|---|---|']
    out += ['| %d | %s | | |' % (k, t) for k, (t, _) in enumerate(ITEMS, 1)]
    out += ['', 'Differences from 1.5.3:', '', 'Photos (BACKUP/ only):', '']
    for k, (t, pat) in enumerate(ITEMS, 1):
        if not pat:
            continue
        hits = [l for l in log.splitlines() if re.search(pat, l, re.I)][:25]
        if hits:
            out += ['## %d: log lines (%s)' % (k, logs[-1]), '```', private('\n'.join(hits)).rstrip(), '```', '']
    for s in snaps:
        out += ['## snapshot %s' % s, '```', open(os.path.join(d, s)).read().rstrip()[:6000], '```', '']
    p = save('', 'clusterhud-report.md', '\n'.join(out) + '\n')
    print('written:', p)


SECRET = re.compile(r'(?i)(ssid|passphrase|psk|password|passkey|wpa)\S*\s*[:=]?\s*\S+')
MAC = re.compile(r'(?i)\b([0-9a-f]{2}[:-]){5}[0-9a-f]{2}\b')


def cmd_bootlog(car, args):
    """bootlog [pattern]: the unit's system log since boot (sloginfo) into BACKUP/session-<date>/sloginfo-<time>.txt (car data, never
    committed) with Wi-Fi credentials and Bluetooth / MAC addresses blanked; prints the CarPlay connection lines (iAP2, CarPlay, WiFi
    association, mm-ipod, Connectivity) or those matching the pattern. For "CarPlay did not connect by itself after the start"."""
    text = car.sh('sloginfo 2>&1; true')
    text = MAC.sub('xx:xx:xx:xx:xx:xx', SECRET.sub(lambda m: m.group(1) + '=<hidden>', text))
    os.makedirs(SESSION, exist_ok=True)
    out = os.path.join(SESSION, 'sloginfo-%s.txt' % time.strftime('%H%M%S'))
    with open(out, 'w') as f:
        f.write(text)
    pat = re.compile(args[0] if args else r'(?i)carplay|iap2|mm-ipod|connectivity|airplay|wifi|wlan|bonjour|mdns|teardown|session')
    lines = [l for l in text.splitlines() if pat.search(l)]
    print('\n'.join(lines[-200:]))
    print('-- %d of %d lines shown; all in %s' % (min(len(lines), 200), len(text.splitlines()), out))


def cmd_cpcmd(car, args):
    """cpcmd '<type> [@main|@alt] key=value ...' [...]: CarPlay commands by hand through the session thread (switch cp_cmds, on
    with this; Restart to apply once); waits 4 s and prints the new cppinch.log lines (the send's result and its completion)."""
    if not args:
        sys.exit("cpcmd '<type> [@main|@alt] key=value ...' ...")
    car.sh('[ -f %s/cp_cmds ] || echo 1 > %s/cp_cmds' % (SW, SW))
    start = len(car.raw(SHM + '/cppinch.log').splitlines())
    body = '\n'.join(args)
    car.sh('echo %s > %s/cppinch.cmd.tmp && mv %s/cppinch.cmd.tmp %s/cppinch.cmd' % (shlex.quote(body), SHM, SHM, SHM))
    time.sleep(4)
    new = car.raw(SHM + '/cppinch.log').decode('latin1').splitlines()[start:]
    print('\n'.join(l for l in new if 'cmd' in l or 'cp_cmds' in l or 'zoom:' in l) or '(nothing logged: cp_cmds needs a Restart to apply first)')


CMDS = {'prefs': cmd_prefs, 'snap': cmd_snap, 'tx': cmd_tx, 'term': cmd_term, 'kill9': cmd_kill9, 'log': cmd_log,
        'mmipod': cmd_mmipod, 'caps': cmd_caps, 'bitmap': cmd_bitmap, 'fps': cmd_fps, 'url': cmd_url, 'offers': cmd_offers, 'ultra': cmd_ultra, 'samples': cmd_samples, 'hudcall': cmd_hudcall, 'fetch': cmd_fetch, 'report': cmd_report,
        'cpcmd': cmd_cpcmd, 'bootlog': cmd_bootlog}


def main(argv):
    if not argv or argv[0] not in CMDS:
        sys.exit(__doc__)
    if argv[0] == 'url' and (len(argv) < 2 or argv[1] == 'list'):
        return cmd_url(None, ['list'])
    if argv[0] == 'report':
        return cmd_report(None, argv[1:])
    car = Car()
    try:
        CMDS[argv[0]](car, argv[1:])
    finally:
        car.close()


if __name__ == '__main__':
    main(sys.argv[1:])
