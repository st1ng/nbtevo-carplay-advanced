"""carplay-advanced.sh (CarPlay Advanced Settings installer): filesystem-level tests, no head unit.

Only the absolute path constants of a temporary copy of the production script are redirected into a temporary directory. QNX-only
tools (uname, pidin, on, mount, df, sync, OnOffDSICommander) and ssh are simulated; cp/mv/dd/diff/grep/ksh are the host's own.
The ssh stand-in runs the remote command locally, as the head unit would (landing on hu-jacinto unless TEST_LAND says otherwise).
Every test runs under /bin/sh and under ksh (the head unit's shell is a ksh).
"""
import hashlib, json, os, re, shlex, shutil, signal, struct, subprocess, tempfile, time, unittest, urllib.parse, zipfile
from pathlib import Path

HERE = Path(__file__).resolve().parents[1]
SOURCE = HERE / 'carplay-advanced.sh'
FILES = ('CarPlayMenu.manifest', 'CarPlayMenu.xml', 'CarPlayMenu_ALL_Texts.zip', 'CarPlayMenu_ALL_Images.zip', 'libCarPlayMenu.so', 'librghook.so',
         'librghook-kombi.so', 'librghook-chs.so', 'libcppinch.so', 'libcppip.so', 'libcpreboot.so', 'libcpprobe.so', 'boot.sh',
         'restart.sh', 'libclusterhud-svc.so', 'clusterhud.version', 'settings.json')
LIBS = ('libCarPlayMenu.so', 'librghook.so', 'librghook-kombi.so', 'librghook-chs.so', 'libcppinch.so',
        'libcppip.so', 'libcpreboot.so', 'libcpprobe.so', 'libclusterhud-svc.so')
HMI_VERSION = b'NBTevo_ID5_1803_Release ID5_1803-510-1749MA Build 71'          # no trailing newline, as in the firmware
START_SCREEN = b'#!/bin/sh \n\n# Start QNX screen resource manager\nCONFIGFILE=${GRAPHICS_ROOT}/graphics.conf\nscreen -c $CONFIGFILE &\n'
MARK = b'CarPlayMenu boot hook'
# The supported-software table of the copy under test: fake HmiMain3D / libconn_carplay.so contents and their hashes
HMI_006, HMI_1703, CONN = b'HmiMain3D 006', b'HmiMain3D 1703', b'libconn_carplay'
sha = lambda b: hashlib.sha256(b).hexdigest()
TABLE = ['# software file sha256',
         'TEST_006 HmiMain3D %s' % sha(HMI_006), 'TEST_006 libconn_carplay.so %s' % sha(CONN),
         'TEST_1703 HmiMain3D %s' % sha(HMI_1703), 'TEST_1703 libconn_carplay.so %s' % sha(CONN)]
SHELLS = [s for s in ('/bin/sh', shutil.which('ksh')) if s]


def elf(tag=b'new', etype=3, machine=40):
    data = bytearray(64)
    data[:7] = b'\x7fELF\x01\x01\x01'
    struct.pack_into('<HHI', data, 16, etype, machine, 1)
    struct.pack_into('<H', data, 40, 52)
    return bytes(data) + tag


class Base(object):
    SHELL = '/bin/sh'
    RUN_AS = 'sh carplay-advanced.sh'          # how the installer's hints name itself (carplay-advanced.exe: CPA_EXE)
    svc_version = '0.1.0'                      # what the package ships (plugin/clusterhud.version)

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='cpa-test-')
        self.addCleanup(self.tmp.cleanup)
        self.root = r = Path(self.tmp.name)
        self.p = {
            'REMOTE_NODE': r / 'net/hu-omap',
            'FS_ROOT': r / 'fs',
            'HMI_VERSION_FILE': r / 'opt/hmi/ID5/data/ro/version.txt',
            'HMI_BIN': r / 'opt/hmi/bin/zipped/HmiMain3D',
            'HMI_BIN_PLAIN': r / 'opt/hmi/bin/HmiMain3D',
            'CONN_LIB': r / 'opt/conn/lib/carplay/devctrl/libconn_carplay.so',
            'PLUGIN': r / 'var/opt/hmi/data/rw/Plugins/CarPlayMenu',
            'SETTINGS': r / 'var/opt/hmi/data/rw/carplaymenu',
            'CLUSTERHUD_HOME': r / 'var/opt/hmi/data/rw/clusterhud',
            'START_SCREEN': r / 'sysbin/start_screen.sh',
            'LAYOUT': r / 'opt/hmi/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw',
            'LAYOUT_ID5': r / 'opt/hmi/ID5/data/ro/mini/id5/widget/generated/Spec_State_Merged.pbw',
            'LAYOUT_COMMON': r / 'opt/hmi/data/ro/common/widget/generated/Spec_State_Merged.pbw',
            'LAYOUT_COMMON_ID5': r / 'opt/hmi/ID5/data/ro/common/widget/generated/Spec_State_Merged.pbw',
            'MMIPOD': r / 'opt/conn/bin/carplay/mm-ipod',
            'CONNECTIVITY': r / 'opt/conn/bin/Connectivity',
            'CARPLAY_INI': r / 'opt/conn/data/carplay/carplay.ini',
            'NBT_AAD_PLUGIN': r / 'opt/hmi/ID5/data/ro/Plugins/NbtAad',
            'BACKUPS': r / 'var/opt/carplay-advanced-backups',
            'LOCK': r / 'var/opt/carplay-advanced.lock',
            'STAGE': r / 'stage',
            'SHELL_TMP': r / 'tmp',
            'SHMEM': r / 'dev/shmem',
            'PROCFS': r / 'proc',
            'PROBE_HOST': r / 'stubs/probe-host',
        }
        for path in self.p.values():
            path.parent.mkdir(parents=True, exist_ok=True)
        (self.p['FS_ROOT'] / 'opt/hmi/ID5').mkdir(parents=True)
        (self.p['REMOTE_NODE'] / 'fs/sda0/opt/hmi/ID5').mkdir(parents=True)
        self.p['HMI_VERSION_FILE'].write_bytes(HMI_VERSION)
        self.p['HMI_BIN'].write_bytes(HMI_006)
        self.p['CONN_LIB'].write_bytes(CONN)
        self.p['START_SCREEN'].write_bytes(START_SCREEN)
        self.p['START_SCREEN'].chmod(0o755)
        self.p['LAYOUT'].write_bytes(b'PBW original layout')
        self.p['LAYOUT_COMMON_ID5'].write_bytes(b'PBW original common layout')
        self.p['MMIPOD'].write_bytes(elf(b'mm-ipod', etype=2))
        self.p['CONNECTIVITY'].write_bytes(elf(b'Connectivity' * 100, etype=2))
        self.p['CARPLAY_INI'].write_bytes(b'Option: 750_480\n[Screen]\nWidth=750\n')
        content = SOURCE.read_text()
        lines = content.splitlines()
        for key, value in self.p.items():
            matches = [n for n, line in enumerate(lines) if line.startswith(key + '=')]
            self.assertEqual(len(matches), 1, key)
            lines[matches[0]] = key + '=' + shlex.quote(str(value))
        (pw,) = [n for n, line in enumerate(lines) if line.startswith('SSH_PASSWORD=')]
        lines[pw] = "SSH_PASSWORD='pw & for tests'"
        (rw,) = [n for n, line in enumerate(lines) if line.startswith('RESTART_WAIT=')]
        lines[rw] = 'RESTART_WAIT=0'                                     # the stand-in appreset "restarts" at once
        start = lines.index('supported_table() {') + 2                   # after "cat <<'EOF'"
        end = lines.index('EOF', start)
        lines[start:end] = TABLE
        self.script = r / 'carplay-advanced.sh'
        self.script.write_text('\n'.join(lines) + '\n')
        self.bin = r / 'stubs'
        self.bin.mkdir(exist_ok=True)
        # libcpprobe.so's line, as /bin/cat with it preloaded prints it on the head unit (TEST_PROBE; unset = no answer)
        self.stub('probe-host', 'case "$LD_PRELOAD" in *libcpprobe.so) [ -n "${TEST_PROBE:-}" ] && echo "$TEST_PROBE" ;; esac\nexit 0')
        self.calls_file = r / "calls"
        self.env = dict(os.environ, PATH=str(self.bin) + os.pathsep + os.environ['PATH'], TEST_CALLS=str(self.calls_file),
                        TEST_ROOT=str(r), TEST_SHELL=self.SHELL)
        self.stub('uname', 'if [ "$1" = -s ]; then echo "${TEST_SYSNAME:-QNX}"; else echo "${TEST_NODE:-hu-omap}"; fi')
        self.stub('mount', 'echo "mount $*" >> "$TEST_CALLS"\n'
                  '[ "${TEST_MOUNT_RC:-0}" = 0 ] || exit 1\n'
                  'chmod u+w "$TEST_ROOT/sysbin"')
        self.stub('df', 'if [ "$1" = -k ]; then echo "Filesystem 1024-blocks Used Available Capacity Mounted on"; '
                  'echo "/dev/hd0t177 100000 1000 ${TEST_DF_AVAIL:-500000} 1% /var"; '
                  'else echo "Filesystem 512-blocks Used Available Capacity Mounted on"; '
                  'echo "/dev/hd0t178 100 10 90 10% $TEST_ROOT/fs"; fi')
        self.stub('sync', 'echo sync >> "$TEST_CALLS"; exit "${TEST_SYNC_RC:-0}"')
        self.stub('nc', 'echo "nc $*" >> "$TEST_CALLS"; exit "${TEST_NC_RC:-0}"')                # the reachability probe
        self.stub('OnOffDSICommander', 'echo "appreset $*" >> "$TEST_CALLS"; sleep "${TEST_HMI_SLEEP:-0}"; exit "${TEST_HMI_RC:-0}"')
        self.stub('on', 'echo on >> "$TEST_CALLS"\n'
                  '[ "$1" = -f ] && { [ "$2" = "$TEST_ROOT/net/hu-omap" ] || [ "$2" = hu-omap ]; } || exit 90\n'
                  'shift 2; prog=$1; shift\n'        # -f node <program>
                  'TEST_NODE=${TEST_FORWARD_NODE:-hu-omap}; export TEST_NODE\n'
                  'case "$prog" in */sh|*/ksh) exec "$TEST_SHELL" "$@" ;; *) exec "$prog" "$@" ;; esac')
        # ssh: the master connection (-fN) and its exit (-O) only succeed; a command runs locally as on the head unit
        self.stub('ssh', 'cmd=; seen=0\n'
                  'while [ "$#" -gt 0 ]; do case "$1" in\n'
                  '  -o|-p) shift 2 ;;\n'
                  '  -fN) echo ssh-master >> "$TEST_CALLS"\n'
                  '       if [ "$SSH_ASKPASS_REQUIRE" = force ]; then echo "askpass:$("$SSH_ASKPASS" Password:)" >> "$TEST_CALLS"; fi\n'
                  '       exit "${TEST_SSH_RC:-0}" ;;\n'
                  '  -O) exit 0 ;;\n'
                  '  *) if [ "$seen" = 0 ]; then echo "ssh-host $1" >> "$TEST_CALLS"; seen=1; else cmd=$1; fi; shift ;;\n'
                  'esac; done\n'
                  'cmd=$(printf "%s" "$cmd" | sed "s#/bin/ksh#$TEST_SHELL#g; s#/bin/sh #$TEST_SHELL #g; s#/bin/cat#cat#g")\n'
                  'TEST_SYSNAME=QNX; TEST_NODE=${TEST_LAND:-hu-jacinto}; export TEST_SYSNAME TEST_NODE\n'
                  '[ -z "${TEST_CMDS:-}" ] || printf "%s\\n" "$cmd" >> "$TEST_CMDS"\n'
                  'case "$cmd" in *"carplay-advanced.sh restart"*) [ -z "${TEST_RESTART_SILENT:-}" ] || exec sleep 30 ;; esac\n'
                  'exec sh -c "$cmd"')
        self.stub('pidin', 'if [ "$1" = -p ] && [ "$3" = mem ]; then\n'
                  '  [ -f "$TEST_ROOT/mem-$2" ] && cat "$TEST_ROOT/mem-$2"; exit 0\n'
                  'fi\n'
                  'if [ "$1" = -p ]; then\n'
                  '  echo "pid euid"; echo "$2 ${TEST_EUID:-0}"; exit 0\n'
                  'fi\n'
                  'echo "pid Arguments"\n'
                  'if [ -f "$TEST_ROOT/processes" ]; then cat "$TEST_ROOT/processes"; fi')
        self.pl = self.payload()

    def stub(self, name, body):
        path = self.bin / name
        path.write_text('#!/bin/sh\n' + body + '\n')
        path.chmod(0o755)

    def payload(self, tag=b'new'):
        """The plugin files in plugin/ next to the script (the folder a computer uploads, and --payload on the head unit)."""
        dest = self.root / 'plugin'
        if dest.exists():
            shutil.rmtree(dest)
        dest.mkdir()
        for lib in LIBS:
            (dest / lib).write_bytes(elf(tag + lib.encode()))
        (dest / 'clusterhud.version').write_text(self.svc_version + '\n')
        (dest / 'settings.json').write_text('{"format": 1, "pages": []}\n')
        (dest / 'CarPlayMenu.manifest').write_text('<plugin>\n\t<name>CarPlayMenu</name>\n</plugin>\n')
        (dest / 'CarPlayMenu.xml').write_text('<pluginApps><pluginApp applicationType="Radio"/></pluginApps>\n')
        with zipfile.ZipFile(dest / 'CarPlayMenu_ALL_Texts.zip', 'w') as z:
            z.writestr('db', b'texts')
        with zipfile.ZipFile(dest / 'CarPlayMenu_ALL_Images.zip', 'w') as z:
            z.writestr('56001.png', b'image')
        # boot.sh: records that it ran, and links like the real one for the switches that are on. The real boot.sh uses QNX "ln -sP"
        # (a path-manager link that overrides the original file in place); the host has no path-manager, so "ln -sf" stands in for it.
        (dest / 'boot.sh').write_text('#!/bin/ksh\necho "boot %s" >> "$TEST_CALLS"\n'
                                      'D=%s\n[ -f $D/hud_guidance ] && ln -sf $D/mm-ipod %s\nexit 0\n'
                                      % (tag.decode(), self.p['SETTINGS'], self.p['MMIPOD']))
        (dest / 'restart.sh').write_text('#!/bin/ksh\nexit 0\n')
        return dest

    def run_script(self, *args, rc=0, **env):
        e = dict(self.env, **{k: str(v) for k, v in env.items()})
        if args and args[0] == 'install' and '--payload' not in args and 'TEST_SYSNAME' not in env:
            args += ('--payload', str(self.pl))                 # on the head unit: the files are given
        if args and args[0] == 'install' and '--hmi' not in args and 'TEST_SYSNAME' not in env:
            args += ('--hmi', 'TEST_006')                       # ... and the software the computer found by hash
        cmd = [self.SHELL, str(self.script)]
        if getattr(self, 'EXE', False) and env.get('TEST_SYSNAME') == 'Linux':
            # the computer side through carplay-advanced.exe (built for this computer): its own shell, tools and ssh client;
            # only the stand-ins for ssh and nc (the head unit, the reachability probe) are the test's own programs
            cmd = [exe_path()]
            e.update(CPA_SCRIPT=str(self.script), CPA_HOST_CMDS='ssh nc')
        res = subprocess.run(cmd + list(args), env=e, capture_output=True, timeout=60)
        out = res.stdout.decode() + res.stderr.decode()
        if rc is not None:
            self.assertEqual(res.returncode, rc, out)
        return out

    def calls(self):
        return self.calls_file.read_text().splitlines() if self.calls_file.exists() else []

    def backups(self, action=None):
        # <date>-<time>-<pid>-<action>, in the order they were made: the pid as a number (two runs in one second whose pids cross a
        # digit boundary, 9864 then 10012, sorted the wrong way round as text)
        def key(d):
            f = d.name.split('-')
            return (f[0], f[1], int(f[2])) if len(f) >= 4 and f[2].isdigit() else (d.name, '', 0)
        b = self.p['BACKUPS']
        return sorted((d for d in b.iterdir() if d.name != 'originals' and (action is None or d.name.endswith('-' + action))),
                      key=key) if b.exists() else []

    def assert_plugin(self, tag=b'new'):
        src = self.pl
        for f in FILES:
            want = 'librghook-chs.so' if f == 'librghook.so' else f           # the default sender is clusterhud's client
            self.assertEqual((self.p['PLUGIN'] / f).read_bytes(), (src / want).read_bytes(), f)

    def hooked(self):
        return self.p['START_SCREEN'].read_bytes().count(MARK)


class InstallTest(Base):
    def test_refuses_non_root(self):
        out = self.run_script('install', rc=1, TEST_EUID=501)
        self.assertIn('Root SSH access could not be verified', out)

    def test_install_on_the_unit_needs_the_hash_check(self):
        out = self.run_script('install', '--hmi', '', rc=1)
        self.assertIn('needs a computer', out)
        self.assertIn("Unknown software 'ID5_1903'", self.run_script('install', '--hmi', 'ID5_1903', rc=1))
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        self.assertIn('supported software TEST_006', self.run_script('install', '--dry-run'))

    def test_refuses_symlinked_start_screen(self):
        real = self.root / 'elsewhere.sh'
        real.write_bytes(START_SCREEN)
        self.p['START_SCREEN'].unlink()
        self.p['START_SCREEN'].symlink_to(real)
        self.assertIn('it is a link', self.run_script('install', rc=1))

    def test_refuses_two_hook_lines(self):
        self.p['START_SCREEN'].write_bytes(START_SCREEN + b'x # ' + MARK + b'\ny # ' + MARK + b'\n')
        self.assertIn('2 boot-hook lines', self.run_script('install', rc=1))

    def test_refuses_bad_library(self):
        (self.pl / 'librghook.so').write_bytes(elf(machine=3))        # x86
        out = self.run_script('install', rc=1)
        self.assertIn('Not an ARM shared library', out)
        self.assertFalse(self.p['BACKUPS'].exists())
        self.assertEqual(list(self.pl.glob('check-*')), [])

    def test_refuses_bad_script_in_payload(self):
        (self.pl / 'boot.sh').write_text('if [ x ]; then\n')
        self.assertIn('boot.sh does not parse', self.run_script('install', rc=1))

    def test_install_hud_only_on_id6(self):
        # iDrive 6, turn-by-turn only: the menu plugin and HMI patches are skipped; only the mm-ipod route-guidance wrapper is built.
        out = self.run_script('install', '--kind', 'id6', '--mode', 'hud')
        self.assertIn('SUCCESS: install completed', out)
        self.assertIn('no reboot', out.lower())
        # the plugin dir: librghook, boot.sh and the one plugin (1.6.0: the same as the full install's), with the hud_only marker
        self.assertTrue((self.p['PLUGIN'] / 'librghook.so').exists())
        self.assertTrue((self.p['PLUGIN'] / 'boot.sh').exists())
        self.assertTrue((self.p['PLUGIN'] / 'CarPlayMenu.manifest').exists())
        self.assertEqual((self.p['PLUGIN'] / 'libCarPlayMenu.so').read_bytes(), elf(b'newlibCarPlayMenu.so'))
        self.assertEqual((self.p['PLUGIN'] / 'CarPlayMenu.xml').read_text(), (self.root / 'plugin' / 'CarPlayMenu.xml').read_text())
        self.assertFalse((self.p['PLUGIN'] / 'libCarPlayMenu-hud.so').exists())
        # 1.6.0: the HUD picture rows' Connectivity hook and player are there, but nothing wraps Connectivity until the menu does
        self.assertTrue((self.p['PLUGIN'] / 'libcppinch.so').exists())
        self.assertTrue((self.p['PLUGIN'] / 'libcppip.so').exists())
        self.assertFalse((self.p['SETTINGS'] / 'Connectivity').exists())
        # ... and the original Connectivity is kept, so an uninstall can always go back to it (1.6.0)
        self.assertEqual((self.p['BACKUPS'] / 'originals/Connectivity').read_bytes(), self.p['CONNECTIVITY'].read_bytes())
        self.assertTrue((self.p['PLUGIN'] / 'hud_only').exists())
        # 1.5.0 (issue #29): Restart to apply in the HUD-only menu (restart.sh), and the marker that lets its touchpad rows write
        # Connectivity's carplay.ini copy (iDrive 6 only)
        self.assertTrue((self.p['PLUGIN'] / 'restart.sh').exists())
        self.assertEqual((self.p['SETTINGS'] / 'idrive6').read_text(), '1\n')
        # the route-guidance wrapper: a copy of the original mm-ipod, the wrapper script and the switch
        self.assertEqual((self.p['SETTINGS'] / 'bin' / 'mm-ipod').read_bytes(), elf(b'mm-ipod', etype=2))
        wrap = (self.p['SETTINGS'] / 'mm-ipod').read_text()
        self.assertIn('librghook.so', wrap)
        self.assertIn('exec', wrap)
        self.assertTrue((self.p['SETTINGS'] / 'hud_guidance').exists())
        # boot hook added and the relink made mm-ipod a link to the wrapper
        self.assertEqual(self.hooked(), 1)
        self.assertTrue(self.p['MMIPOD'].is_symlink())

    def test_install_hud_only_on_id5_has_no_idrive6_marker(self):
        # the HUD-only menu's touchpad needs iDrive 6's own touchpad handling: on iDrive 5 the marker is not written
        out = self.run_script('install', '--kind', 'id5', '--mode', 'hud')
        self.assertIn('SUCCESS: install completed', out)
        self.assertFalse((self.p['SETTINGS'] / 'idrive6').exists())

    def test_full_install_over_hud_only_drops_the_marker(self):
        # 1.6.0: one plugin for both modes; only hud_only tells it to patch nothing, so a full install must not keep it
        self.run_script('install', '--kind', 'id5', '--mode', 'hud')
        self.assertTrue((self.p['PLUGIN'] / 'hud_only').exists())
        out = self.run_script('install', '--kind', 'id5', '--mode', 'full')
        self.assertIn('SUCCESS: install completed', out)
        self.assertFalse((self.p['PLUGIN'] / 'hud_only').exists())
        self.assertEqual((self.p['PLUGIN'] / 'libCarPlayMenu.so').read_bytes(), elf(b'newlibCarPlayMenu.so'))

    def test_hud_update_leaves_no_empty_file_and_keeps_the_hud_settings(self):
        # CarPlay Advanced Installer app 1.6.4, 2026-11-19: a turn-by-turn update over 1.3.1 completed, then the app stopped copying
        # the backup to the phone at "Backup read failed: <backup>/settings/hud_guidance": the empty switch file the installer up to
        # 1.3.2 wrote, in the earlier settings folder the update moves into the backup. 1.3.3 writes the switch as "1" (as the menu
        # does) and fills an empty one first; and a turn-by-turn update keeps the menu's HUD settings, as the plan line said it would
        self.run_script('install', '--kind', 'id6', '--mode', 'hud')
        s = self.p['SETTINGS']
        self.assertEqual((s / 'hud_guidance').read_text(), '1\n')
        (s / 'hud_guidance').write_bytes(b'')                          # as 1.3.2 left it
        kept = {'hud_fill': '1', 'hud_colour': '2\n', 'hud_debug': '1', 'debug_log': '1', 'hud_handles': '1 2 3 4 5 6\n',
                'kombi_road_max': '16\n', 'kombi_road_ruler': '1',                    # 1.3.5: the KOMBI street's width too
                'remap_touchpad': '1', 'touchpad_mm': '175', 'hud_texts_seen': '12 16 13\n',  # 1.5.0: iDrive 6 touchpad, #28
                'hud_video': '277 160 0 0 0 438 0 1 40 1\n', 'hud_black': '1', 'alt_screen': '640 368 2 1 2 16 1 300 10\n',
                'alt_screen_url': 'maps:/car/instrumentcluster/instructioncard\n', 'alt_view2': '248 116 158 0\n'}  # 1.6.0: the HUD picture
        for n, v in kept.items():
            (s / n).write_text(v)
        (s / 'fullscreen').write_text('1')                              # a full install's switch: not part of a turn-by-turn one
        before = set(self.p['BACKUPS'].glob('*'))
        out = self.run_script('install', '--kind', 'id6', '--mode', 'hud')
        self.assertIn('SUCCESS: install completed', out)
        self.assertIn('hud_guidance was empty', out)
        self.assertIn('HUD settings kept', out)
        new = [b for b in self.p['BACKUPS'].glob('*') if b not in before and b.is_dir()]
        self.assertEqual(len(new), 1)
        empty = [str(f) for f in new[0].rglob('*') if f.is_file() and f.stat().st_size == 0]
        self.assertEqual(empty, [])                                     # the phone app copies every file of it
        self.assertEqual((new[0] / 'settings' / 'hud_guidance').read_text(), '1\n')
        self.assertEqual((s / 'hud_guidance').read_text(), '1\n')
        for n, v in kept.items():
            self.assertEqual((s / n).read_text(), v, n)
        self.assertFalse((s / 'fullscreen').exists())
        self.assertEqual((new[0] / 'settings' / 'fullscreen').read_text(), '1')

    def test_full_update_and_uninstall_leave_no_empty_file(self):
        # the same empty hud_guidance in a full install's settings: copied to <backup>/settings-copy by an update, moved to
        # <backup>/settings by an uninstall; the phone app copies both backups
        self.run_script('install')
        self.p['SETTINGS'].mkdir(parents=True, exist_ok=True)
        (self.p['SETTINGS'] / 'fullscreen').write_text('1')
        for args in (('install',), ('uninstall',)):
            (self.p['SETTINGS'] / 'hud_guidance').write_bytes(b'')
            before = set(self.p['BACKUPS'].glob('*'))
            out = self.run_script(*args)
            new = [b for b in self.p['BACKUPS'].glob('*') if b not in before and b.is_dir()]
            self.assertEqual(len(new), 1, out)
            self.assertEqual([str(f) for f in new[0].rglob('*') if f.is_file() and f.stat().st_size == 0], [], args)
            self.assertIn('hud_guidance was empty', out)

    def test_install_hud_through_a_linked_rw(self):
        # iDrive 5 (HMI 1803): /var/opt/hmi/data/rw is a link to the disk folder, and a first install has no Plugins/ there. QNX
        # mkdir -p fails with "File exists" when its last path is a link to an existing folder (checked in IDEmu); the stand-in does so.
        rw = self.p['SETTINGS'].parent
        disk = rw.parent / 'ID5'
        rw.rename(disk)
        shutil.rmtree(disk / 'Plugins')
        rw.symlink_to(disk)
        self.stub('mkdir', 'if [ "$1" = -p ]; then for a; do last=$a; done\n'
                  '  if [ -L "$last" ]; then echo "mkdir: $last: File exists" >&2; exit 1; fi\n'
                  'fi\nexec /bin/mkdir "$@"')
        out = self.run_script('install', '--kind', 'id5', '--mode', 'hud')
        self.assertIn('SUCCESS: install completed', out)
        self.assertNotIn('File exists', out)
        self.assertTrue(rw.is_symlink())
        self.assertTrue((disk / 'Plugins/CarPlayMenu/librghook.so').exists())
        self.assertTrue((disk / 'carplaymenu/mm-ipod').exists())
        self.assertTrue(self.p['MMIPOD'].is_symlink())

    def test_scanned_needs_a_build_tab_for_this_hmi(self):
        out = self.run_script('install', '--hmi', 'scanned', rc=1)
        self.assertIn('--hmi scanned needs', out)
        (self.pl / 'build.tab').write_text('hmi another build\ntouchFn 1\n')
        self.assertIn('build.tab is for another HMI build', self.run_script('install', '--hmi', 'scanned', rc=1))
        self.assertFalse(self.p['PLUGIN'].exists())
        tab = 'hmi %s\ntouchFn 43c02c\n' % HMI_VERSION.decode()
        (self.pl / 'build.tab').write_text(tab)
        out = self.run_script('install', '--hmi', 'scanned')
        self.assertIn('SUCCESS: install completed', out)
        self.assertEqual((self.p['PLUGIN'] / 'build.tab').read_text(), tab)
        out = self.run_script('install')                                               # a known build again: no build.tab
        self.assertFalse((self.p['PLUGIN'] / 'build.tab').exists())

    def test_full_stack_on_id6_needs_no_hash(self):
        # the full plugin can still be forced on iDrive 6 (the plugin self-detects; no hash is required there).
        out = self.run_script('install', '--kind', 'id6', '--mode', 'full', '--hmi', '')
        self.assertIn('SUCCESS: install completed', out)
        self.assertTrue((self.p['PLUGIN'] / 'libCarPlayMenu.so').exists())
        self.assertTrue((self.p['PLUGIN'] / 'CarPlayMenu.manifest').exists())

    def test_install_needs_payload(self):
        self.assertIn('install needs the plugin files', self.run_script('install', '--payload', '', rc=1))
        (self.pl / 'restart.sh').unlink()
        self.assertIn('No complete plugin', self.run_script('install', rc=1))
        self.assertFalse(self.p['BACKUPS'].exists())

    def test_host_is_for_computers(self):
        self.assertIn('--host is for runs from a computer', self.run_script('status', '--host', 'root@x', rc=1))

    def test_refuses_without_space(self):
        out = self.run_script('install', rc=1, TEST_DF_AVAIL=100)
        self.assertIn('Not enough free space', out)
        self.assertFalse(self.p['BACKUPS'].exists())

    def test_refuses_stale_lock(self):
        self.p['LOCK'].mkdir()
        self.assertIn('stale lock', self.run_script('install', rc=1))
        self.assertTrue(self.p['LOCK'].exists())

    def test_dry_run_changes_nothing(self):
        out = self.run_script('install', '--dry-run')
        self.assertIn('DRY RUN: all checks passed', out)
        self.assertIn('add the boot-hook line', out)
        self.assertFalse(self.p['BACKUPS'].exists())
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertFalse(self.p['LOCK'].exists())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        self.assertEqual(self.calls(), [])

    def test_fresh_install(self):
        out = self.run_script('install')
        self.assertIn('SUCCESS: install completed', out)
        self.assert_plugin()
        ss = self.p['START_SCREEN'].read_bytes().split(b'\n')
        self.assertEqual(ss[0], b'#!/bin/sh ')
        self.assertIn(MARK, ss[1])
        self.assertIn(str(self.p['PLUGIN']).encode() + b'/boot.sh', ss[1])
        self.assertEqual(b'\n'.join(ss[:1] + ss[2:]), START_SCREEN)
        orig = self.p['BACKUPS'] / 'originals'
        self.assertEqual((orig / 'start_screen.sh').read_bytes(), START_SCREEN)
        self.assertEqual((orig / 'Spec_State_Merged.pbw').read_bytes(), self.p['LAYOUT'].read_bytes())
        self.assertEqual((orig / 'Spec_State_Merged-common.pbw').read_bytes(), self.p['LAYOUT_COMMON_ID5'].read_bytes())
        self.assertEqual((orig / 'mm-ipod').read_bytes(), self.p['MMIPOD'].read_bytes())
        self.assertEqual((orig / 'Connectivity').read_bytes(), self.p['CONNECTIVITY'].read_bytes())
        self.assertEqual((orig / 'carplay.ini').read_bytes(), self.p['CARPLAY_INI'].read_bytes())
        (b,) = self.backups('install')
        self.assertTrue((b / 'COMMITTED').exists())
        self.assertEqual((b / 'start_screen.sh').read_bytes(), START_SCREEN)
        self.assertFalse((b / 'plugin').exists())
        self.assertIn('boot new', self.calls())
        self.assertFalse(self.p['LOCK'].exists())
        self.assertNotIn('mount', ' '.join(self.calls()))                           # the directory was writable
        self.assertNotIn('appreset', ' '.join(self.calls()))

    def test_remounts_read_only_system(self):
        (self.root / 'sysbin').chmod(0o555)
        self.addCleanup((self.root / 'sysbin').chmod, 0o755)
        self.run_script('install')
        self.assertIn('mount -o remount rw %s' % (self.root / 'fs'), self.calls())
        self.assertEqual(self.hooked(), 1)
        self.assertEqual(list((self.root / 'sysbin').glob('.start_screen*')), [])

    def test_read_only_system_and_failed_remount(self):
        (self.root / 'sysbin').chmod(0o555)
        self.addCleanup((self.root / 'sysbin').chmod, 0o755)
        old = self.p['MMIPOD']
        out = self.run_script('install', rc=1, TEST_MOUNT_RC=1)
        self.assertIn('Cannot remount', out)
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        self.assertTrue(old.exists())

    def test_update_keeps_settings_and_backs_up_old_plugin(self):
        self.run_script('install')
        settings = self.p['SETTINGS']
        settings.mkdir(exist_ok=True)
        (settings / 'fullscreen').write_text('1')
        (settings / 'hud_guidance').write_text('1')
        (settings / 'mm-ipod').write_text('#!/bin/ksh\nexec wrapper\n')
        (settings / 'bin').mkdir()
        (settings / 'bin/mm-ipod').write_bytes(self.p['MMIPOD'].read_bytes())
        old_plugin = {f: (self.p['PLUGIN'] / f).read_bytes() for f in FILES}
        self.pl = self.payload(tag=b'v2')
        self.run_script('install')
        self.assert_plugin()
        b = self.backups('install')[-1]
        for f in FILES:
            self.assertEqual((b / 'plugin' / f).read_bytes(), old_plugin[f], f)
        self.assertEqual((settings / 'fullscreen').read_text(), '1')                 # switches stay in place
        self.assertEqual((b / 'settings-copy/hud_guidance').read_text(), '1')
        self.assertFalse((b / 'settings-copy/bin').exists())
        self.assertEqual(self.hooked(), 1)                                            # not added twice
        self.assertIn('boot v2', self.calls())                                        # the new boot.sh relinked

    def test_existing_link_is_removed_to_reach_original_then_relinked(self):
        settings = self.p['SETTINGS']
        settings.mkdir(exist_ok=True)
        (settings / 'hud_guidance').write_text('1')
        (settings / 'mm-ipod').write_text('#!/bin/ksh\nexec wrapper\n')
        real = self.p['MMIPOD'].read_bytes()
        self.p['MMIPOD'].unlink()
        self.p['MMIPOD'].symlink_to(settings / 'mm-ipod')
        out = self.run_script('install')
        self.assertIn('Removed the earlier link', out)
        b = self.backups('install')[-1]
        self.assertIn(str(self.p['MMIPOD']), (b / 'unlinked').read_text())
        self.assertTrue(self.p['MMIPOD'].is_symlink())                                # made again by boot.sh
        self.assertNotEqual(real, b'')

    def test_firmware_change_after_first_backup_is_kept_too(self):
        self.run_script('install')
        self.p['CONNECTIVITY'].write_bytes(elf(b'updated Connectivity', etype=2))
        out = self.run_script('install')
        self.assertIn('differs from the kept original', out)
        b = self.backups('install')[-1]
        self.assertEqual((b / 'system/Connectivity').read_bytes(), self.p['CONNECTIVITY'].read_bytes())
        self.assertNotEqual((self.p['BACKUPS'] / 'originals/Connectivity').read_bytes(), self.p['CONNECTIVITY'].read_bytes())

    def test_hook_from_hook_tool_is_recognised(self):
        line = b'[ -f x/boot.sh ] && ksh x/boot.sh > /dev/null 2>&1   # ' + MARK + b' (tools/car/carplaymenu_hook.sh)'
        lines = START_SCREEN.split(b'\n')
        self.p['START_SCREEN'].write_bytes(b'\n'.join(lines[:1] + [line] + lines[1:]))
        out = self.run_script('install')
        self.assertIn('already had the hook', out)
        self.assertIn('replace the older boot-hook line', out)       # it only tried /var, which does not exist yet at boot
        self.assertEqual(self.hooked(), 1)
        ss = self.p['START_SCREEN'].read_bytes().split(b'\n')
        self.assertIn(b'CPM_BOOT=/fs/sda1/opt/hmi/data/ID5/Plugins/CarPlayMenu/boot.sh', ss[1])
        self.assertEqual(b'\n'.join(ss[:1] + ss[2:]), START_SCREEN)
        self.assertEqual((self.p['BACKUPS'] / 'originals/start_screen.sh').read_bytes(), START_SCREEN)
        self.assertNotIn('replace the older', self.run_script('install'))   # current line: left as it is

    def test_hook_line_runs_boot_sh(self):
        self.run_script('install')
        line = self.p['START_SCREEN'].read_bytes().split(b'\n')[1].decode()
        (self.p['PLUGIN'] / 'boot.sh').write_text('echo ran > %s\n' % (self.root / 'ran'))
        subprocess.run(['/bin/sh', '-c', line.replace('/bin/ksh', 'sh')], check=True)   # /fs/sda1 is absent here: the /var copy runs
        self.assertEqual((self.root / 'ran').read_text(), 'ran\n')

    def test_failure_after_switch_rolls_back(self):
        self.run_script('install')
        old_plugin = {f: (self.p['PLUGIN'] / f).read_bytes() for f in FILES}
        hooked = self.p['START_SCREEN'].read_bytes()
        self.p['START_SCREEN'].write_bytes(START_SCREEN)                              # as if someone removed the hook
        out = self.run_script('install', rc=1, TEST_SYNC_RC=1)
        self.assertIn('Previous files restored', out)
        for f in FILES:
            self.assertEqual((self.p['PLUGIN'] / f).read_bytes(), old_plugin[f], f)
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        b = self.backups('install')[-1]
        self.assertTrue((b / 'ROLLED_BACK').exists())
        self.assertFalse((b / 'COMMITTED').exists())
        self.assertFalse(self.p['LOCK'].exists())
        self.assertNotEqual(hooked, START_SCREEN)

    def test_fresh_install_failure_rolls_back_to_nothing(self):
        out = self.run_script('install', rc=1, TEST_SYNC_RC=1)
        self.assertIn('Previous files restored', out)
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)

    def test_restart_after_success(self):
        out = self.run_script('install', '--restart-hmi')
        self.assertIn('appreset', self.calls()[-1])
        self.assertIn('OnOffDSICommander appreset', out)
        self.assertFalse(self.p['LOCK'].exists())

    def test_restart_without_onoff_uses_plugin_reboot(self):
        (self.bin / 'OnOffDSICommander').unlink()                     # HMI ID5_1703-490 has none
        out = self.run_script('install', '--restart-hmi', rc=3)       # the host's cat ignores the preload: "did not happen"
        self.assertIn('libcpreboot.so', out)
        self.assertIn('reboot did not happen', out)
        self.assert_plugin()
        self.assertFalse(self.p['LOCK'].exists())

    def hud_probe_script(self):
        self.script.write_text(self.script.read_text().replace('HUD_PROBE_WAIT=8', 'HUD_PROBE_WAIT=1'))
        self.p['PLUGIN'].mkdir(parents=True, exist_ok=True)                           # an installed plugin
        self.p['SETTINGS'].mkdir(parents=True, exist_ok=True)

    def test_hud_probe_needs_the_plugin(self):
        self.assertIn('Nothing to ask: install the plugin', self.run_script('hud-probe', rc=1))

    def test_hud_probe_without_the_plugin_answering(self):
        self.hud_probe_script()
        self.p['SHMEM'].mkdir(parents=True, exist_ok=True)
        (self.p['SHMEM'] / 'carplaymenu.log').write_text('CarPlayMenu: HUD: HUDTerminal 82/00 at device 0101\n')
        out = self.run_script('hud-probe')
        self.assertIn('HUDTerminal 82/00 at device 0101', out)                   # what the plugin found at its start
        self.assertIn("did not take the test channel", out)
        self.assertIn('SUCCESS: hud-probe completed', out)
        self.assertFalse((self.p['SHMEM'] / 'carplaymenu-hudcmd').exists())
        self.assertFalse((self.p['SETTINGS'] / 'hud_debug').exists())              # put back as it was (off)

    def test_hud_probe_lists_surfaces_and_names(self):
        self.hud_probe_script()
        shm = self.p['SHMEM']
        shm.mkdir(parents=True, exist_ok=True)
        self.p['SETTINGS'].mkdir(parents=True, exist_ok=True)
        (self.p['SETTINGS'] / 'hud_debug').write_text('1\n')                      # was on: stays on
        log = shm / 'carplaymenu.log'
        log.write_text('CarPlayMenu: HUD: MOST client 3, device 2003\n')
        # a stand-in for the plugin: takes the batch and answers like the cluster would (F54 form for 5, 6WB form for 0x1f)
        fake = ('for i in $(seq 1 100); do if [ -f "$1/carplaymenu-hudcmd" ]; then rm -f "$1/carplaymenu-hudcmd"; {\n'
                'echo "CarPlayMenu: HUD in   0101>2003 fkt c04 op d len 6: 00 05 00 78 00 48"\n'
                'echo "CarPlayMenu: HUD in   0101>2003 fkt c04 op d len 6: 00 18 00 00 00 00"\n'
                'echo "CarPlayMenu: HUD in   0101>2003 fkt c04 op d len 7: 00 1f 01 00 dd 00 9e"\n'
                'echo "CarPlayMenu: HUD seen 0101>201f fkt 22b op d len 7: 00 01 00 05 01 00 04"\n'
                '} >> "$1/carplaymenu.log"; exit 0; fi; sleep 0.2; done\n')
        (self.root / 'fake.sh').write_text(fake)
        bg = subprocess.Popen(['/bin/sh', str(self.root / 'fake.sh'), str(shm)])
        self.addCleanup(bg.kill)
        out = self.run_script('hud-probe')
        self.assertIn('0x0005: 120 x 72 (F54 form)', out)
        self.assertIn('0x001f: 221 x 158 (6WB form)', out)
        self.assertNotIn('0x0018', out)                                               # 0 x 0: no such surface
        self.assertIn('fkt 22b op d len 7: 00 01 00 05 01 00 04', out)
        self.assertTrue((self.p['SETTINGS'] / 'hud_debug').exists())

    def test_hud_probe_step_draws_a_test_picture(self):
        self.hud_probe_script()
        shm = self.p['SHMEM']
        shm.mkdir(parents=True, exist_ok=True)
        got = self.root / 'batch.txt'
        fake = ('for i in $(seq 1 50); do if [ -f "$1/carplaymenu-hudcmd" ]; then mv "$1/carplaymenu-hudcmd" "$2"; exit 0; fi; '
                'sleep 0.1; done\n')
        (self.root / 'fake.sh').write_text(fake)
        bg = subprocess.Popen(['/bin/sh', str(self.root / 'fake.sh'), str(shm), str(got)])
        self.addCleanup(bg.kill)
        out = self.run_script('hud-probe', '--probe-step', '6wb-hud:draw')
        self.assertIn('PROBE-STEP 6wb-hud:draw taken', out)
        lines = got.read_text().split()
        self.assertEqual(lines[0], '@2')                                              # to the HUD terminal 82/02
        self.assertIn('001701', ' '.join(lines))                                      # 6WB: the area 0x17 shown
        bg.wait(5)
        out = self.run_script('hud-probe', '--probe-step', 'mini:clear', rc=1)        # nobody takes it now
        self.assertIn('PROBE-STEP mini:clear not taken', out)
        self.assertFalse((shm / 'carplaymenu-hudcmd').exists())
        self.assertIn('Unknown test picture', self.run_script('hud-probe', '--probe-step', 'x:draw', rc=1))

    def test_restart_finds_onoff_outside_the_path(self):
        # on the car the SSH shell's PATH has no /opt/core/bin: the installer looks there itself (ONOFF_BINS)
        (self.bin / 'OnOffDSICommander').rename(self.root / 'OnOffDSICommander')
        self.script.write_text(self.script.read_text().replace(
            "ONOFF_BINS='/opt/core/bin/OnOffDSICommander /opt/car/bin/OnOffDSICommander'",
            "ONOFF_BINS='/nonexistent/OnOffDSICommander %s'" % (self.root / 'OnOffDSICommander')))
        out = self.run_script('restart')
        self.assertIn('Restarting the head unit (%s appreset)' % (self.root / 'OnOffDSICommander'), out)
        self.assertIn('appreset appreset', self.calls())

    def test_restart_with_onoff_on_jacinto(self):
        # HMI 1703: only hu-jacinto has it (/opt/car/bin); hu-omap runs it there with on -f hu-jacinto
        (self.bin / 'OnOffDSICommander').unlink()
        j = self.root / 'net/hu-jacinto/opt/car/bin/OnOffDSICommander'
        j.parent.mkdir(parents=True)
        j.write_text('#!/bin/sh\necho "jacinto appreset $*" >> "$TEST_CALLS"\n')
        j.chmod(0o755)
        self.script.write_text(self.script.read_text().replace('ONOFF_JACINTO=/net/hu-jacinto/', 'ONOFF_JACINTO=%s/net/hu-jacinto/' % self.root))
        self.stub('on', 'echo "on $*" >> "$TEST_CALLS"\n'
                  '[ "$1" = -f ] && [ "$2" = hu-jacinto ] || exit 90\nshift 2; prog=$1; shift\n'
                  'exec "$TEST_ROOT/net/hu-jacinto$prog" "$@"')
        out = self.run_script('restart')
        self.assertIn('Restarting the head unit (on -f hu-jacinto /opt/car/bin/OnOffDSICommander appreset)', out)
        self.assertIn('jacinto appreset appreset', self.calls())

    def test_restart_falls_back_to_libcpreboot(self):
        self.run_script('install')
        out = self.run_script('restart', rc=3, TEST_HMI_RC=1)                         # appreset fails: libcpreboot.so next
        self.assertIn('appreset did not restart the head unit (on some builds it cannot load its own libraries); restarting with', out)
        self.assertIn('reboot did not happen', out)
        # appreset returns 0 but the unit is still up after RESTART_WAIT: libcpreboot.so too
        self.script.write_text(self.script.read_text().replace('RESTART_WAIT=0', 'RESTART_WAIT=1'))
        out = self.run_script('restart', rc=3)
        self.assertIn('appreset did not restart the head unit (on some builds it cannot load its own libraries); restarting with', out)

    def test_restart_action(self):
        self.assertIn('would be restarted', self.run_script('restart', '--dry-run'))
        self.assertNotIn('appreset', ' '.join(self.calls()))
        self.run_script('restart')
        self.assertIn('appreset', ' '.join(self.calls()))
        self.assertIn('goes with install, update, uninstall or safe-off', self.run_script('status', '--restart-hmi', rc=1))

    def test_here_documents_without_tmp(self):
        """A unit without /tmp: ksh would fail on the first here-document ("can't create temporary file"), so TMPDIR becomes
        /dev/shmem; an existing /tmp or a TMPDIR that is set is left alone."""
        self.stub('pidin', 'echo "tmpdir ${TMPDIR:-unset}" >> "$TEST_CALLS"\n'
                  'if [ "$1" = -p ]; then echo "pid euid"; echo "$2 ${TEST_EUID:-0}"; exit 0; fi\necho "pid Arguments"')
        self.p['SHMEM'].mkdir()
        env = {k: v for k, v in self.env.items() if k != 'TMPDIR'}
        res = subprocess.run([self.SHELL, str(self.script), 'status'], env=env, capture_output=True, timeout=60)
        self.assertEqual(res.returncode, 0, res.stdout + res.stderr)
        self.assertIn('tmpdir %s' % self.p['SHMEM'], self.calls())
        self.calls_file.unlink()
        self.p['SHELL_TMP'].mkdir()
        subprocess.run([self.SHELL, str(self.script), 'status'], env=env, capture_output=True, timeout=60, check=True)
        self.assertIn('tmpdir unset', self.calls())
        self.calls_file.unlink()
        self.run_script('status', TMPDIR='/somewhere')
        self.assertIn('tmpdir /somewhere', self.calls())

    def test_restart_failure_is_exit_3(self):
        self.run_script('install', '--restart-hmi', rc=3, TEST_HMI_RC=1)
        self.assert_plugin()

    def test_forwarded_from_jacinto(self):
        out = self.run_script('install', '--dry-run', TEST_NODE='hu-jacinto')
        self.assertIn('Entering hu-omap', out)
        self.assertIn('DRY RUN', out)
        self.assertEqual(self.calls()[0], 'on')

    def test_forwarding_loop_refused(self):
        out = self.run_script('install', TEST_NODE='hu-jacinto', TEST_FORWARD_NODE='hu-jacinto', rc=1)
        self.assertIn('forwarding loop', out)


class FromComputerTest(Base):
    """Runs on a computer: one SSH connection, upload to STAGE on hu-omap, the script runs itself there."""
    def computer(self, *args, rc=0, **env):
        return self.run_script(*args, rc=rc, TEST_SYSNAME='Linux', **env)

    def test_install_over_ssh(self):
        out = self.computer('install')
        self.assertIn('Uploaded plugin/', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assert_plugin()
        self.assertEqual(self.hooked(), 1)
        self.assertFalse(self.p['STAGE'].exists())                                    # upload removed
        calls = self.calls()
        self.assertEqual(calls[0], 'nc -z -G 4 169.254.199.99 22')                        # reachable first
        self.assertEqual(calls[1:4], ['ssh-master', 'askpass:pw & for tests', 'ssh-host root@169.254.199.99'])
        self.assertEqual(calls.count('ssh-master'), 1)                                # one login
        self.assertIn('on', calls)                                                    # sshd on hu-jacinto: on -f hu-omap
        (b,) = self.backups('install')                                                # the run's backup, copied to BACKUP/
        local = self.root / 'BACKUP'
        self.assertIn('Backup copied to BACKUP/%s' % b.name, out)
        self.assertTrue((local / b.name / 'installer-output.log').is_file())             # the head unit's full output
        for f in b.rglob('*'):
            if f.is_file():
                self.assertEqual((local / b.name / f.relative_to(b)).read_bytes(), f.read_bytes(), f)
        self.assertEqual((local / 'originals/Connectivity').read_bytes(), self.p['CONNECTIVITY'].read_bytes())
        self.assertEqual((local / 'originals/start_screen.sh').read_bytes(), START_SCREEN)
        self.assertNotIn('appreset', ' '.join(calls))

    def test_supported_by_hash(self):
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_1703_Release ID5_1703-490-1650ZD Build 139')
        self.p['HMI_BIN'].write_bytes(HMI_1703)
        out = self.computer('install')
        self.assertIn('Supported software: TEST_1703', out)
        self.assertIn('supported software TEST_1703, checked by hash', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)

    def test_plain_hmi_binary_when_there_is_no_zipped_one(self):
        self.p['HMI_BIN'].unlink()
        self.p['HMI_BIN_PLAIN'].write_bytes(HMI_006)
        self.assertIn('Supported software: TEST_006', self.computer('install', '--dry-run'))

    def test_unsupported_software_is_refused_with_an_issue_link(self):
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_1903_Release ID5_1903-999 Build 12')
        self.p['HMI_BIN'].write_bytes(b'HmiMain3D other')
        out = self.computer('install', rc=1)
        self.assertIn('not in the supported list', out)
        self.assertIn(sha(b'HmiMain3D other'), out)
        self.assertIn('Nothing was installed', out)
        self.assertFalse(self.p['STAGE'].exists())                                    # nothing uploaded
        self.assertFalse(self.p['PLUGIN'].exists())
        (link,) = [l.strip() for l in out.splitlines() if l.strip().startswith('https://github.com/')]
        url = urllib.parse.urlsplit(link)
        self.assertEqual(url.path, '/st1ng/nbtevo-carplay-advanced/issues/new')
        q = urllib.parse.parse_qs(url.query)
        self.assertEqual(q['title'], ['Support for HMI NBTevo_ID5_1903_Release ID5_1903-999 Build 12'])
        self.assertIn('HmiMain3D sha256: %s' % sha(b'HmiMain3D other'), q['body'][0].splitlines())
        self.assertIn('libconn_carplay.so sha256: %s' % sha(CONN), q['body'][0].splitlines())
        # status reports it too, but still runs
        out = self.computer('status')
        self.assertIn('not in the supported list', out)
        self.assertIn('Plugin: not installed', out)

    def unknown_scannable(self):
        version = b'NBTevo_ID5_1803_Release ID5_1803-510-1749I Build 66'
        self.p['HMI_VERSION_FILE'].write_bytes(version)
        elf, want = synth_hmi()
        self.p['HMI_BIN'].write_bytes(elf)
        return version.decode(), elf, want

    def issue_link(self, out):
        (link,) = [l.strip() for l in out.splitlines() if l.strip().startswith('https://github.com/')]
        return urllib.parse.parse_qs(urllib.parse.urlsplit(link).query)

    def test_unknown_build_is_scanned_and_installed_with_yes(self):
        version, elf, want = self.unknown_scannable()
        out = self.computer('install', '--yes')
        self.assertIn('This HMI build is not supported yet: ' + version, out)
        self.assertIn('Installing with the scanned addresses (--yes)', out)
        self.assertIn('not yet supported: addresses from the HMI scan', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        tab = (self.p['PLUGIN'] / 'build.tab').read_text().splitlines()
        self.assertEqual(tab[0], 'hmi ' + version)
        self.assertEqual(tab[1:], want)
        q = self.issue_link(out)
        self.assertEqual(q['title'], ['Scanned HMI ' + version])
        body = q['body'][0].splitlines()
        self.assertIn('HmiMain3D sha256: %s' % sha(elf), body)
        self.assertIn(want[0], body)                                                 # the addresses
        self.assertIn('scan sha256: %s' % sha(('\n'.join(l for l in want if not l.startswith('#')) + '\n').encode()), body)

    def test_unknown_build_scanned_needs_a_yes(self):
        self.unknown_scannable()
        out = self.computer('install', rc=1)                                           # no terminal, no --yes
        self.assertIn('This HMI build is not supported yet', out)
        self.assertIn('run again on a terminal (or with --yes)', out)
        self.assertFalse(self.p['STAGE'].exists())                                    # nothing uploaded
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.issue_link(out)['title'][0][:12], 'Scanned HMI ')
        out = self.computer('install', '--dry-run')                                    # a dry run needs no yes
        self.assertIn('DRY RUN', out)

    def test_known_build_runs_the_scan_check(self):
        # the made-up HmiMain3D of the tests is no ELF: the check cannot agree, which is a note only (the built-in table is used)
        out = self.computer('install')
        self.assertIn('Supported software: TEST_006', out)
        self.assertIn('The HMI scan does not agree with the built-in table for TEST_006', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assertFalse((self.p['PLUGIN'] / 'build.tab').exists())

    def test_hud_probe_from_the_computer_is_saved(self):
        self.script.write_text(self.script.read_text().replace('HUD_PROBE_WAIT=8', 'HUD_PROBE_WAIT=1'))
        self.p['PLUGIN'].mkdir(parents=True, exist_ok=True)
        self.p['SETTINGS'].mkdir(parents=True, exist_ok=True)
        self.p['SHMEM'].mkdir(parents=True, exist_ok=True)
        (self.p['SHMEM'] / 'carplaymenu.log').write_text('CarPlayMenu: HUD: registry: HUDTerminal 82/02 at device 0102\n')
        out = self.computer('hud-probe')
        self.assertIn('Asking the cluster and the HUD', out)
        self.assertIn('HUDTerminal 82/02 at device 0102', out)
        (saved,) = (self.root / 'BACKUP').glob('hud-probe-*.txt')
        self.assertIn('SUCCESS: hud-probe completed', saved.read_text())
        self.assertNotIn('Checking the head unit software', out)                      # no 60 MB read for a probe
        self.assertIn('Visual check skipped (no terminal)', out)
        self.assertFalse(self.p['STAGE'].exists())

    def test_mmipod_unknown_is_a_note(self):
        mm = sha(elf(b'mm-ipod', etype=2))
        out = self.computer('install')
        self.assertIn('mm-ipod is not one we know (sha256 %s)' % mm, out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)

    def test_mmipod_known(self):
        mm = sha(elf(b'mm-ipod', etype=2))
        s = self.script.read_text()
        start = s.index("mmipod_table() {\n    cat <<'EOF'\n") + len("mmipod_table() {\n    cat <<'EOF'\n")
        self.script.write_text(s[:start] + '%s  TEST_006 TEST_1703\n' % mm + s[start:])
        self.assertIn('mm-ipod is a known one (TEST_006, TEST_1703)', self.computer('install', '--dry-run'))

    def test_mmipod_hashed_from_the_kept_copy_when_linked(self):
        mm = sha(elf(b'mm-ipod', etype=2))
        self.computer('install', '--hud')
        self.assertTrue(self.p['MMIPOD'].is_symlink())                                # now the wrapper
        out = self.computer('status')
        self.assertIn('mm-ipod is not one we know (sha256 %s)' % mm, out)              # the original, not the wrapper script

    def test_unsupported_report_has_the_mmipod_hash(self):
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_1903_Release ID5_1903-999 Build 12')
        self.p['HMI_BIN'].write_bytes(b'HmiMain3D other')
        out = self.computer('install', rc=1)
        self.assertIn('mm-ipod sha256: %s' % sha(elf(b'mm-ipod', etype=2)), self.issue_link(out)['body'][0].splitlines())

    def test_missing_library_is_unsupported(self):
        self.p['CONN_LIB'].unlink()
        out = self.computer('install', rc=1)
        self.assertIn('libconn_carplay.so  missing', out)

    def test_hmi_option_refused_from_a_computer(self):
        self.assertIn('--hmi is for runs on the head unit', self.computer('install', '--hmi', 'TEST_006', rc=1))

    def test_login_with_the_password(self):
        self.computer('status')
        self.assertIn('askpass:pw & for tests', self.calls())                         # ssh got it from the helper

    def test_login_without_a_password(self):
        self.script.write_text(self.script.read_text().replace("SSH_PASSWORD='pw & for tests'", 'SSH_PASSWORD='))
        self.computer('status')
        self.assertIn('ssh-master', self.calls())
        self.assertFalse([c for c in self.calls() if c.startswith('askpass')])         # ssh asks itself

    def test_install_landing_on_omap(self):
        out = self.computer('install', '--host', 'root@10.0.0.2', TEST_LAND='hu-omap')
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assertNotIn('on', self.calls())
        self.assertIn('ssh-host root@10.0.0.2', self.calls())

    def test_dry_run_over_ssh(self):
        out = self.computer('install', '--dry-run')
        self.assertIn('DRY RUN', out)
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.hooked(), 0)
        self.assertFalse(self.p['STAGE'].exists())
        self.assertFalse((self.root / 'BACKUP').exists())

    def test_restart_after_the_backup_copy(self):
        out = self.computer('install', '--restart-hmi')
        self.assertIn('appreset', ' '.join(self.calls()))
        self.assertLess(out.index('Backup copied'), out.index('Restarting the head unit'))
        self.assertTrue(any((self.root / 'BACKUP').glob('*-install/COMMITTED')))

    def test_files_copied_here_before_the_upload(self):
        out = self.computer('install')
        self.assertLess(out.index('Copying the head unit files this run may change'), out.index('Uploading the plugin'))
        (pre,) = (self.root / 'BACKUP').glob('*-install-before')
        self.assertEqual((pre / ('system' + str(self.p['START_SCREEN']))).read_bytes(), START_SCREEN)   # as it was: no hook line
        self.assertEqual((pre / ('system' + str(self.p['MMIPOD']))).read_bytes(), elf(b'mm-ipod', etype=2))
        manifest = (pre / 'manifest.txt').read_text()
        self.assertIn('absent  %s' % self.p['PLUGIN'], manifest)                       # first install
        self.assertIn('Before', out)
        # the next run copies the installed plugin first; the plugin's own links are named, not copied
        self.computer('uninstall')
        self.computer('install', '--hud')
        out = self.computer('install')
        pre = sorted((self.root / 'BACKUP').glob('*-install-before'))[-1]
        manifest = (pre / 'manifest.txt').read_text()
        self.assertIn('folder  %s' % self.p['PLUGIN'], manifest)
        self.assertIn('link    %s' % self.p['MMIPOD'], manifest)
        self.assertTrue((pre / ('folders' + str(self.p['SETTINGS'])) / 'bin' / 'mm-ipod').is_file())   # its original

    def test_second_hud_install_on_top_of_one(self):
        # issue #9 (F25 X3, 1.2.4 in the car): a second --hud on top of one stopped at "mm-ipod is missing or already a link"; the
        # wrapper now gets the original kept by the first install
        original = self.p['MMIPOD'].read_bytes()
        self.computer('install', '--hud')
        self.assertTrue(self.p['MMIPOD'].is_symlink())
        out = self.computer('install', '--hud')
        self.assertNotIn('missing or already a link', out)
        self.assertIn('the wrapper gets the kept original', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assertTrue(self.p['MMIPOD'].is_symlink())
        self.assertEqual((self.p['SETTINGS'] / 'bin' / 'mm-ipod').read_bytes(), original)
        self.computer('uninstall')                                     # (on the car the original shows again once the link is gone)
        self.assertFalse(self.p['MMIPOD'].is_symlink())

    def test_failed_copy_stops_before_the_upload(self):
        (self.root / 'BACKUP').write_text('not a folder')
        out = self.computer('install', rc=1)
        self.assertIn('nothing was sent to the head unit or changed', out)
        self.assertFalse(self.p['STAGE'].exists())
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.hooked(), 0)

    def test_dry_run_copies_nothing(self):
        self.computer('install', '--dry-run')
        self.assertFalse(list((self.root / 'BACKUP').glob('*-before')))

    def test_restart_without_the_plugin_sends_libcpreboot(self):
        (self.bin / 'OnOffDSICommander').unlink()                      # and no plugin installed: the computer sends libcpreboot.so
        out = self.computer('restart', rc=3)                           # the host's cat ignores the preload: "did not happen"
        self.assertNotIn('Neither OnOffDSICommander nor libcpreboot.so', out)
        self.assertIn('libcpreboot.so', out)
        self.assertIn('reboot did not happen', out)

    def test_hud_install_offers_the_restart(self):
        out = self.computer('install', '--hud')
        self.assertIn('Install mode: hud (chosen)\n', out)                             # issue #27: was "hud (chosen)hud"
        self.assertIn('A restart of the head unit is needed', out)
        self.assertIn('for the HUD-only', out)
        self.assertIn(self.RUN_AS + ' restart', out)                           # no terminal: how to restart later
        self.assertTrue((self.p['PLUGIN'] / 'libcpreboot.so').is_file())               # "restart" works without OnOffDSICommander

    def test_hud_install_on_a_reported_id6_build(self):
        # issue #11: HMI 2211 (iDrive 6, BMW F30) took the turn-by-turn install; it is listed in hud_reports, so no request for a report
        sig = bytes.fromhex('711c09e308009015003090e50c3093e533ff2fe1000050e30150a013')
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_2211_Release ID5_2211-490-2222A Build 13')
        self.p['HMI_BIN'].write_bytes(elf(b'iDrive 6 HMI ' + sig + b' rest', etype=2))
        out = self.computer('install')
        self.assertIn('Head unit: iDrive 6, NBTevo_ID5_2211_Release ID5_2211-490-2222A Build 13', out)
        self.assertIn('Install mode: hud (recommended for this HMI; --full / --hud to change)', out)
        self.assertIn('reported with the turn-by-turn directions (BMW F30 (2016), iDrive 6, MOST HUDTerminal, issue #11)', out)
        self.assertNotIn('not in the supported list', out)
        self.assertNotIn('https://github.com/', out)
        self.assertTrue(self.p['MMIPOD'].is_symlink())                                # the directions wrapper is in

    def test_hud_install_on_an_unreported_build_asks_for_a_report(self):
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_2399_Release ID5_2399-490-0000A Build 1')
        self.p['HMI_BIN'].write_bytes(b'HmiMain3D other')
        out = self.computer('install', '--hud')
        self.assertIn('has not been reported with the turn-by-turn directions yet', out)
        self.assertTrue(self.p['MMIPOD'].is_symlink())                                # not a reason to stop
        q = self.issue_link(out)
        self.assertEqual(q['title'], ['HUD report: HMI NBTevo_ID5_2399_Release ID5_2399-490-0000A Build 1'])
        body = q['body'][0].splitlines()
        self.assertIn('HmiMain3D sha256: %s' % sha(b'HmiMain3D other'), body)
        self.assertIn('libconn_carplay.so sha256: %s' % sha(CONN), body)
        self.assertIn('mm-ipod sha256: %s' % sha(elf(b'mm-ipod', etype=2)), body)

    def test_hud_reported_ignores_the_padding(self):
        # the sed script goes in as an argument: macOS's sh (bash) brace-expands "{/,/^}" inside the -c string
        res = subprocess.run([self.SHELL, '-c', 'eval "$(sed -n "$2" "$1")"; '
                              'hud_reported "NBTevo_ID5_2211_Release ID5_2211-490-2222A Build 13"; '
                              'hud_reported "NBTevo_ID5_2211_Release ID5_2211-490-2222A Build 1"; echo end', 'sh', str(self.script),
                              '/^hud_reports() {/,/^}/p;/^hud_reported() {/,/^}/p'],
                             capture_output=True, text=True, check=True)
        self.assertEqual(res.stdout, 'BMW F30 (2016), iDrive 6, MOST HUDTerminal, issue #11\nend\n')

    def test_restart_does_not_wait_for_the_dropped_connection(self):
        # a real reboot leaves the SSH session hanging until a timeout: the installer stops once the head unit says it restarts
        import time
        t0 = time.monotonic()
        out = self.computer('install', '--restart-hmi', TEST_HMI_SLEEP='60')
        self.assertLess(time.monotonic() - t0, 40)
        self.assertIn('The head unit is restarting', out)

    def test_restart_after_install_runs_the_uploaded_script(self):
        # issue #12 (BMW F31): the restart after an install streamed the script into "/bin/sh -s", which QNX's sh reads one byte at a
        # time (each a round trip through on -f): it never reached the reboot within the wait. Now it is uploaded and run as a file.
        cmds = self.root / 'cmds'
        for extra in (('--restart-hmi',), ('--hud', '--restart-hmi')):
            with self.subTest(extra=extra):
                if cmds.exists():
                    cmds.unlink()
                if extra[0] == '--hud':
                    self.computer('uninstall')
                out = self.computer('install', *extra, TEST_CMDS=str(cmds))
                self.assertIn('The head unit is restarting', out)
                run = cmds.read_text().splitlines()
                self.assertFalse([c for c in run if ' -s ' in c or c.endswith(' -s')], run)
                restart = [c for c in run if c.endswith('carplay-advanced.sh restart')]
                self.assertEqual(len(restart), 1, run)
                self.assertIn(str(self.p['STAGE']), restart[0])
                self.assertIn('appreset', ' '.join(self.calls()))

    def test_unconfirmed_restart_is_a_note_not_an_error(self):
        self.script.write_text(self.script.read_text().replace('REBOOT_CONFIRM_S=75', 'REBOOT_CONFIRM_S=2'))
        out = self.computer('install', '--restart-hmi', rc=3, TEST_RESTART_SILENT='1')
        self.assertIn('did not confirm the restart in 2 s', out)
        self.assertIn('What was installed is complete', out)
        self.assertIn(self.RUN_AS + ' restart', out)
        self.assertNotIn('ERROR', out)
        self.assertTrue(any((self.root / 'BACKUP').glob('*-install/COMMITTED')))

    def test_install_known_build_without_fullscreen(self):
        # a known build the HMI scan's patterns do not cover, without Full-screen CarPlay (as ID5_1607-490-1610T Build 153)
        s = self.script.read_text()
        start = s.index("supported_table() {\n    cat <<'EOF'\n") + len("supported_table() {\n    cat <<'EOF'\n")
        self.script.write_text(s[:start] + 'TEST_006 scan none\nTEST_006 fullscreen none\n' + s[start:])
        out = self.computer('install')
        self.assertIn('Supported software: TEST_006', out)
        self.assertIn("TEST_006 was mapped by hand (the HMI scan's patterns do not cover it)", out)
        self.assertIn('TEST_006 has no Full-screen CarPlay yet', out)
        self.assertNotIn('does not agree with the built-in table', out)               # no request for a report
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)

    def test_plugin_checked_before_connecting(self):
        (self.pl / 'librghook.so').write_bytes(elf(machine=3))                       # x86
        self.assertIn('Not an ARM shared library', self.computer('install', rc=1))
        self.assertEqual(self.calls(), [])
        self.pl = self.payload()
        with zipfile.ZipFile(self.pl / 'CarPlayMenu_ALL_Texts.zip', 'w') as z:
            z.writestr('db', b'texts')
        (self.pl / 'CarPlayMenu_ALL_Texts.zip').write_bytes(b'XX' + (self.pl / 'CarPlayMenu_ALL_Texts.zip').read_bytes())
        self.assertIn('Invalid ZIP signature', self.computer('install', rc=1))
        self.pl = self.payload()
        (self.pl / 'CarPlayMenu.manifest').write_text('<plugin/>\n')
        self.assertIn('does not name the CarPlayMenu plugin', self.computer('install', rc=1))
        self.assertEqual(self.calls(), [])

    # check (issue #7): read only, any generation; what decides full-screen CarPlay, as a report and an issue link
    def assert_read_only(self):
        self.assertFalse(self.p['STAGE'].exists())                                    # nothing uploaded
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertFalse(self.p['BACKUPS'].exists())
        self.assertFalse((self.root / 'BACKUP').exists())
        self.assertNotIn('appreset', ' '.join(self.calls()))

    def check_report(self):
        (rep,) = list(self.root.glob('CHECK-*.txt'))
        return rep.read_text()

    def test_check_unknown_id5_build(self):
        version, elf_bytes, want = self.unknown_scannable()
        self.p['LAYOUT_COMMON_ID5'].write_bytes(b'\x0aLT_State_CarPlay\x12IsCarPlayFullscreen screenW smallScreenW')
        out = self.computer('check')
        self.assert_read_only()
        self.assertIn('HMI scan     complete', out)
        n_fs = sum(1 for l in want if l.startswith('fs '))
        self.assertIn('flag code found (%d words)' % n_fs, out)
        self.assertIn('the full plugin can force the flag', out)
        self.assertIn('BMW layout', out)
        self.assertIn('LT_State_CarPlay keyed on IsCarPlayFullscreen', out)
        self.assertIn('full screen is a state of that', out)
        self.assertIn('MINI layout  not on this head unit', out)
        self.assertIn('path-manager links', out)                                    # how the plugin undoes it
        rep = self.check_report()
        self.assertIn('HMI          ' + version, rep)
        self.assertIn('HmiMain3D    sha256 ' + sha(elf_bytes), rep)
        self.assertIn('build.tab:', rep)
        self.assertIn(want[0], rep)
        q = self.issue_link(out)
        self.assertEqual(q['title'], ['Full-screen check: HMI ' + version])
        self.assertIn('Known build  no (not in supported_table)', q['body'][0].splitlines())

    def test_check_id6(self):
        sig = bytes.fromhex('711c09e308009015003090e50c3093e533ff2fe1000050e30150a013')
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_Q18491I_Release Q_18491 Build 1')
        self.p['HMI_BIN'].write_bytes(elf(b'iDrive 6 HMI ' + sig + b' rest', etype=2))
        self.p['LAYOUT_COMMON_ID5'].write_bytes(b'\x0aLT_State_CarPlay\x12 vec3 844')
        out = self.computer('check')
        self.assert_read_only()
        self.assertIn('Generation   iDrive 6', out)
        self.assertIn('HMI scan     incomplete', out)                              # the scan runs on iDrive 6 too
        self.assertIn('variant 0x9c71 (CARPLAY_FULLSCREEN) is coded', out)
        self.assertIn('LT_State_CarPlay with a fixed width (no IsCarPlayFullscreen)', out)
        self.assertNotIn('full screen is a state of that', out)
        self.assertIn('coding it back', out)
        self.assertNotIn('path-manager links', out)                                 # the plugin does no full screen here
        self.assertNotIn('Install mode', out)
        self.assertIn('Generation   iDrive 6', self.check_report())

    def test_check_known_build(self):
        out = self.computer('check')
        self.assert_read_only()
        self.assertIn('Known build  TEST_006', out)
        self.assertIn("Known build TEST_006: the plugin's Full-screen CarPlay option", out)
        self.assertIn('no LT_State_CarPlay', out)                                   # the made-up common layout of the tests

    def test_check_layout_by_index_1607(self):
        """1607-490 Build 153 names its states by index (no LT_State_CarPlay string): check recognises its CarPlay state (21238) and
        whether the plugin's copy is already wide, instead of saying CarPlay's place comes from another layout."""
        head = bytes.fromhex('0a0408f6a501')
        slot = '08151002100210021a0b12090a072a051d0000%s1a0a0a0408cd870112022004'
        for width, want in (('6144', 'CarPlay state by index (1607 format) with a fixed width'),
                            ('b444', 'CarPlay state by index (1607 format), already full width')):
            self.p['LAYOUT_COMMON_ID5'].write_bytes(b'\x0a\x10' + head + b'..' + bytes.fromhex(slot % width) + b'tail')
            out = self.computer('check')
            self.assertIn(want, out)
            self.assertNotIn('no LT_State_CarPlay', out)

    def test_check_layout_by_index_keyed(self):
        """Recognise a synthetic indexed slot exactly once, rejecting duplicates."""
        def ref(index, kind):
            return bytes.fromhex('1a080a0208') + bytes([index, 0x12, 2, 0x20, kind])
        ops = ref(7, 0) + ref(8, 4) + ref(9, 4)
        slot = bytes.fromhex('08151002100210021a2a12282a260812100b10021002') + ops + ref(10, 4) + ref(11, 1)
        self.p['LAYOUT_COMMON_ID5'].write_bytes(b'\x0a\x10head..' + slot + b'tail')
        out = self.computer('check')
        self.assertIn('CarPlay state by index (006 format) keyed on IsCarPlayFullscreen', out)
        self.assertNotIn('no LT_State_CarPlay', out)
        self.p['LAYOUT_COMMON_ID5'].write_bytes(b'\x0a\x10head..' + slot + b'..' + slot + b'tail')
        out = self.computer('check')
        self.assertNotIn('(006 format)', out)                                     # two such slots: not recognised
        self.assertIn('no LT_State_CarPlay', out)

    def mapped_by_hand(self):
        # a known build the HMI scan's patterns do not cover and without Full-screen CarPlay (as ID5_1607-490-1610T Build 153)
        s = self.script.read_text()
        start = s.index("supported_table() {\n    cat <<'EOF'\n") + len("supported_table() {\n    cat <<'EOF'\n")
        self.script.write_text(s[:start] + 'TEST_006 scan none\nTEST_006 fullscreen none\n' + s[start:])

    def test_known_build_mapped_by_hand(self):
        self.mapped_by_hand()
        out = self.computer('install')
        self.assertIn('Supported software: TEST_006', out)
        self.assertIn("TEST_006 was mapped by hand (the HMI scan's patterns do not cover it)", out)
        self.assertNotIn('does not agree with the built-in table', out)               # no request for a report
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)

    def test_check_known_build_without_fullscreen(self):
        self.mapped_by_hand()
        out = self.computer('check')
        self.assert_read_only()
        self.assertIn('Known build  TEST_006', out)
        self.assertIn('Known build TEST_006: the plugin has no Full-screen CarPlay for it yet', out)
        self.assertNotIn("Full-screen CarPlay option uses its built-in addresses", out)

    def test_check_is_for_computers(self):
        out = self.run_script('check', rc=1)
        self.assertIn('check runs from a computer', out)

    def test_status_and_uninstall_over_ssh(self):
        self.computer('install')
        self.assertIn('Plugin: installed', self.computer('status'))
        out = self.computer('uninstall')
        self.assertIn('Done: CarPlay Advanced Settings is uninstalled', out)
        self.assertTrue(any((self.root / 'BACKUP').glob('*-uninstall/COMMITTED')))
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.hooked(), 0)

    def test_failure_on_the_head_unit_is_reported(self):
        out = self.computer('install', rc=1, TEST_EUID=501)
        self.assertIn('Root SSH access could not be verified', out)
        self.assertIn('reported a failure (exit 1)', out)
        self.assertFalse(self.p['STAGE'].exists())
        # only the copy made before the upload; the head unit wrote no backup of its own
        self.assertEqual([d.name.endswith('-install-before') for d in (self.root / 'BACKUP').iterdir()], [True])

    def test_missing_plugin_file(self):
        (self.pl / 'libcppinch.so').unlink()
        self.assertIn('build.sh', self.computer('install', rc=1))
        self.assertEqual(self.calls(), [])                                            # nothing sent

    def test_connection_failure(self):
        self.assertIn('Cannot connect', self.computer('status', rc=1, TEST_SSH_RC=255))

    def test_unreachable_head_unit(self):
        out = self.computer('install', rc=1, TEST_NC_RC=1)
        self.assertIn('does not answer on port 22', out)
        self.assertNotIn('ssh-master', self.calls())                                 # no login tried

    def test_summary(self):
        out = self.computer('install')
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assertIn('A restart of the head unit is needed', out)
        self.assertNotIn('SUCCESS: install completed', out)                          # the head unit's closing lines: in the summary
        self.assertIn('answers on port 22', out)

    def test_payload_option_refused(self):
        self.assertIn('--payload is for runs on the head unit', self.computer('install', '--payload', '/x', rc=1))


class UninstallStatusTest(Base):
    def install_with_switches(self):
        self.run_script('install')
        settings = self.p['SETTINGS']
        settings.mkdir(exist_ok=True)
        (settings / 'hud_guidance').write_text('1')
        (settings / 'mm-ipod').write_text('#!/bin/ksh\nexec wrapper\n')
        self.p['MMIPOD'].unlink()
        self.p['MMIPOD'].symlink_to(settings / 'mm-ipod')

    def test_uninstall(self):
        self.install_with_switches()
        installed = {f: (self.p['PLUGIN'] / f).read_bytes() for f in FILES}
        out = self.run_script('uninstall')
        self.assertIn('SUCCESS: uninstall completed', out)
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertFalse(self.p['SETTINGS'].exists())
        self.assertFalse(self.p['MMIPOD'].is_symlink())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        self.assertIn('identical to the kept original', out)
        (b,) = self.backups('uninstall')
        for f in FILES:
            self.assertEqual((b / 'plugin' / f).read_bytes(), installed[f])
        self.assertEqual((b / 'settings/hud_guidance').read_text(), '1')
        self.assertEqual((b / 'start_screen.sh').read_bytes().count(MARK), 1)
        self.assertEqual(self.calls().count('boot new'), 1)                         # only the install's relink
        self.assertIn('Already uninstalled', self.run_script('uninstall'))

    def link_both_layouts(self):
        # boot.sh links both spellings of the layout; in the car /opt/hmi/data is a link to /opt/hmi/ID5/data, so each link alone
        # shadows the same file (HMI 1703, 2026-11-13: uninstall stopped with "still a link after removing it")
        settings = self.p['SETTINGS']
        settings.mkdir(exist_ok=True)
        (settings / 'fullscreen').write_text('1')
        (settings / 'Spec_State_Merged.pbw').write_bytes(b'PBW wide layout')
        for key in ('LAYOUT', 'LAYOUT_ID5'):
            self.p[key].unlink(missing_ok=True)
            self.p[key].symlink_to(settings / 'Spec_State_Merged.pbw')

    def test_uninstall_removes_both_layout_links(self):
        self.install_with_switches()
        self.link_both_layouts()
        out = self.run_script('uninstall')
        self.assertIn('SUCCESS: uninstall completed', out)
        self.assertFalse(self.p['LAYOUT'].is_symlink())
        self.assertFalse(self.p['LAYOUT_ID5'].is_symlink())

    def test_uninstall_removes_both_common_layout_links(self):
        # a BMW: the plugin's copy of the HMI's common layout, linked under both spellings by boot.sh (a symlink here replaces the
        # file; a path-manager link in the car only shadows it)
        self.install_with_switches()
        settings = self.p['SETTINGS']
        (settings / 'fullscreen').write_text('1')
        (settings / 'Spec_State_Merged-common.pbw').write_bytes(b'PBW wide common layout')
        for key in ('LAYOUT_COMMON', 'LAYOUT_COMMON_ID5'):
            self.p[key].unlink(missing_ok=True)
            self.p[key].symlink_to(settings / 'Spec_State_Merged-common.pbw')
        self.assertIn('shadowed by a link', self.run_script('status'))
        out = self.run_script('uninstall')
        self.assertIn('SUCCESS: uninstall completed', out)
        self.assertNotIn('still a link', out)
        self.assertFalse(self.p['LAYOUT_COMMON'].is_symlink())
        self.assertFalse(self.p['LAYOUT_COMMON_ID5'].is_symlink())

    def test_uninstall_both_layout_links_without_kept_original(self):
        self.install_with_switches()
        orig = self.p['BACKUPS'] / 'originals'
        for f in orig.glob('Spec_State_Merged.pbw*'):
            f.unlink()
        self.link_both_layouts()
        out = self.run_script('uninstall')
        self.assertIn('SUCCESS: uninstall completed', out)
        self.assertNotIn('still a link', out)
        self.assertFalse(self.p['LAYOUT'].is_symlink())
        self.assertFalse(self.p['LAYOUT_ID5'].is_symlink())

    def test_uninstall_keep_config(self):
        self.install_with_switches()
        self.run_script('uninstall', '--keep-config')
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual((self.p['SETTINGS'] / 'hud_guidance').read_text(), '1')
        self.assertEqual(self.hooked(), 0)

    def test_uninstall_dry_run(self):
        self.install_with_switches()
        before = sorted(str(p) for p in self.root.rglob('*'))
        out = self.run_script('uninstall', '--dry-run')
        self.assertIn('remove the boot-hook line', out)
        self.assertEqual(sorted(str(p) for p in self.root.rglob('*')), before)
        self.assertEqual(self.hooked(), 1)

    def test_uninstall_failure_rolls_back_and_relinks(self):
        self.install_with_switches()
        out = self.run_script('uninstall', rc=1, TEST_SYNC_RC=1)
        self.assertIn('Previous files restored', out)
        self.assertTrue(self.p['PLUGIN'].exists())
        self.assertTrue((self.p['SETTINGS'] / 'hud_guidance').exists())
        self.assertEqual(self.hooked(), 1)
        self.assertTrue(self.p['MMIPOD'].is_symlink())                                # made again by the restored boot.sh

    def test_keep_config_needs_uninstall(self):
        self.assertIn('requires uninstall', self.run_script('install', '--keep-config', rc=1))

    def test_status(self):
        self.install_with_switches()
        (self.root / 'processes').write_text('1234 /opt/hmi/bin/HmiMain3D -c=DSI\n77 mm-ipod -x\n')
        out = self.run_script('status')
        self.assertIn('HMI: NBTevo_ID5_1803_Release', out)
        self.assertIn('Plugin: installed', out)
        self.assertIn('Boot hook: installed', out)
        self.assertIn('hud_guidance', out)
        self.assertIn('%s: shadowed by a link' % self.p['MMIPOD'], out)
        self.assertIn('HmiMain3D PID(s): 1234', out)
        self.assertIn('mm-ipod PID(s): 77', out)
        self.assertIn('Connectivity PID(s): none', out)


class ClusterTest(Base):
    """Where CarPlay directions go (libcpprobe.so's answer, or --cluster most|kombi|both): librghook-kombi.so as librghook.so for
    kombi and both, librghook.so for most; recorded in carplaymenu/cluster (hud.h reads it: kombi = nothing drawn on MOST)."""
    def cluster(self):
        f = self.p['SETTINGS'] / 'cluster'
        return f.read_text().strip() if f.exists() else None

    def rghook(self):
        got = (self.p['PLUGIN'] / 'librghook.so').read_bytes()
        for name in ('librghook.so', 'librghook-kombi.so', 'librghook-chs.so'):
            if got == (self.pl / name).read_bytes():
                return name
        return None

    def test_default_is_chs_in_both_modes(self):
        out = self.run_script('install', TEST_PROBE='kombi=1')                       # the probe is no longer asked
        self.assertIn('Cluster: chs (the default', out)
        self.assertNotIn('Ethernet KOMBI', out)
        self.assertIn('chs: CarPlay directions and pictures to the clusterhud service, the one sender on MOST (librghook-chs.so)', out)
        self.assertEqual(self.rghook(), 'librghook-chs.so')
        self.assertEqual(self.cluster(), 'chs')
        self.assertIn('CarPlay directions (recorded at install): chs', self.run_script('status'))
        self.tearDown_unit()
        out = self.hud_only('kombi=0 refused or unreachable')
        self.assertNotIn('Drawn on MOST', out)
        self.assertEqual(self.rghook(), 'librghook-chs.so')
        self.assertEqual(self.cluster(), 'chs')

    def tearDown_unit(self):
        self.run_script('uninstall')
        shutil.rmtree(self.p['BACKUPS'], ignore_errors=True)

    def test_full_chs_is_recorded_for_the_plugin(self):
        # hud.h's kombiOnly() reads carplaymenu/cluster: "k..." (kombi) and "ch..." (chs) draw nothing on MOST
        self.run_script('install', '--cluster', 'chs')
        self.assertEqual((self.p['SETTINGS'] / 'cluster').read_bytes(), b'chs\n')
        self.assertEqual(self.rghook(), 'librghook-chs.so')
        self.assertTrue((self.p['PLUGIN'] / 'libCarPlayMenu.so').exists())           # the full plugin
        hud_h = (HERE / 'src/hud.h').read_text()
        self.assertIn("return b[0] == 'k' || (b[0] == 'c' && b[1] == 'h');", hud_h)
        self.assertIn('return true;  // 2.0.0-beta.7: never drawn here', hud_h)      # the plugin is built with HUD_NO_MOST

    def test_forced_old_senders(self):
        out = self.run_script('install', '--cluster', 'kombi', TEST_PROBE='kombi=0 refused or unreachable')
        self.assertIn('Cluster: kombi (--cluster)', out)
        self.assertEqual(self.rghook(), 'librghook-kombi.so')
        self.assertEqual(self.cluster(), 'kombi')
        self.assertTrue((self.p['CLUSTERHUD_HOME'] / 'libclusterhud-svc.so').exists())   # the service is there all the same
        # 2.0.0-beta.7: no MOST sender of the app's own any more
        for gone in ('most', 'both'):
            self.assertIn('--cluster %s is gone since 2.0.0-beta.7' % gone, self.run_script('install', '--cluster', gone, rc=1))
        self.assertEqual(self.cluster(), 'kombi')
        self.assertIn('--cluster needs kombi or chs', self.run_script('install', '--cluster', 'x', rc=1))

    def hud_only(self, probe, *extra):
        return self.run_script('install', '--kind', 'id6', '--mode', 'hud', *extra, TEST_PROBE=probe)

    # without the menu plugin: -kombi on the KOMBI, -chs through the clusterhud service (-most / -both gone in 2.0.0-beta.7)
    def test_hud_only_kombi(self):
        out = self.hud_only('kombi=1', '--cluster', 'kombi')
        self.assertNotIn('Drawn on MOST', out)
        self.assertEqual(self.rghook(), 'librghook-kombi.so')
        self.assertEqual(self.cluster(), 'kombi')

    def test_hud_only_chs(self):
        out = self.hud_only('kombi=0 refused or unreachable', '--cluster', 'chs')
        self.assertNotIn('Drawn on MOST', out)
        self.assertNotIn('EXPERIMENTAL', out)
        self.assertEqual(self.rghook(), 'librghook-chs.so')
        self.assertEqual(self.cluster(), 'chs')

    # an upgrade: the installer does not remember whether most / kombi / both was forced, so no --cluster moves it to chs and says so
    def test_upgrade_moves_an_earlier_choice_to_chs_and_says_so(self):
        self.run_script('install', '--cluster', 'kombi')
        out = self.run_script('install')
        self.assertIn("the earlier install recorded 'kombi'", out)
        self.assertIn('--cluster kombi', out)
        self.assertEqual(self.cluster(), 'chs')
        self.assertEqual(self.rghook(), 'librghook-chs.so')

    def test_upgrade_keeps_a_choice_that_is_given_again(self):
        self.run_script('install', '--cluster', 'kombi')
        out = self.run_script('install', '--cluster', 'kombi')
        self.assertNotIn('earlier install recorded', out)
        self.assertEqual(self.cluster(), 'kombi')

    def test_upgrade_from_an_old_most_install_moves_to_chs(self):
        self.run_script('install')
        (self.p['SETTINGS'] / 'cluster').write_text('most\n')                     # as 2.0.0-beta.6 or older left it
        out = self.run_script('install')
        self.assertIn("the earlier install recorded 'most'. Since 2.0.0-beta.7 CarPlay sends nothing on MOST itself", out)
        self.assertEqual(self.cluster(), 'chs')
        self.assertEqual(self.rghook(), 'librghook-chs.so')

    def test_upgrade_from_chs_says_nothing(self):
        self.run_script('install')
        self.assertNotIn('earlier install recorded', self.run_script('install'))

    def test_dry_run_writes_nothing(self):
        out = self.run_script('install', '--dry-run', TEST_PROBE='kombi=1')
        self.assertIn('Cluster: chs', out)
        self.assertIsNone(self.cluster())
        self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())
        self.assertFalse(self.p['PLUGIN'].exists())


class UpdateTest(Base):
    """The install record (carplaymenu/install_record, written after every install's commit) and update, the head unit's own install
    of a new release with the last install's choices (an app over the unit's Wi-Fi cannot hash or scan the HMI)."""
    VERSION = re.search(r'^VERSION=(\S+)$', SOURCE.read_text(), re.M).group(1)

    def record(self):
        f = self.p['SETTINGS'] / 'install_record'
        return dict(l.split('=', 1) for l in f.read_text().splitlines()) if f.exists() else None

    def update(self, *args, rc=0, **env):
        return self.run_script('update', '--payload', str(self.pl), *args, rc=rc, **env)

    def snapshot(self):
        """Everything an update could change: the plugin, the settings, the boot script and the list of backups."""
        files = {}
        for d in (self.p['PLUGIN'], self.p['SETTINGS']):
            for f in sorted(d.rglob('*')) if d.exists() else ():
                files[str(f)] = f.read_bytes() if f.is_file() and not f.is_symlink() else str(f.is_symlink())
        return files, self.p['START_SCREEN'].read_bytes(), [b.name for b in self.backups()]

    def test_record_after_install(self):
        self.run_script('install')
        self.assertEqual(self.record(), {'version': self.VERSION, 'mode': 'full', 'kind': 'id5', 'hmi': 'TEST_006', 'cluster': '',
                                         'hmi_line': HMI_VERSION.decode()})
        self.assertFalse((self.p['SETTINGS'] / 'install_record.tmp').exists())
        self.run_script('install', '--kind', 'id6', '--mode', 'hud', '--hmi', '', '--cluster', 'kombi')
        self.assertEqual(self.record(), {'version': self.VERSION, 'mode': 'hud', 'kind': 'id6', 'hmi': '', 'cluster': 'kombi',
                                         'hmi_line': HMI_VERSION.decode()})
        self.assertIn('Install record: version %s, mode hud, kind id6, hmi none, cluster kombi' % self.VERSION,
                      self.run_script('status'))

    def test_dry_run_and_failed_install_write_no_record(self):
        self.run_script('install', '--dry-run')
        self.assertIsNone(self.record())
        self.run_script('install', '--hmi', 'scanned', rc=1)                             # refused: no build.tab
        self.assertIsNone(self.record())

    def test_record_and_app_files_kept_across_a_turn_by_turn_install(self):
        self.run_script('install', '--kind', 'id5', '--mode', 'hud', '--hmi', '')
        s = self.p['SETTINGS']
        (s / 'menu_hide').write_text('8195\n12\n')
        (s / 'car_profile').write_text('cluster=6wb\nhud=1\n')
        out = self.run_script('install', '--kind', 'id5', '--mode', 'hud', '--hmi', '')   # restages the settings folder
        kept = [l for l in out.splitlines() if 'HUD settings kept' in l]
        self.assertEqual(len(kept), 1, out)
        for n in ('install_record', 'menu_hide', 'car_profile'):
            self.assertIn(n, kept[0])
        self.assertEqual((s / 'menu_hide').read_text(), '8195\n12\n')
        self.assertEqual((s / 'car_profile').read_text(), 'cluster=6wb\nhud=1\n')
        self.assertEqual(self.record()['mode'], 'hud')
        # a full install leaves the folder in place; uninstall --keep-config too; a plain uninstall moves it into the backup
        self.run_script('install')
        self.assertEqual(self.record()['mode'], 'full')
        self.assertEqual((s / 'menu_hide').read_text(), '8195\n12\n')
        self.run_script('uninstall', '--keep-config')
        self.assertEqual(self.record()['mode'], 'full')
        self.assertTrue((s / 'car_profile').exists())

    def test_update_reuses_the_record(self):
        self.run_script('install', '--cluster', 'kombi')
        rec = self.p['SETTINGS'] / 'install_record'
        rec.write_text(rec.read_text().replace('version=%s' % self.VERSION, 'version=1.9.0'))
        (self.p['SETTINGS'] / 'menu_hide').write_text('8195\n')
        self.pl = self.payload(b'newer')
        out = self.update()
        lines = out.splitlines()
        self.assertEqual(lines[0], 'UPDATE: 1.9.0 -> %s (mode full, kind id5, hmi TEST_006, cluster kombi)' % self.VERSION)
        self.assertIn('supported software TEST_006', out)
        self.assertIn('Cluster: kombi (--cluster)', out)
        (done,) = [l for l in lines if l.startswith('SUCCESS: ')]
        self.assertTrue(done.startswith('SUCCESS: update completed. Previous files: '), done)
        self.assertNotIn('ERROR', out)
        for f in FILES:
            want = 'librghook-kombi.so' if f == 'librghook.so' else f
            self.assertEqual((self.p['PLUGIN'] / f).read_bytes(), (self.pl / want).read_bytes(), f)
        self.assertEqual((self.p['SETTINGS'] / 'cluster').read_text(), 'kombi\n')
        self.assertEqual((self.p['SETTINGS'] / 'menu_hide').read_text(), '8195\n')
        self.assertEqual(self.record(), {'version': self.VERSION, 'mode': 'full', 'kind': 'id5', 'hmi': 'TEST_006',
                                         'cluster': 'kombi', 'hmi_line': HMI_VERSION.decode()})
        (b,) = self.backups('update')
        self.assertTrue((b / 'COMMITTED').exists())
        self.assertEqual((b / 'action').read_text(), 'update\n')
        self.assertEqual((b / 'plugin' / 'libCarPlayMenu.so').read_bytes(), elf(b'newlibCarPlayMenu.so'))   # the old plugin
        self.assertEqual(self.hooked(), 1)

    def test_update_of_a_turn_by_turn_install(self):
        self.run_script('install', '--kind', 'id6', '--mode', 'hud', '--hmi', '')
        (self.p['SETTINGS'] / 'hud_fill').write_text('1')
        self.pl = self.payload(b'newer')
        out = self.update()
        self.assertTrue(out.startswith('UPDATE: %s -> %s (mode hud, kind id6, hmi none, cluster automatic)\n'
                                       % (self.VERSION, self.VERSION)), out)
        self.assertIn('SUCCESS: update completed', out)
        self.assertEqual((self.p['PLUGIN'] / 'libCarPlayMenu.so').read_bytes(), elf(b'newerlibCarPlayMenu.so'))
        self.assertEqual((self.p['PLUGIN'] / 'librghook.so').read_bytes(), (self.pl / 'librghook-chs.so').read_bytes())
        self.assertTrue((self.p['PLUGIN'] / 'hud_only').exists())
        self.assertTrue((self.p['SETTINGS'] / 'idrive6').exists())
        self.assertEqual((self.p['SETTINGS'] / 'hud_fill').read_text(), '1')
        self.assertTrue(self.p['MMIPOD'].is_symlink())
        self.assertEqual(self.record()['mode'], 'hud')

    def test_update_of_a_scanned_build_takes_the_installed_build_tab(self):
        tab = 'hmi %s\ntouchFn 43c02c\n' % HMI_VERSION.decode()
        (self.pl / 'build.tab').write_text(tab)
        self.run_script('install', '--hmi', 'scanned')
        self.assertEqual(self.record()['hmi'], 'scanned')
        self.pl = self.payload(b'newer')                                             # a release has no build.tab
        out = self.update()
        self.assertIn('hmi scanned', out.splitlines()[0])
        self.assertIn('SUCCESS: update completed', out)
        self.assertEqual((self.p['PLUGIN'] / 'build.tab').read_text(), tab)
        self.assertEqual((self.p['PLUGIN'] / 'libCarPlayMenu.so').read_bytes(), elf(b'newerlibCarPlayMenu.so'))
        # the installed plugin without its build.tab: refused, nothing changed
        (self.p['PLUGIN'] / 'build.tab').unlink()
        before = self.snapshot()
        out = self.update(rc=4)
        self.assertIn('ERROR: The installed plugin has no build.tab', out)
        self.assertIn('ENET cable', out)
        self.assertEqual(self.snapshot(), before)

    def test_update_refused_without_a_record(self):
        out = self.update(rc=4)
        self.assertIn('ERROR: No install record', out)
        self.assertIn('ENET cable once and run install', out)
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertFalse(self.p['BACKUPS'].exists())
        # an installation by an older installer: plugin there, no record
        self.run_script('install')
        (self.p['SETTINGS'] / 'install_record').unlink()
        before = self.snapshot()
        self.assertIn('ERROR: No install record', self.update(rc=4))
        self.assertEqual(self.snapshot(), before)

    def test_update_refused_when_the_hmi_changed(self):
        self.run_script('install')
        self.p['HMI_VERSION_FILE'].write_bytes(b'NBTevo_ID5_1703_Release ID5_1703-490-1650ZD Build 139')
        before = self.snapshot()
        out = self.update(rc=4)
        self.assertIn("ERROR: The head unit's software changed since the last install", out)
        self.assertIn('ID5_1703-490-1650ZD Build 139', out)
        self.assertEqual(self.snapshot(), before)

    def test_update_refused_without_the_plugin(self):
        self.run_script('install')
        self.run_script('uninstall', '--keep-config')
        self.assertIn('ERROR: The plugin is not installed', self.update(rc=4))
        self.assertFalse(self.p['PLUGIN'].exists())

    def test_update_takes_no_choices(self):
        self.run_script('install')
        for extra in (('--mode', 'hud'), ('--kind', 'id6'), ('--hmi', 'TEST_006'), ('--cluster', 'chs'), ('--hud',), ('--full',)):
            self.assertIn("update takes the mode, kind, software and cluster from the last install's record", self.update(*extra, rc=1))
        self.assertIn('--keep-config requires uninstall', self.update('--keep-config', rc=1))

    def test_update_from_a_computer_is_refused(self):
        out = self.run_script('update', rc=1, TEST_SYSNAME='Linux')
        self.assertIn('update runs on the head unit only', out)
        self.assertIn('run install', out)
        self.assertEqual(self.calls(), [])                                          # nothing connected

    def test_update_dry_run_changes_nothing(self):
        self.run_script('install')
        self.pl = self.payload(b'newer')
        before = self.snapshot()
        out = self.update('--dry-run')
        self.assertTrue(out.startswith('UPDATE: '), out)
        self.assertIn('DRY RUN: all checks passed', out)
        self.assertNotIn('SUCCESS', out)
        self.assertEqual(self.snapshot(), before)
        self.assertFalse(self.p['LOCK'].exists())

    def test_update_restarts_with_restart_hmi(self):
        self.run_script('install')
        self.pl = self.payload(b'newer')
        out = self.update('--restart-hmi')
        self.assertIn('SUCCESS: update completed', out)
        self.assertIn('appreset', ' '.join(self.calls()))


class AddonInstallTest(Base):
    """Addons in the payload (docs/ADDONS.md): addons/<name>/{addon.so,addon.ini} and addons.tab go into the plugin with it."""
    def add_addons(self, *names, tab='example 10001 1 check 10101\n'):
        for n in names:
            d = self.pl / 'addons' / n
            d.mkdir(parents=True)
            (d / 'addon.so').write_bytes(elf(b'addon ' + n.encode()))
            (d / 'addon.ini').write_text('name=%s\nversion=1.0.0\nabi=1\nkind=process\nslot=1\n' % n)
        if tab is not None:
            (self.pl / 'addons.tab').write_text(tab)

    def test_install_with_addons(self):
        self.add_addons('example', 'other')
        out = self.run_script('install')
        self.assertIn('addons: example other', out)
        self.assertIn('Addons staged: example other.', out)
        for n in ('example', 'other'):
            for f in ('addon.so', 'addon.ini'):
                self.assertEqual((self.p['PLUGIN'] / 'addons' / n / f).read_bytes(), (self.pl / 'addons' / n / f).read_bytes())
        self.assertEqual((self.p['PLUGIN'] / 'addons.tab').read_text(), 'example 10001 1 check 10101\n')
        self.assert_plugin()

    def test_install_without_addons_removes_them_and_stops_their_runners(self):
        self.add_addons('example')
        self.run_script('install')
        sd = self.p['SETTINGS'] / 'addon' / 'example'
        sd.mkdir(parents=True)
        (sd / 'a1').write_text('1\n')
        shutil.rmtree(self.pl / 'addons')
        (self.pl / 'addons.tab').unlink()
        self.p['SHMEM'].mkdir(parents=True, exist_ok=True)
        out = self.run_script('install')
        self.assertIn("the installed plugin's addons/ and addons.tab go with it into the backup", out)
        self.assertIn('/addon (the addons\' settings and data): stays', out)
        self.assertFalse((self.p['PLUGIN'] / 'addons').exists())
        self.assertFalse((self.p['PLUGIN'] / 'addons.tab').exists())
        self.assertTrue((self.p['SHMEM'] / 'cpa-example.stop').exists())
        self.assertEqual((sd / 'a1').read_text(), '1\n')                                  # the settings stay
        b = self.backups('install')[-1]
        self.assertTrue((b / 'plugin/addons/example/addon.so').is_file())               # the old addons in the backup
        self.assertEqual((b / 'settings-copy/addon/example/a1').read_text(), '1\n')

    def test_refused_contents_install_nothing(self):
        cases = {
            'Bad_Name': ('an addon folder is named with a-z 0-9 - only', None),
            'a' * 25: ('at most 24 characters', None),
            'extra': ('holds addon.so and addon.ini only', 'run.sh'),
            'noini': ('it needs addon.so and addon.ini', '-addon.ini'),
        }
        for name, (why, extra) in cases.items():
            with self.subTest(name=name):
                self.pl = self.payload()
                self.add_addons(name)
                if extra and extra.startswith('-'):
                    (self.pl / 'addons' / name / extra[1:]).unlink()
                elif extra:
                    (self.pl / 'addons' / name / extra).write_text('x')
                out = self.run_script('install', rc=1)
                self.assertIn(why, out)
                self.assertFalse(self.p['PLUGIN'].exists())
        self.pl = self.payload()
        (self.pl / 'addons.tab').write_text('x 10001 1 check 10101\n')
        self.assertIn('no addons/ folder next to it', self.run_script('install', rc=1))
        self.pl = self.payload()
        self.add_addons('example')
        (self.pl / 'addons' / 'stray.txt').write_text('x')
        self.assertIn('an addon folder is named', self.run_script('install', rc=1))
        self.assertFalse(self.p['PLUGIN'].exists())

    def test_turn_by_turn_install_keeps_the_addon_settings(self):
        self.run_script('install', '--kind', 'id6', '--mode', 'hud', '--hmi', '')
        sd = self.p['SETTINGS'] / 'addon' / 'example'
        sd.mkdir(parents=True)
        (sd / 'a1').write_text('1\n')
        (sd / 'state.bin').write_bytes(b'\x00\x01data')
        self.add_addons('example')
        out = self.run_script('install', '--kind', 'id6', '--mode', 'hud', '--hmi', '')
        self.assertIn('copied into the new settings folder', out)
        self.assertEqual((sd / 'a1').read_text(), '1\n')
        self.assertEqual((sd / 'state.bin').read_bytes(), b'\x00\x01data')
        self.assertTrue((self.p['PLUGIN'] / 'addons/example/addon.so').is_file())

    def test_update_with_addons(self):
        self.run_script('install')
        self.add_addons('example')
        out = self.run_script('update', '--payload', str(self.pl))
        self.assertIn('SUCCESS: update completed', out)
        self.assertTrue((self.p['PLUGIN'] / 'addons/example/addon.ini').is_file())
        self.assertTrue((self.p['PLUGIN'] / 'addons.tab').is_file())

    def test_from_computer_uploads_the_addons(self):
        self.add_addons('example')
        out = self.run_script('install', TEST_SYSNAME='Linux')
        self.assertIn('Addons in plugin/addons checked: example.', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assertEqual((self.p['PLUGIN'] / 'addons/example/addon.so').read_bytes(), (self.pl / 'addons/example/addon.so').read_bytes())
        self.assertTrue((self.p['PLUGIN'] / 'addons.tab').is_file())
        (self.pl / 'addons/example/notes.txt').write_text('x')
        out = self.run_script('install', rc=1, TEST_SYSNAME='Linux')
        self.assertIn('holds addon.so and addon.ini only', out)


class Detached:
    """The few Popen methods the tests use, for a process that is not our child (kill -0 is false once it has ended)."""
    def __init__(self, pid):
        self.pid = pid

    def poll(self):
        try:
            os.kill(self.pid, 0)
            return None
        except OSError:
            return 0

    def wait(self, timeout=10):
        for _ in range(int(timeout * 20)):
            if self.poll() is not None:
                return 0
            time.sleep(0.05)
        raise subprocess.TimeoutExpired('detached', timeout)


class ServiceTest(Base):
    """The clusterhud service (a hard dependency): clusterhud's docs/ARCHITECTURE.md, "Installing the service"."""
    def home(self, *p):
        return self.p['CLUSTERHUD_HOME'].joinpath(*p)

    def put_service(self, version, content=b'old service', users=()):
        h = self.p['CLUSTERHUD_HOME']
        (h / 'prefs').mkdir(parents=True)
        (h / 'users').mkdir()
        (h / 'libclusterhud-svc.so').write_bytes(content)
        if version is not None:
            (h / 'version').write_text(version + '\n')
        for u in users:
            (h / 'users' / u).write_text('')

    def fake_process(self, name, with_lib):
        """A real child (killed by the installer, or by cleanup) listed by the stub pidin as `name`; with_lib: its mem lists the service."""
        proc = Detached(self.detached())          # nobody's child: a process the installer stopped is reaped, not left a zombie
        (self.root / 'processes').write_text(((self.root / 'processes').read_text() if (self.root / 'processes').exists() else '')
                                              + '%d /bin/%s\n' % (proc.pid, name))
        if with_lib:
            (self.root / ('mem-%d' % proc.pid)).write_text('libc.so.3@0\nlibclusterhud-svc.so@0\n')
        return proc

    def detached(self, trap=False):
        """A process that is nobody's child here (so it is reaped when it ends, as the service is): its pid."""
        body = '(trap "" TERM; exec sleep 60)' if trap else 'sleep 60'
        out = subprocess.run(['sh', '-c', '%s >/dev/null 2>&1 </dev/null & echo $!' % body], capture_output=True, text=True, check=True).stdout
        pid = int(out.strip())

        def kill():
            try:
                os.kill(pid, signal.SIGKILL)
            except OSError:
                pass
        self.addCleanup(kill)
        return pid

    def alive(self, pid):
        try:
            os.kill(pid, 0)
            return True
        except OSError:
            return False

    def pid_file(self, text):
        self.p['SHMEM'].mkdir(parents=True, exist_ok=True)
        (self.p['SHMEM'] / 'clusterhud-pid').write_text(text)

    def exefile(self, pid, exe):
        (self.p['PROCFS'] / str(pid)).mkdir(parents=True, exist_ok=True)
        (self.p['PROCFS'] / str(pid) / 'exefile').write_text(exe)       # QNX: no newline

    def test_fresh_install_in_both_modes(self):
        for extra in ((), ('--kind', 'id6', '--mode', 'hud')):
            out = self.run_script('install', *extra)
            self.assertIn('clusterhud service 0.1.0 installed in', out)
            self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), (self.pl / 'libclusterhud-svc.so').read_bytes())
            self.assertEqual(self.home('version').read_text(), '0.1.0\n')
            self.assertTrue(self.home('prefs').is_dir())
            self.assertTrue(self.home('users', 'carplay').is_file())
            self.assertEqual(self.home('users', 'carplay').stat().st_size, 0)
            self.assertEqual(os.stat(self.home('libclusterhud-svc.so')).st_mode & 0o777, 0o755)
            self.assertEqual(sorted(x.name for x in self.p['CLUSTERHUD_HOME'].iterdir()), ['libclusterhud-svc.so', 'prefs', 'users', 'version'])
            self.run_script('uninstall')
            self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())

    def test_no_clear_on_by_default_once(self):
        out = self.run_script('install')
        self.assertIn('"No clear before picture" on (the new default', out)
        self.assertEqual(self.home('prefs', 'bmp_noclear').read_text(), '1\n')
        self.home('prefs', 'bmp_noclear').unlink()                                   # the tester unticks it
        out = self.run_script('install')
        self.assertNotIn('No clear before picture', out)
        self.assertFalse(self.home('prefs', 'bmp_noclear').exists())

    def test_picture_when_free_on_by_default_once(self):
        out = self.run_script('install')
        self.assertIn('"Picture when free" on (the new default', out)
        self.assertTrue((self.p['SETTINGS'] / 'hud_video_eager').is_file())
        (self.p['SETTINGS'] / 'hud_video_eager').unlink()                           # the tester unticks it
        out = self.run_script('install')
        self.assertNotIn('Picture when free', out)
        self.assertFalse((self.p['SETTINGS'] / 'hud_video_eager').exists())

    def test_every_cluster_choice_installs_it(self):
        for c in ('kombi', 'chs'):
            self.run_script('install', '--cluster', c)
            self.assertTrue(self.home('users', 'carplay').is_file(), c)
            self.run_script('uninstall')

    def test_upgrade_of_an_install_from_before_the_service(self):
        self.run_script('install', '--cluster', 'kombi')
        shutil.rmtree(self.p['CLUSTERHUD_HOME'])                                    # as 1.5.3 left the unit
        self.run_script('install')
        self.assertTrue(self.home('users', 'carplay').is_file())
        self.assertEqual(self.home('version').read_text(), '0.1.0\n')

    def test_a_newer_installed_service_is_kept(self):
        self.put_service('0.10.0', b'newer service', users=('other',))
        out = self.run_script('install')
        self.assertIn('left as it is', out)
        self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), b'newer service')
        self.assertEqual(self.home('version').read_text(), '0.10.0\n')                # numbers, not text: 0.10.0 > 0.1.0
        self.assertTrue(self.home('users', 'carplay').is_file())
        self.assertTrue(self.home('users', 'other').is_file())

    def test_the_same_version_is_left_alone(self):
        self.put_service('0.1.0', b'same version')
        self.run_script('install')
        self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), b'same version')

    def test_an_older_service_is_replaced_and_prefs_survive(self):
        self.put_service('0.0.9', users=('other',))
        (self.home('prefs') / 'hud_fill').write_text('3')
        out = self.run_script('install')
        self.assertIn('clusterhud service 0.1.0 installed', out)
        self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), (self.pl / 'libclusterhud-svc.so').read_bytes())
        self.assertEqual(self.home('version').read_text(), '0.1.0\n')
        self.assertEqual((self.home('prefs') / 'hud_fill').read_text(), '3')
        self.assertTrue(self.home('users', 'other').is_file())
        (b,) = self.backups('install')
        self.assertEqual((b / 'libclusterhud-svc.so.replaced').read_bytes(), b'old service')

    def test_numbers_are_compared_as_numbers(self):
        self.svc_version = '0.9.0'
        self.pl = self.payload()
        self.put_service('0.10.0', b'newer')
        self.run_script('install')
        self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), b'newer')
        shutil.rmtree(self.p['CLUSTERHUD_HOME'])
        self.put_service('0.9.0', b'older')
        self.svc_version = '1.0.0'
        self.pl = self.payload()
        self.run_script('install')
        self.assertEqual(self.home('version').read_text(), '1.0.0\n')

    def test_an_unreadable_version_counts_as_lower(self):
        for bad in (None, 'garbage', '1.2', '1.2.3.4', '01.2.3', '', '99999999999.0.0'):
            self.put_service(bad)
            self.run_script('install')
            self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), (self.pl / 'libclusterhud-svc.so').read_bytes(), repr(bad))
            shutil.rmtree(self.p['CLUSTERHUD_HOME'])
            self.run_script('uninstall', rc=None)

    def test_an_unsafe_shipped_version_is_refused(self):
        (self.pl / 'clusterhud.version').write_text('1.2.$(touch x)\n')
        out = self.run_script('install', rc=1)
        self.assertIn('must hold major.minor.patch', out)
        self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())

    def test_the_service_is_a_hard_dependency(self):
        for f in ('libclusterhud-svc.so', 'clusterhud.version'):
            (self.pl / f).unlink()
            out = self.run_script('install', rc=1)
            self.assertIn('No complete plugin', out)
            self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())
            self.assertFalse(self.p['PLUGIN'].exists())
            self.payload()

    def test_dry_run_writes_nothing(self):
        out = self.run_script('install', '--dry-run')
        self.assertIn('clusterhud service 0.1.0', out)
        self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())

    def test_replacing_stops_the_running_old_service_only(self):
        self.put_service('0.0.1')
        svc = self.fake_process('cat', True)
        other = self.fake_process('cat', False)
        out = self.run_script('install')
        self.assertIn('Stopped the running clusterhud service (pid %d)' % svc.pid, out)
        self.assertIsNotNone(svc.wait(timeout=10))
        self.assertIsNone(other.poll())

    def test_the_pid_file_names_the_service_to_stop(self):
        self.put_service('0.0.1')
        pid = self.detached()
        self.pid_file('%d\n' % pid)
        self.exefile(pid, '/bin/cat')
        other = self.fake_process('cat', True)                                      # the old search is not used when the file is there
        out = self.run_script('install')
        self.assertIn('Stopped the running clusterhud service (pid %d)' % pid, out)
        self.assertFalse(self.alive(pid))
        self.assertIsNone(other.poll())

    def test_the_pid_file_without_exefile_on_the_unit_is_enough(self):
        self.put_service('0.0.1')
        pid = self.detached()
        self.pid_file(str(pid))                                                     # no trailing newline, no /proc entry
        self.assertIn('Stopped the running clusterhud service (pid %d)' % pid, self.run_script('install'))
        self.assertFalse(self.alive(pid))

    def test_a_pid_of_another_program_is_left_alone(self):
        self.put_service('0.0.1')
        pid = self.detached()
        self.pid_file('%d\n' % pid)
        self.exefile(pid, '/usr/bin/other')
        out = self.run_script('install')
        self.assertIn('No running clusterhud service was found', out)
        self.assertIn('/usr/bin/other', out)
        self.assertTrue(self.alive(pid))

    def test_a_stale_or_bad_pid_file_stops_nothing(self):
        self.put_service('0.0.1')
        other = self.fake_process('cat', True)
        for text in ('999999\n', 'garbage\n', '', '0\n', '-5\n'):
            self.pid_file(text)
            out = self.run_script('install')
            self.assertIn('its pid file names no running process', out, repr(text))
            self.assertNotIn('Stopped', out)
            self.assertIsNone(other.poll())                                         # no fall-back to the old search either
            shutil.rmtree(self.p['CLUSTERHUD_HOME'])
            self.put_service('0.0.1')

    def test_a_service_that_does_not_end_is_said_to_run_until_restart(self):
        self.put_service('0.0.1')
        pid = self.detached(trap=True)
        self.pid_file('%d\n' % pid)
        out = self.run_script('install')
        self.assertIn('Warning: cannot stop the clusterhud service (pid %d)' % pid, out)
        self.assertIn('until the head unit restarts', out)
        self.assertTrue(self.alive(pid))

    def test_uninstall_as_the_last_app_stops_the_service_by_its_pid_file(self):
        self.run_script('install')
        pid = self.detached()
        self.pid_file('%d\n' % pid)
        self.exefile(pid, '/bin/cat')
        out = self.run_script('uninstall')
        self.assertIn('Stopped the running clusterhud service (pid %d)' % pid, out)
        self.assertFalse(self.alive(pid))
        self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())

    def test_a_service_that_stays_is_not_stopped(self):
        self.put_service('5.0.0')
        svc = self.fake_process('cat', True)
        self.run_script('install')
        self.assertIsNone(svc.poll())

    def test_replacing_without_a_found_service_says_so(self):
        self.put_service('0.0.1')
        self.assertIn('No running clusterhud service was found', self.run_script('install'))

    def test_uninstall_with_another_app_leaves_the_service(self):
        self.put_service('0.0.1', users=('other',))
        (self.home('prefs') / 'hud_colour').write_text('5')
        self.run_script('install')
        svc = self.fake_process('cat', True)
        out = self.run_script('uninstall')
        self.assertIn('clusterhud service kept: still used by other', out)
        self.assertFalse(self.home('users', 'carplay').exists())
        self.assertTrue(self.home('users', 'other').is_file())
        self.assertTrue(self.home('libclusterhud-svc.so').is_file())
        self.assertEqual((self.home('prefs') / 'hud_colour').read_text(), '5')
        self.assertIsNone(svc.poll())

    def test_uninstall_as_the_last_app_removes_the_home_and_stops_the_service(self):
        self.run_script('install')
        (self.home('prefs') / 'hud_fill').write_text('3')
        svc = self.fake_process('cat', True)
        out = self.run_script('uninstall')
        self.assertIn('clusterhud service removed', out)
        self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())
        self.assertIsNotNone(svc.wait(timeout=10))

    def test_uninstall_of_an_install_that_never_registered_leaves_a_shared_home(self):
        self.run_script('install')
        self.home('users', 'carplay').unlink()
        self.put_users = (self.home('users') / 'other').write_text('')
        self.run_script('uninstall')
        self.assertTrue(self.home('users', 'other').is_file())
        self.assertTrue(self.home('libclusterhud-svc.so').is_file())

    def test_uninstall_without_anything_changes_nothing(self):
        self.put_service('0.1.0', users=('other',))
        self.assertIn('Already uninstalled', self.run_script('uninstall'))
        self.assertTrue(self.home('users', 'other').is_file())

    def test_status_shows_version_and_users(self):
        self.assertIn('clusterhud service: not installed', self.run_script('status'))
        self.put_service('0.0.1', users=('other',))
        self.run_script('install')
        out = self.run_script('status')
        self.assertIn('clusterhud service: version 0.1.0 in %s; apps: carplay other' % self.p['CLUSTERHUD_HOME'], out)

    def fail_service_copy(self):
        """The copy of the new service into the home fails, as on a disk with write errors."""
        self.stub('cp', 'case "$1:$2" in "$TEST_ROOT"/plugin/*:*/clusterhud/libclusterhud-svc.so.new) exit 1 ;; esac\n'
                  'exec %s "$@"' % shutil.which('cp'))

    def assert_rolled_back(self, out):
        self.assertIn('Previous files restored', out)
        self.assertNotIn('SUCCESS', out)
        b = self.backups('install')[-1]
        self.assertTrue((b / 'ROLLED_BACK').exists())
        self.assertFalse((b / 'COMMITTED').exists())
        self.assertFalse(self.p['LOCK'].exists())

    def test_a_failed_service_rolls_a_fresh_install_back(self):
        self.fail_service_copy()
        for extra in ((), ('--kind', 'id6', '--mode', 'hud')):
            self.assert_rolled_back(self.run_script('install', *extra, rc=1))
            self.assertFalse(self.p['PLUGIN'].exists())
            self.assertFalse(self.p['SETTINGS'].exists())
            self.assertFalse(self.p['CLUSTERHUD_HOME'].exists())
            self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
            self.assertFalse(self.p['MMIPOD'].is_symlink())

    def test_a_home_that_cannot_be_made_rolls_back_and_is_left_alone(self):
        self.p['CLUSTERHUD_HOME'].write_text('not a folder')
        self.assert_rolled_back(self.run_script('install', rc=1))
        self.assertFalse(self.p['PLUGIN'].exists())
        self.assertEqual(self.p['START_SCREEN'].read_bytes(), START_SCREEN)
        self.assertEqual(self.p['CLUSTERHUD_HOME'].read_text(), 'not a folder')

    def test_a_failed_service_update_keeps_the_earlier_install(self):
        self.run_script('install')
        old = {f: (self.p['PLUGIN'] / f).read_bytes() for f in FILES}
        self.home('users', 'other').write_text('')
        self.svc_version = '0.2.0'
        self.pl = self.payload(b'newer')
        svc = self.fake_process('cat', True)
        service = self.home('libclusterhud-svc.so').read_bytes()
        self.fail_service_copy()
        self.assert_rolled_back(self.run_script('install', rc=1))
        for f in FILES:
            self.assertEqual((self.p['PLUGIN'] / f).read_bytes(), old[f], f)
        self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), service)
        self.assertEqual(self.home('version').read_text(), '0.1.0\n')
        self.assertTrue(self.home('users', 'carplay').is_file())
        self.assertTrue(self.home('users', 'other').is_file())
        self.assertIsNone(svc.poll())                                               # still running

    def test_a_failure_after_the_service_restores_it(self):
        for version in ('0.0.9', '', None):                                         # readable, empty line, no version file
            self.put_service(version, users=('other',))
            (self.home('prefs') / 'hud_fill').write_text('3')
            svc = self.fake_process('cat', True)
            self.assert_rolled_back(self.run_script('install', rc=1, TEST_SYNC_RC=1))
            self.assertEqual(self.home('libclusterhud-svc.so').read_bytes(), b'old service')
            self.assertEqual(self.home('version').read_text() if self.home('version').exists() else None,
                             None if version is None else version + '\n')
            self.assertEqual(sorted(x.name for x in self.home('users').iterdir()), ['other'])
            self.assertEqual(sorted(x.name for x in self.home('prefs').iterdir()), ['hud_fill'])
            self.assertEqual(sorted(x.name for x in self.p['CLUSTERHUD_HOME'].iterdir()),
                             sorted(['libclusterhud-svc.so', 'prefs', 'users'] + ([] if version is None else ['version'])))
            self.assertIsNone(svc.poll())
            shutil.rmtree(self.p['CLUSTERHUD_HOME'])


def hmi_patterns(script=SOURCE):
    s = Path(script).read_text()
    head = "hmi_patterns() {\n    cat <<'EOF'\n"
    start = s.index(head) + len(head)
    return s[start:s.index('EOF\n}\n', start)].splitlines()


def scanner(script=SOURCE):
    """The installer's hmi_patterns and hmi_scan functions, to source on their own."""
    lines, out, on, sc = Path(script).read_text().splitlines(), [], False, False
    for l in lines:
        on = on or l.startswith('hmi_patterns() {')
        if on:
            out.append(l)
        sc = sc or l.startswith('hmi_scan() {')
        if sc and l == '}':
            break
    return '\n'.join(out) + '\n'


def b_word(at, to, op='ea'):
    return '%s%06x' % (op, ((to - at - 8) // 4) & 0xffffff)


def synth_hmi(omit=(), twice=(), base=0x10000, pressed='8'):
    """A made-up HmiMain3D: every "find" window of the installer's patterns laid out once (no firmware), the masked words filled
    in so that the values are known. Returns the ELF bytes and the build.tab lines (without hmi) the scanner must print. pressed: the
    register the controller send's code uses for "pressed" (a token with a single masked digit), r8 as in 006 / 1703 by default."""
    finds, patches = {}, []
    for l in hmi_patterns():
        f = l.split()
        if f and f[0] == 'find':
            to = [t for t in f[4:] if t.startswith('to:')]
            finds[f[1]] = (int(f[2]), [t for t in f[4:] if not t.startswith('to:')], to[0].split(':')[1:] if to else None)
        elif f and f[0] == 'patch':
            patches.append(f[1:])
    # windows that are the same code in the real builds (ctl lies inside tB) are overlaid where all their words agree
    cells, anchor, filled = {}, {}, {}
    fields = {'touch': (10, 0x24), 'tdfirst': (0, 0x10), 'tdend': (0, 0x14)}

    def fits(a, b):
        return all(x == '.' or y == '.' or x == y for x, y in zip(a, b))

    def merge(a, b):
        return ''.join(y if x == '.' else x for x, y in zip(a, b))

    def lay(name, decoy=False):
        idx, toks, _ = finds[name]
        top = max(cells) + 1 if cells else 0
        best, start = 0, top + 4                                  # appended after a gap no pattern matches
        if not decoy:
            for p in range(0, top):
                if all(cells.get(p + k) is None or fits(cells[p + k], t) for k, t in enumerate(toks)):
                    shared = sum(1 for k, t in enumerate(toks) if p + k in cells and '.' not in t and '.' not in cells[p + k])
                    if shared > best and shared >= 3:
                        best, start = shared, p
        for k in range(top, start):
            cells[k] = 'ffffffff'
        for k, t in enumerate(toks):
            cells[start + k] = merge(cells[start + k], t) if start + k in cells else t
        if not decoy:
            anchor[name] = base + 4 * (start + idx)
            filled[name] = (start, idx)

    for name in sorted(finds, key=lambda n: -len(finds[n][1])):  # the longest first: shorter ones overlay them
        if name not in omit:
            lay(name)
        if name in twice:
            lay(name, decoy=True)
    def fill(t):
        return t.replace('.', pressed) if t.count('.') == 1 else t.replace('.', '0')

    words = [int(fill(cells.get(k, 'ffffffff')), 16) for k in range(max(cells) + 1)]
    for name, (k, v) in fields.items():
        if name in filled:
            s0, idx = filled[name]
            words[s0 + idx + k] = (words[s0 + idx + k] & 0xfffff000) | v
    calls = {}
    for name in ('ctl', 'play'):                                 # the calls: a BL to a place of our choice
        if name in anchor:
            calls[name] = anchor[name] + 0x40000
            s, idx = filled[name]
            words[s + idx] = int(b_word(anchor[name], calls[name], 'eb'), 16)
    for name, (idx, toks, to) in finds.items():                  # a branch that must go to another anchor
        if to and name in anchor and to[1] in anchor:
            s, i = filled[name]
            k = int(to[0])
            words[s + k] = int(b_word(base + 4 * (s + k), anchor[to[1]]), 16)
    text = struct.pack('<%dI' % len(words), *words)
    hdr = bytearray(52)
    hdr[:7] = b'\x7fELF\x01\x01\x01'
    struct.pack_into('<HHIIIIIHHHHHH', hdr, 16, 2, 40, 1, base, 52, 0, 0, 52, 32, 1, 0, 0, 0)
    ph = struct.pack('<8I', 1, 0x1000, base, base, len(text), len(text), 5, 0x1000)
    elf = bytes(hdr) + ph + bytes(0x1000 - 52 - 32) + text
    word_at = lambda a: words[(a - base) // 4]
    if any(n not in anchor for n in ('touch', 'tdfirst', 'tdend', 'ctl', 'play')):
        return elf, None
    fs = all(p[1] in anchor for p in patches if p[0] == 'fs')
    tilt = all(p[1] in anchor for p in patches if p[0] == 'tilt')
    out = ['touchFn %x' % anchor['touch'], 'ctlSetFn %x' % calls['ctl'], 'ctlProxy 4e60', 'playFn %x' % calls['play'], 'playObj 52b0',
           'tdFirst 10', 'tdEnd 14', 'tdTime 20', 'tdOrigin 24', 'pbw %d' % (1 if fs else 2), 'pbwBmw %d' % (1 if fs else 2), 'ini 1']
    for g, an, off, new, mode in patches:
        if (g == 'fs' and not fs) or (g == 'tilt' and not tilt):
            continue
        a = anchor[an] + int(off, 16)
        o = '%08x' % word_at(a)
        if mode == 'imm24':
            new = new[:2] + o[2:]
        elif mode.startswith('b:'):
            other, d = mode[2:].split('+')
            new = b_word(a, anchor[other] + int(d, 16), new[:2])
        elif mode[:1] == 'r':
            d, at = int(mode[1]), mode[3:].split('+')
            reg = '%08x' % word_at(anchor[at[0]] + int(at[1], 16))
            new = new[:d - 1] + reg[7] + new[d:]
        out.append('%s %x %s %s' % (g, a, o, new))
    if not tilt:
        out.append('# tilt: not found (knob tilts off)')
    if not fs:
        out.append('# fs: no CARPLAY_FULLSCREEN flag code (full screen by the layout only)')
    return elf, out


class HmiScanTest(unittest.TestCase):
    """hmi_scan (od + awk) on made-up HmiMain3D files built from its own patterns, and on the real builds when they are given."""
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='cpa-scan-')
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)
        (self.dir / 'scan.sh').write_text(scanner())

    def scan(self, elf_bytes=None, path=None, rc=0):
        if path is None:
            path = self.dir / 'HmiMain3D'
            path.write_bytes(elf_bytes)
        if getattr(self, 'EXE', False):           # the scan through carplay-advanced.exe's own od and awk
            w = self.dir / 'scan-exe.sh'
            w.write_text((self.dir / 'scan.sh').read_text() + 'hmi_scan "$1" "HMI test build"\n')
            res = subprocess.run([exe_path(), str(path)], env=dict(os.environ, CPA_SCRIPT=str(w)), capture_output=True, timeout=600)
        else:
            res = subprocess.run(['/bin/sh', '-c', '. "$1"; hmi_scan "$2" "HMI test build"', 'sh', str(self.dir / 'scan.sh'), str(path)],
                                 capture_output=True, timeout=600)
        self.assertEqual(res.returncode, rc, res.stderr.decode())
        return res.stdout.decode().splitlines(), res.stderr.decode()

    def test_all_found(self):
        elf, want = synth_hmi()
        out, _ = self.scan(elf)
        self.assertEqual(out[0], 'hmi HMI test build')
        self.assertEqual(out[1:], want)
        self.assertTrue(any(l.startswith('fs ') for l in out) and any(l.startswith('tilt ') for l in out))

    def test_pressed_register_r7(self):
        """Issue #9 (1903-490 Build 41): the controller send keeps "pressed" in r7, where 006 and 1703 use r8. ctl and tB are still
        found, and the two tilt words that store it use r7 too."""
        for reg in '87':
            elf, want = synth_hmi(pressed=reg)
            out, _ = self.scan(elf)
            self.assertEqual(out[1:], want, reg)
            tilt = [l.split() for l in out if l.startswith('tilt ')]
            self.assertEqual(len(tilt), 19)
            news = [t[3] for t in tilt]
            self.assertIn('978d%s10c' % reg, news)               # strls rX, [sp, ip, lsl #2]: the direction field
            self.assertIn('01a0500%s' % reg, news)               # moveq r5, rX: the Voice field
            other = '7' if reg == '8' else '8'
            self.assertNotIn('978d%s10c' % other, news)
            self.assertNotIn('01a0500%s' % other, news)
            self.assertTrue(any(l.startswith('ctlSetFn ') for l in out))

    def test_branch_constraint_picks_the_right_copy(self):
        elf, want = synth_hmi(twice=('tC',))                     # a second tC window whose branch goes elsewhere
        self.assertEqual(self.scan(elf)[0][1:], want)

    def test_without_fullscreen_code_and_tilts(self):
        elf, want = synth_hmi(omit=('f3', 'tC'))
        out, _ = self.scan(elf)
        self.assertEqual(out[1:], want)
        self.assertIn('pbw 2', out)
        self.assertFalse([l for l in out if l.startswith(('fs ', 'tilt '))])

    def test_missing_or_twice_is_not_found(self):
        elf, _ = synth_hmi(omit=('play',))                      # (ctl is inside tB's window, as in the real builds)
        self.assertIn('not found: play', self.scan(elf, rc=1)[1])
        elf, _ = synth_hmi(twice=('touch',))
        self.assertIn('not found: touch', self.scan(elf, rc=1)[1])

    def test_not_an_elf(self):
        self.assertIn('not a little-endian ELF32', self.scan(b'HmiMain3D 006', rc=1)[1])

    @unittest.skipUnless(os.environ.get('CPA_HMI_006') and os.environ.get('CPA_HMI_1703'),
                         'CPA_HMI_006 / CPA_HMI_1703: the plain HmiMain3D of 006_017_006 and 1703 Build 139')
    def test_known_builds(self):
        table = {}
        s = SOURCE.read_text()
        for l in s[s.index('supported_table() {'):].splitlines()[2:]:
            if l == 'EOF':
                break
            f = l.split()
            if len(f) == 3 and f[1] == 'scan':
                table[f[0]] = f[2]
        for env, build, name in (('CPA_HMI_006', '006_017_006', 'ID5_1803-510-1749MA_Build_71'),
                                 ('CPA_HMI_1703', '1703 Build 139', 'ID5_1703-490-1650ZD_Build_139')):
            out, _ = self.scan(path=os.environ[env])
            want = subprocess.run(['python3', str(HERE / 'tools/hmipatterns.py'), '--expect', build], capture_output=True,
                                  check=True).stdout.decode().splitlines()
            body = [l for l in out[1:] if not l.startswith('#')]
            self.assertEqual(body, want, build)
            self.assertEqual(sha(('\n'.join(body) + '\n').encode()), table[name], build)


class HmiScan1903Test(unittest.TestCase):
    """Issue #9: the scan of the F25 X3's HmiMain3D (1903-490-1837J Build 41, sha256 027cf939...), against the owner's static
    analysis of the stock file. Only with CPA_HMI_1903 (never commit that file)."""
    setUp, scan = HmiScanTest.setUp, HmiScanTest.scan

    @unittest.skipUnless(os.environ.get('CPA_HMI_1903'), 'CPA_HMI_1903: the plain HmiMain3D of 1903-490-1837J Build 41')
    def test_1903(self):
        out, _ = self.scan(path=os.environ['CPA_HMI_1903'])
        v = dict(l.split(' ', 1) for l in out if l and not l.startswith(('#', 'tilt ', 'fs ', 'hmi ')))
        self.assertEqual({k: v[k] for k in ('touchFn', 'ctlSetFn', 'ctlProxy', 'playFn', 'playObj', 'tdFirst', 'tdEnd', 'tdTime',
                                            'tdOrigin', 'pbw')},
                         dict(touchFn='44d53c', ctlSetFn='2137d88', ctlProxy='4e60', playFn='2137ce8', playObj='52b0', tdFirst='4',
                              tdEnd='8', tdTime='14', tdOrigin='18', pbw='2'))
        tilt = {int(t[1], 16): (t[2], t[3]) for t in (l.split() for l in out if l.startswith('tilt '))}
        self.assertEqual(len(tilt), 19)
        tA, tB, tC = 0x44ea14, 0x44ebb4, 0x44f2ac
        self.assertTrue({tA, tA + 4, tA + 8, tB, tB + 0x30, tB + 0x54, tB + 0x7c, tC} <= set(tilt))
        self.assertEqual(tilt[tB + 0x10][0], 'e58d7000')                # str r7, [sp]: the original the patch replaces
        self.assertEqual(tilt[tB + 0x1c][1], '978d710c')
        self.assertEqual(tilt[tB + 0x24][1], '01a05007')
        self.assertEqual(tilt[tC][1], 'ea' + b_word(tC, tB + 0x40)[2:])
        self.assertFalse([l for l in out if l.startswith('fs ')])
        # since 1.2.11 a known build (issue #10): its scan row is this output's hash; kBuilds adds the flag code the scan misses
        rows = [l.split() for l in SOURCE.read_text().splitlines() if l.startswith('ID5_1903-490-1837J_Build_41 ')]
        want = [r[2] for r in rows if r[1] == 'scan']
        body = [l for l in out[1:] if not l.startswith('#')]
        self.assertEqual([sha(('\n'.join(body) + '\n').encode())], want)



class HmiScan1807Test(unittest.TestCase):
    """ghackt/Carplay-advanced-installer issue #2: the scan of the BMW F11's HmiMain3D (1807-490-1809H Build 29, sha256
    5e74cde5...) must give exactly kBuilds' values, flag code included. Only with CPA_HMI_1807 (never commit that file)."""
    setUp, scan = HmiScanTest.setUp, HmiScanTest.scan

    @unittest.skipUnless(os.environ.get('CPA_HMI_1807'), 'CPA_HMI_1807: the plain HmiMain3D of 1807-490-1809H Build 29')
    def test_1807(self):
        out, _ = self.scan(path=os.environ['CPA_HMI_1807'])
        v = dict(l.split(' ', 1) for l in out if l and not l.startswith(('#', 'tilt ', 'fs ', 'hmi ')))
        self.assertEqual({k: v[k] for k in ('touchFn', 'ctlSetFn', 'ctlProxy', 'playFn', 'playObj', 'tdFirst', 'tdEnd', 'tdTime',
                                            'tdOrigin', 'pbw', 'pbwBmw')},
                         dict(touchFn='43ef54', ctlSetFn='1fd9fe4', ctlProxy='4e60', playFn='1fd9f44', playObj='52b0', tdFirst='4',
                              tdEnd='8', tdTime='14', tdOrigin='18', pbw='1', pbwBmw='1'))
        tilt = [l.split()[1:] for l in out if l.startswith('tilt ')]
        words = json.loads((HERE / 'src' / 'tilt_1807.json').read_text())['words']
        self.assertEqual(tilt, [[w['addr'][2:], w['orig'], w['new']] for w in words])
        fs = [tuple(int(x, 16) for x in l.split()[1:]) for l in out if l.startswith('fs ')]
        cpm = (HERE / 'src' / 'cpm.cpp').read_text()
        block = cpm[cpm.index('const Word kFsCode1807[] = {'):]
        want = [tuple(int(x, 16) for x in t) for t in re.findall(r'\{ (0x[0-9a-f]+), (0x[0-9a-f]+), (0x[0-9a-f]+) \}', block[:block.index('};')])]
        self.assertEqual(fs, want)
        rows = [l.split() for l in SOURCE.read_text().splitlines() if l.startswith('ID5_1807-490-1809H_Build_29 ')]
        body = [l for l in out[1:] if not l.startswith('#')]
        self.assertEqual([sha(('\n'.join(body) + '\n').encode())], [r[2] for r in rows if r[1] == 'scan'])



class ExeBuildTest(unittest.TestCase):
    """The committed carplay-advanced.exe is the build of tools/winexe (checked with the Go version it was built with)."""
    def test_exe_is_built_from_the_source(self):
        go = shutil.which('go')
        if not go:
            self.skipTest('no Go')
        ver, want = (HERE / 'tools/winexe/BUILT_WITH').read_text().split()
        have = subprocess.run([go, 'env', 'GOVERSION'], capture_output=True, text=True).stdout.strip()
        self.assertEqual(sha((HERE / 'carplay-advanced.exe').read_bytes()), want)
        if have != ver:
            self.skipTest('Go %s here, built with %s' % (have, ver))
        out = Path(tempfile.mkdtemp(prefix='cpa-exe-')) / 'carplay-advanced.exe'
        env = dict(os.environ, GOOS='windows', GOARCH='amd64', CGO_ENABLED='0')
        subprocess.run([go, 'build', '-trimpath', '-buildvcs=false', '-ldflags', '-s -w -buildid=', '-o', str(out), '.'],
                       cwd=HERE / 'tools/winexe', env=env, check=True, capture_output=True, timeout=600)
        self.assertEqual(sha(out.read_bytes()), want, 'carplay-advanced.exe is stale: run tools/winexe/build.sh')

    def test_no_variable_names_differ_only_by_case(self):
        # carplay-advanced.exe's shell (mvdan.cc/sh v3) matches variable names without case on Windows: `read -r kind path`
        # overwrote KIND and PATH there (issue #76). Text of here-documents (scripts written out for the head unit) is not ours.
        lines, out, end = (HERE / "carplay-advanced.sh").read_text().split('\n'), [], None
        for ln in lines:
            if end is not None:
                if ln.strip() == end:
                    end = None
                continue
            m = re.search(r"<<-?\s*['\"]?(\w+)['\"]?", ln)
            if m and not ln.lstrip().startswith('#'):
                end = m.group(1)
            out.append(ln.split(' #')[0] if not ln.lstrip().startswith('#') else '')
        code = '\n'.join(out)
        names = set(re.findall(r'(?:^|[\s;&|({])([A-Za-z_]\w*)\+?=', code, re.M))
        names |= set(re.findall(r'\bfor\s+([A-Za-z_]\w*)\s+in\b', code))
        for m in re.finditer(r'\bread\s+-r\s+([A-Za-z_]\w*(?:[ \t]+[A-Za-z_]\w*)*)', code):
            names |= set(m.group(1).split())
        names |= set(re.findall(r'\$\{?([A-Za-z_]\w*)', code)) | {'PATH', 'HOME', 'TEMP', 'TMP', 'USERPROFILE', 'PATHEXT'}
        folded = {}
        for n in names:
            folded.setdefault(n.upper(), set()).add(n)
        clashes = sorted(sorted(v) for v in folded.values() if len(v) > 1)
        self.assertEqual(clashes, [])


class ExeSshTest(Base, unittest.TestCase):
    """carplay-advanced.exe end to end with its own SSH client, against an SSH server that offers only the head unit's old
    algorithms (tools/winexe/internal/fakeunit) and runs each command through the test's stand-in head unit."""
    def setUp(self):
        super().setUp()
        exe_path()
        unit = Path(_EXE[0]).parent / 'fakeunit'
        if not unit.exists():
            subprocess.run([shutil.which('go'), 'build', '-o', str(unit), './internal/fakeunit'], cwd=HERE / 'tools/winexe', check=True,
                           capture_output=True, timeout=600)
        self.logins = self.root / 'logins'
        self.unit_bin, self.port = unit, None
        self.home = self.root / 'home'
        self.home.mkdir()

    def start_unit(self, env):
        # the head unit's environment (TEST_* switches of the stand-ins) is the server's: set when it starts
        unit = subprocess.Popen([str(self.unit_bin), '-password', 'pw & for tests', '-exec', str(self.bin / 'ssh'), '-logins',
                                 str(self.logins)], stdout=subprocess.PIPE, env=env)
        self.addCleanup(unit.wait)
        self.addCleanup(unit.kill)
        self.port = unit.stdout.readline().decode().strip()

    def exe(self, *args, rc=0, **env):
        e = dict(self.env, HOME=str(self.home), CPA_SCRIPT=str(self.script), CPA_HOST_CMDS='nc', **{k: str(v) for k, v in env.items()})
        if self.port is None:
            self.start_unit(e)
        e['CPA_SSH_OPTS'] = '-p ' + self.port
        res = subprocess.run([exe_path(), *args, '--host', 'root@127.0.0.1'], env=e, capture_output=True, timeout=60)
        out = res.stdout.decode() + res.stderr.decode()
        self.assertEqual(res.returncode, rc, out)
        return out

    def test_install_status_uninstall(self):
        out = self.exe('install')
        self.assertIn('Uploaded plugin/', out)
        self.assertIn('Done: CarPlay Advanced Settings is installed', out)
        self.assert_plugin()
        self.assertEqual(self.logins.read_text().splitlines(), ['login'])                 # one login for the whole run
        self.assertIn('ssh-rsa ', (self.home / '.ssh/known_hosts').read_text())          # host key recorded (accept-new)
        self.assertTrue(list((self.root / 'BACKUP').glob('*-install/installer-output.log')))
        out = self.exe('status')
        self.assertIn('Plugin', out)
        out = self.exe('uninstall')
        self.assertFalse(self.p['PLUGIN'].exists(), out)
        self.assertEqual(len(self.logins.read_text().splitlines()), 3)

    def test_unconfirmed_restart_is_a_note_not_an_error(self):
        self.script.write_text(self.script.read_text().replace('REBOOT_CONFIRM_S=75', 'REBOOT_CONFIRM_S=2'))
        t = time.time()
        out = self.exe('install', '--restart-hmi', rc=3, TEST_RESTART_SILENT='1')
        self.assertLess(time.time() - t, 25)                                              # the silent restart is given up on
        self.assertIn('did not confirm the restart in 2 s', out)
        self.assertNotIn('ERROR', out)

    def test_restart_after_install(self):
        out = self.exe('install', '--restart-hmi')
        self.assertIn('The head unit is restarting', out)

    def on_terminal(self, args, answers, **env):
        """Runs the program on a pseudo-terminal (its controlling terminal: /dev/tty), answering each prompt once."""
        import pty, fcntl, termios, select
        e = dict(self.env, HOME=str(self.home), CPA_SCRIPT=str(self.script), CPA_HOST_CMDS='nc', **env)
        self.start_unit(e)
        e['CPA_SSH_OPTS'] = '-p ' + self.port
        master, slave = pty.openpty()

        def ctty():
            os.setsid()
            fcntl.ioctl(0, termios.TIOCSCTTY, 0)
        proc = subprocess.Popen([exe_path(), *args], env=e, stdin=slave, stdout=slave, stderr=slave, preexec_fn=ctty)
        os.close(slave)
        out, answered, t = b'', [], time.time()
        while time.time() - t < 50:
            r, _, _ = select.select([master], [], [], 0.5)
            if r:
                try:
                    chunk = os.read(master, 65536)
                except OSError:
                    break
                if not chunk:
                    break
                out += chunk
            for q, a in answers:
                if q.encode() in out and q not in answered:
                    answered.append(q)
                    os.write(master, a.encode())
            if proc.poll() is not None and not r:
                break
        if proc.poll() is None:
            proc.kill()
        proc.wait(timeout=10)
        os.close(master)
        return proc.returncode, out.decode(errors='replace'), answered

    def test_questions_on_a_terminal(self):
        """On a terminal: colours, and the questions read from /dev/tty (the console on Windows), each answer only once."""
        rc, text, answered = self.on_terminal(['install', '--host', 'root@127.0.0.1'],
                                              [('Proceed with the installation?', 'y\n'), ('Restart the head unit now?', 'n\n')])
        self.assertEqual(rc, 0, text)
        self.assertEqual(len(answered), 2, text)
        self.assertIn('\x1b[1m', text)                                                   # colours on a terminal
        self.assertIn('Done: CarPlay Advanced Settings is installed', text)
        self.assertIn('Not restarted. Later: carplay-advanced.exe restart', text)
        self.assert_plugin()

    def test_double_click_menu(self):
        """Started from Explorer (no arguments, its own console): a menu, then Enter to close the window."""
        self.script.write_text(self.script.read_text().replace('SSH_HOST=root@169.254.199.99', 'SSH_HOST=root@127.0.0.1'))
        rc, text, answered = self.on_terminal([], [('Choose 1-8:', '3\n'), ('Press Enter to close', '\n')], CPA_DOUBLE_CLICK='1')
        self.assertEqual(rc, 0, text)
        self.assertIn('(status, root@127.0.0.1)', text)
        self.assertEqual(len(answered), 2, text)

    def test_wrong_password(self):
        self.script.write_text(self.script.read_text().replace("SSH_PASSWORD='pw & for tests'", "SSH_PASSWORD='nope'"))
        out = self.exe('status', rc=1)
        self.assertIn('Cannot connect to root@127.0.0.1', out)


_EXE = []


def exe_path():
    """tools/winexe built for this computer (once per test run), or the test is skipped without Go."""
    if not _EXE:
        go = shutil.which('go')
        if not go:
            raise unittest.SkipTest('no Go: carplay-advanced.exe is not built')
        out = Path(tempfile.mkdtemp(prefix='cpa-exe-')) / 'carplay-advanced'
        subprocess.run([go, 'build', '-o', str(out), '.'], cwd=HERE / 'tools/winexe', check=True, capture_output=True, timeout=600)
        _EXE.append(str(out))
    return _EXE[0]


def per_shell(cls):
    """One test class per shell (/bin/sh and ksh)."""
    out = {}
    for sh in SHELLS:
        name = '%s_%s' % (cls.__name__, os.path.basename(sh))
        out[name] = type(name, (cls, unittest.TestCase), {'SHELL': sh})
    return out


globals().update(per_shell(InstallTest))
globals().update(per_shell(UninstallStatusTest))
globals().update(per_shell(FromComputerTest))
# the computer side through the Windows program's interpreter (the head unit side stays /bin/sh)
FromComputerExeTest = type('FromComputerExeTest', (FromComputerTest, unittest.TestCase), {'EXE': True, 'RUN_AS': 'carplay-advanced.exe'})
HmiScanExeTest = type('HmiScanExeTest', (HmiScanTest,), {'EXE': True})
globals().update(per_shell(ClusterTest))
globals().update(per_shell(ServiceTest))
globals().update(per_shell(UpdateTest))
globals().update(per_shell(AddonInstallTest))
del AddonInstallTest, InstallTest, UninstallStatusTest, FromComputerTest, ClusterTest, ServiceTest, UpdateTest

if __name__ == '__main__':
    unittest.main()
