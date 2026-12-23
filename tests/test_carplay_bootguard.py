"""The bootloop guard in the CarPlayMenu plugin's boot.sh: failed boots in a row (boot_pending left over) -> safe mode at 3, never the
plugin disabled; a good boot (the plugin deleted boot_pending) or a restart asked for (restart_asked) resets the count; every decision
in boot_guard.log on the disk. Runs the real boot.sh with ksh
on folders in a temp dir (CPM_DIR / CPM_PLUGIN_DIR / CPM_LOG); no switch files, so it makes no links."""
import os
import shutil
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

BOOT = Path(__file__).resolve().parents[1] / 'plugin/boot.sh'
KSH = shutil.which('ksh')


@unittest.skipUnless(KSH, 'no ksh')
class BootGuard(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.d = self.tmp / 'carplaymenu'
        self.pl = self.tmp / 'Plugins/CarPlayMenu'
        self.d.mkdir()
        self.pl.mkdir(parents=True)
        (self.pl / 'CarPlayMenu.manifest').write_text('m')
        self.log = self.tmp / 'log'
        self.pps = self.tmp / 'routeguidance'

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def boot(self, good=False, hmi_running=False, mmipod_running=False, pidin_fails=False):
        """One boot: boot.sh, then (good) the plugin deleting boot_pending after its minute. hmi_running: a fake pidin that lists
        HmiMain3D (boot.sh run by the installer on a running unit)."""
        env = dict(os.environ, CPM_DIR=str(self.d), CPM_PLUGIN_DIR=str(self.pl), CPM_LOG=str(self.log), CPM_ROUTE_PPS=str(self.pps),
                   CPM_HUD_STABLE_S='2', CPM_HUD_STEP_S='1', CPM_HUD_GIVEUP_S='5')     # the turn-by-turn watcher, in seconds
        bin_ = self.tmp / 'bin'
        bin_.mkdir(exist_ok=True)
        # HmiMain3D: listed when hmi_running, else from the file hmi_up once a test writes it (the HMI coming up after boot.sh);
        # hmi_up "crash" gives a new process id at every call (an HMI that keeps restarting)
        up = self.tmp / 'hmi_up'
        hmi = ('echo "12345 HmiMain3D"' if hmi_running else
               'if [ -f %s ]; then read p < %s; if [ "$p" = crash ]; then n=0; [ -f %s.n ] && read n < %s.n; n=$((n+1)); '
               'echo $n > %s.n; p=$((1000+n)); fi; echo " pid tid name"; echo "$p 1 /hmi/bin/HmiMain3D 10r CONDVAR"; fi'
               % ((up,) * 5))
        body = 'exit 1\n' if pidin_fails else 'case "$2" in\nHmiMain3D) %s ;;\nmm-ipod) %s ;;\nesac\n' % (
            hmi, 'echo "54321 mm-ipod"' if mmipod_running else ':')
        (bin_ / 'pidin').write_text('#!/bin/sh\n' + body)
        (bin_ / 'pidin').chmod(0o755)
        env['PATH'] = f'{bin_}:{env["PATH"]}'
        subprocess.run([KSH, str(BOOT)], env=env, check=True)
        if good:
            (self.d / 'boot_pending').unlink(missing_ok=True)

    def strikes(self):
        return int((self.d / 'boot_strikes').read_text())

    def safe(self):
        return (self.d / 'safe_mode').exists()

    def enabled(self):
        return (self.pl / 'CarPlayMenu.manifest').exists()

    def test_good_boots_never_trip(self):
        for _ in range(5):
            self.boot(good=True)
        self.assertEqual(self.strikes(), 0)
        self.assertFalse(self.safe())
        self.assertTrue(self.enabled())

    def test_one_failed_boot_changes_nothing(self):
        self.boot()                 # failed (boot_pending left)
        self.boot(good=True)
        self.assertEqual(self.strikes(), 1)
        self.boot(good=True)
        self.assertEqual(self.strikes(), 0)
        self.assertFalse(self.safe())
        self.assertTrue(self.enabled())

    def test_three_failed_boots_safe_mode(self):
        for _ in range(3):
            self.boot()
        self.assertFalse(self.safe())
        self.boot(good=True)        # sees the 3rd failure
        self.assertTrue(self.safe())
        self.assertTrue(self.enabled())
        self.assertIn('SAFE MODE', self.log.read_text())
        self.boot(good=True)        # safe mode is sticky across good boots
        self.assertTrue(self.safe())

    def test_failing_in_safe_mode_keeps_plugin(self):
        (self.d / 'safe_mode').write_text('1')
        for _ in range(7):
            self.boot()
        self.assertTrue(self.enabled())
        self.assertFalse((self.pl / 'CarPlayMenu.manifest.disabled').exists())
        self.assertTrue(self.safe())
        self.assertIn('still failing in safe mode', (self.d / 'boot_guard.log').read_text())

    def test_restart_asked_resets_the_count(self):
        # boot_pending left over (the plugin could not delete it), but the restart was asked for: not a failed boot
        self.boot()
        self.boot()
        (self.d / 'restart_asked').write_text('1')
        self.boot()
        self.assertEqual(self.strikes(), 0)
        self.assertFalse((self.d / 'restart_asked').exists())
        for _ in range(5):          # five Restarts in a row, each within the first minute
            (self.d / 'restart_asked').write_text('1')
            self.boot()
        self.assertEqual(self.strikes(), 0)
        self.assertFalse(self.safe())
        self.assertIn('restart asked for', (self.d / 'boot_guard.log').read_text())

    def test_guard_log_on_disk_is_kept_short(self):
        for _ in range(100):
            self.boot()
        log = (self.d / 'boot_guard.log').read_text().splitlines()
        self.assertLessEqual(len(log), 80)
        self.assertTrue((self.d / 'boot_guard.log.old').exists())
        self.assertIn('boots in a row', log[-1])
        self.assertIn(' @ ', log[-1])

    def test_restart_to_apply_is_not_a_failure(self):
        # the plugin's onRestart deletes boot_pending and safe_mode before rebooting
        (self.d / 'safe_mode').write_text('1')
        self.boot()
        (self.d / 'boot_pending').unlink()
        (self.d / 'safe_mode').unlink()
        self.boot(good=True)
        self.assertEqual(self.strikes(), 0)
        self.assertFalse(self.safe())

    def test_run_while_hmi_is_up_is_not_a_boot(self):
        self.boot(good=True)        # a good boot: count 0, boot_pending gone after the plugin's minute
        self.boot(hmi_running=True)  # the installer's relink
        self.assertFalse((self.d / 'boot_pending').exists())
        self.assertEqual(self.strikes(), 0)
        self.assertIn('not a boot', self.log.read_text())
        self.boot(good=True)
        self.assertEqual(self.strikes(), 0)

    def wait_for(self, text, limit=15):
        end = time.time() + limit
        while time.time() < end:
            if self.log.exists() and text in self.log.read_text():
                return
            time.sleep(0.2)
        self.fail('not in the log: ' + text)

    def test_hud_only_good_boot_by_its_own_watcher(self):
        # the turn-by-turn install: the menu may never start, so boot.sh's watcher deletes boot_pending once the HMI ran long enough
        (self.pl / 'hud_only').write_text('1')
        self.boot()
        self.assertTrue((self.d / 'boot_pending').exists())
        self.assertIn('a good boot once the HMI runs 2 s', self.log.read_text())
        (self.tmp / 'hmi_up').write_text('777\n')
        self.wait_for('the HMI ran 2 s, this boot counts as good')
        self.assertFalse((self.d / 'boot_pending').exists())
        (self.tmp / 'hmi_up').unlink()      # the next boot: the HMI not up yet
        self.boot()
        self.assertEqual(self.strikes(), 0)
        self.assertFalse(self.safe())

    def test_hud_only_three_failed_boots_safe_mode(self):
        # the HMI never runs (a watchdog reset before it, every time): boot_pending stays, three in a row -> safe mode, no links
        (self.pl / 'hud_only').write_text('1')
        for i in range(3):
            self.boot()
            self.wait_for('stays marked' if i == 0 else 'failed boots in a row: %d' % i)
        self.assertFalse(self.safe())
        self.boot()
        self.assertTrue(self.safe())
        self.assertIn('SAFE MODE', (self.d / 'boot_guard.log').read_text())
        self.assertIn('safe mode: no links', self.log.read_text())
        self.assertTrue(self.enabled())

    def test_hud_only_hmi_that_keeps_restarting_is_a_failed_boot(self):
        # a new process id at every look: never the same one for 2 s, so the boot stays marked
        (self.pl / 'hud_only').write_text('1')
        self.boot()
        (self.tmp / 'hmi_up').write_text('crash\n')
        self.wait_for('did not run 2 s in 5 s: this boot stays marked')
        self.assertTrue((self.d / 'boot_pending').exists())
        (self.tmp / 'hmi_up').unlink()
        self.boot()
        self.assertEqual(self.strikes(), 1)

    def test_hud_only_restart_asked_is_not_a_failure(self):
        (self.pl / 'hud_only').write_text('1')
        self.boot()
        (self.d / 'restart_asked').write_text('1')
        self.boot()
        self.assertEqual(self.strikes(), 0)

    def test_garbage_count(self):
        (self.d / 'boot_strikes').write_text('x\n')
        self.boot()
        self.boot(good=True)
        self.assertEqual(self.strikes(), 1)

    def test_early_start_needs_no_pipe_manager(self):
        # QNX ksh exits even inside an if when a pipe cannot be created before the guard.
        early = BOOT.read_text().split('# Bootloop guard.', 1)[0]
        for line in early.splitlines():
            code = line.split('#', 1)[0].replace('||', '')
            self.assertNotIn('|', code)
            self.assertNotIn('$(', code.replace('$((', ''))

    def test_boot_removes_legacy_route(self):
        self.pps.write_text('@routeguidance\nroute_state:n:1\n')
        self.boot()
        self.assertFalse(self.pps.exists())

    def test_session_links_removed_only_before_processes_start(self):
        link = Path(str(self.pps) + '.carplaymenu.123')
        link.symlink_to('/nonexistent/old-ram-object')
        self.boot(mmipod_running=True)
        self.assertTrue(link.is_symlink())
        self.boot(pidin_fails=True)
        self.assertTrue(link.is_symlink())
        self.boot()
        self.assertFalse(link.is_symlink())

    def test_live_relink_keeps_route(self):
        self.pps.write_text('@routeguidance\nroute_state:n:1\n')
        self.boot(hmi_running=True)
        self.assertIn('route_state:n:1', self.pps.read_text())

    def test_relink_with_mm_ipod_keeps_route(self):
        self.pps.write_text('@routeguidance\nroute_state:n:1\n')
        self.boot(mmipod_running=True)
        self.assertIn('route_state:n:1', self.pps.read_text())

    def test_unknown_process_state_keeps_route(self):
        self.pps.write_text('@routeguidance\nroute_state:n:1\n')
        self.boot(pidin_fails=True)
        self.assertIn('route_state:n:1', self.pps.read_text())

@unittest.skipUnless(KSH, 'no ksh')
class ProducerAlias(unittest.TestCase):
    """boot.sh puts clusterhud's producer address on vlan73 for the Ethernet cluster's picture-in-picture (cluster kombi / both), once
    vlan73 has the unit's own address: 160.48.199.120, or .121 when NBT-AAD is installed (it adds .120 itself while it plays), and
    writes it to clusterhud's pref source_addr; not for a MOST cluster, not when another station answers ARP for it. A fake ifconfig
    records its calls."""
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp())
        self.d = self.tmp / 'carplaymenu'
        self.pl = self.tmp / 'Plugins/CarPlayMenu'
        self.prefs = self.tmp / 'clusterhud/prefs'
        self.aad = self.tmp / 'opt/aa/nbt-aad'
        self.d.mkdir()
        self.pl.mkdir(parents=True)
        self.log = self.tmp / 'log'
        self.calls = self.tmp / 'calls'

    def tearDown(self):
        shutil.rmtree(self.tmp)

    def boot(self, cluster, has=('160.48.199.119',), neighbour=False):
        if cluster:
            (self.d / 'cluster').write_text(cluster + '\n')
        bin_ = self.tmp / 'bin'
        bin_.mkdir(exist_ok=True)
        (bin_ / 'pidin').write_text('#!/bin/sh\nexit 0\n')
        addrs = ''.join('echo "\tinet %s netmask 0xffffff80"\n' % a for a in has)
        (bin_ / 'ifconfig').write_text('#!/bin/sh\necho "$*" >> %s\n[ "$#" = 1 ] && { echo "vlan73: flags=8843<UP>"; %s}\nexit 0\n'
                                       % (self.calls, addrs))
        (bin_ / 'arp').write_text('#!/bin/sh\n' + ('echo "? ($2) at 00:11:22:33:44:55 on vlan73"\nexit 0\n' if neighbour
                                                  else 'echo "$2 ($2) -- no entry"\nexit 1\n'))
        (bin_ / 'sleep').write_text('#!/bin/sh\nexit 0\n')
        for f in ('pidin', 'ifconfig', 'arp', 'sleep'):
            (bin_ / f).chmod(0o755)
        env = dict(os.environ, CPM_DIR=str(self.d), CPM_PLUGIN_DIR=str(self.pl), CPM_LOG=str(self.log),
                   CPM_ROUTE_PPS=str(self.tmp / 'rg'), CPM_CHS_PREFS=str(self.prefs), CPM_NBTAAD=str(self.aad),
                   PATH=f'{bin_}:{os.environ["PATH"]}')
        subprocess.run([KSH, str(BOOT)], env=env, check=True)
        for _ in range(50):          # the alias is made in the background
            if self.log.exists() and 'vlan73' in self.log.read_text():
                break
            time.sleep(0.1)
        return self.calls.read_text() if self.calls.exists() else ''

    def pref(self):
        p = self.prefs / 'source_addr'
        return p.read_text().strip() if p.exists() else None

    def test_kombi_adds_120(self):
        calls = self.boot('kombi')
        self.assertIn('vlan73 inet 160.48.199.120 netmask 255.255.255.255 alias', calls)
        self.assertIn('160.48.199.120 added to vlan73', self.log.read_text())
        self.assertEqual(self.pref(), '160.48.199.120')

    def test_both_adds_alias(self):
        self.assertIn('inet 160.48.199.120', self.boot('both'))

    def test_nbt_aad_installed_takes_121(self):
        self.aad.parent.mkdir(parents=True)
        self.aad.write_text('')
        calls = self.boot('kombi')
        self.assertNotIn('199.120', calls)
        self.assertIn('vlan73 inet 160.48.199.121 netmask 255.255.255.255 alias', calls)
        self.assertEqual(self.pref(), '160.48.199.121')
        self.assertIn('NBT-AAD installed', self.log.read_text())

    def test_nbt_aad_gone_back_to_120(self):
        self.prefs.mkdir(parents=True)
        (self.prefs / 'source_addr').write_text('160.48.199.121\n')
        self.assertIn('inet 160.48.199.120', self.boot('kombi'))
        self.assertEqual(self.pref(), '160.48.199.120')

    def test_someone_elses_pref_is_kept(self):
        self.prefs.mkdir(parents=True)
        (self.prefs / 'source_addr').write_text('160.48.199.125\n')
        self.assertIn('inet 160.48.199.125', self.boot('kombi'))
        self.assertEqual(self.pref(), '160.48.199.125')

    def test_already_there(self):
        calls = self.boot('kombi', has=('160.48.199.119', '160.48.199.120'))
        self.assertNotIn('alias', calls)
        self.assertIn('already on vlan73', self.log.read_text())

    def test_neighbour_answers(self):
        calls = self.boot('kombi', neighbour=True)
        self.assertNotIn('alias', calls)
        self.assertIn('another station answers', self.log.read_text())

    def test_most_and_no_choice_leave_it(self):
        self.assertEqual(self.boot('most'), '')
        self.assertEqual(self.boot(None), '')
        self.assertIsNone(self.pref())


if __name__ == '__main__':
    unittest.main()
