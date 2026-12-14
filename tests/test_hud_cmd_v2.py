"""Test channel version 2 (hud.h runCmds): #v2 batches wait for #end, long calls, tx, sleep, msg lines to other FBlocks, answers logged."""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_hud_init import HARNESS as BASE, ROOT

# every message sent: FBlock, instance, function, OpType, transmission type, data
PRINT = '''  {
  unsigned char inst = p[21];
  unsigned short fkt = p[22] | p[23] << 8;
  unsigned dn = p[32] | p[33] << 8 | p[34] << 16 | (unsigned)p[35] << 24;
  unsigned tx = p[4] | p[5] << 8 | p[6] << 16 | (unsigned)p[7] << 24;
  printf("%02x/%02x %03x op %x tx %u len %u:", p[20], inst, fkt, p[24], tx, dn);
  for (unsigned i = 0; i < dn && 36 + i < n; i++) printf(" %02x", p[36 + i]);
  printf("\\n");
  if (p[20] == 0x82 && g_autoAck) {  /* the cluster answers: ResultAck, or "busy" (ErrorAck, MOST error 0x40) g_busyLeft times */
    const unsigned char a[3] = { p[36], p[37], 0x40 };
    if (g_busyLeft > 0) { g_busyLeft--; inject(0x82, inst, g_host, g_self, fkt, 0xF, a, 3); }
    else inject(0x82, inst, g_host, g_self, fkt, 0xD, a, 2);
  }
  return;
  }
'''
HARNESS = BASE.replace('''  unsigned char inst = p[21];
  unsigned short fkt = p[22] | p[23] << 8;''', PRINT + '''  unsigned char inst = p[21];
  unsigned short fkt = p[22] | p[23] << 8;''', 1)
HARNESS = HARNESS.replace('static unsigned char m[96];', 'static unsigned char m[600];')
HARNESS = HARNESS.replace('static unsigned g_id;', 'static unsigned g_id;\nstatic int g_autoAck, g_busyLeft;', 1)
HARNESS = HARNESS.replace('    if (!strcmp(cmd, "setup")) {', '''    if (!strcmp(cmd, "run")) { runCmds(); printf("RAN\\n"); }
    else if (!strcmp(cmd, "probeclock")) { g_probeMs = 0; }
    else if (!strcmp(cmd, "autoack")) { sscanf(rest, "%d %d", &g_autoAck, &g_busyLeft); }
    else if (!strcmp(cmd, "answer")) {
      unsigned fb = 0, inst = 0, fkt = 0, op = 0; int k = 0;
      sscanf(rest, "%x %x %x %x %n", &fb, &inst, &fkt, &op, &k);
      unsigned char d[32]; unsigned n; hex(rest + k, d, &n);
      inject((unsigned char)fb, (unsigned char)inst, 0x0101, g_self, (unsigned short)fkt, (unsigned char)op, d, n);
    }
    else if (!strcmp(cmd, "setup")) {''', 1)


class HudCmdV2(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        t = Path(cls.tmp.name)
        cls.cmd = t / 'hudcmd'
        (t / 'h.cpp').write_text(HARNESS)
        cls.exe = t / 'h'
        subprocess.run(['c++', '-std=c++11', '-DHUD_FAKE_CLOCK', '-DHUD_CMD_FILE="%s"' % cls.cmd, '-DHUD_SWITCHES="%s/"' % t,
                        '-I', str(ROOT), '-o', str(cls.exe), str(t / 'h.cpp')], check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_with(self, batch, cmds=('run',)):
        if batch is None:
            self.cmd.unlink(missing_ok=True)
        else:
            self.cmd.write_text(batch)
        r = subprocess.run([str(self.exe)], input=''.join(c + '\n' for c in cmds), capture_output=True, text=True, timeout=30)
        return r.stdout.splitlines()

    def sent(self, lines):
        return [l for l in lines if not l.startswith(('#', 'RAN'))]

    def test_plain_batch_runs_at_once(self):
        out = self.sent(self.run_with('204 000501\n'))
        self.assertEqual(out, ['82/00 204 op 6 tx 0 len 3: 00 05 01'])
        self.assertFalse(self.cmd.exists())

    def test_v2_waits_for_its_end_line(self):
        out = self.sent(self.run_with('#v2\n204 000501\n', ('run', 'run')))
        self.assertEqual(out, [])
        self.assertTrue(self.cmd.exists())               # left for a later poll
        out = self.sent(self.run_with('#v2\n204 000501\n#end\n'))
        self.assertEqual(out, ['82/00 204 op 6 tx 0 len 3: 00 05 01'])
        self.assertFalse(self.cmd.exists())

    def test_v2_never_finished_is_dropped(self):
        lines = self.run_with('#v2\n204 000501\n', ['run'] * 41)
        self.assertEqual(self.sent(lines), [])
        self.assertTrue(any('without its #end' in l for l in lines))
        self.assertFalse(self.cmd.exists())

    def test_long_call_tx_and_terminal(self):
        data = ''.join('%02x' % (i & 255) for i in range(300))
        out = self.sent(self.run_with('#v2\ntx 4\n@2\nc05 ' + data + '\nsleep 10\ntx 0\n@0\n204 000501\n#end\n'))
        self.assertEqual(len(out), 2)
        self.assertTrue(out[0].startswith('82/02 c05 op 6 tx 4 len 300: 00 01 02'), out[0])
        self.assertEqual(out[1], '82/00 204 op 6 tx 0 len 3: 00 05 01')

    def test_one_most_high_block_with_tx_1(self):
        data = ''.join('%02x' % (i & 255) for i in range(2012))  # a C05 of 2002 picture bytes and its header: one block
        out = self.sent(self.run_with('#v2\ntx 1\nc05 ' + data + '\ntx 2\n204 000501\n#end\n'))
        self.assertEqual(len(out), 2, out)
        self.assertTrue(out[0].startswith('82/00 c05 op 6 tx 1 len 2012: 00 01 02'), out[0][:80])
        self.assertEqual(out[1], '82/00 204 op 6 tx 0 len 3: 00 05 01')   # "tx 2" is no type: 0

    def test_msg_lines_reach_other_fblocks(self):
        out = self.sent(self.run_with('#v2\nmsg 52 0 d10 c 00001388020e1e0000\nmsg e0 0 702 1\nmsg e0 0 702 0 0430\n#end\n'))
        self.assertEqual(out, ['52/00 d10 op c tx 0 len 9: 00 00 13 88 02 0e 1e 00 00',
                               'e0/00 702 op 1 tx 0 len 0:',
                               'e0/00 702 op 0 tx 0 len 2: 04 30'])

    def test_answers_from_other_fblocks_logged_after_a_batch(self):
        lines = self.run_with('#v2\nmsg e0 0 702 1\n#end\n', ('run', 'answer e0 0 702 c 04 30'))
        self.assertTrue(any('in  e0/00 0101>205e' in l and '702' in l and '04 30' in l for l in lines), lines)
        lines = self.run_with(None, ('answer e0 0 702 c 04 30',))   # no batch: not logged
        self.assertFalse(any('e0/00' in l for l in lines), lines)

    def test_pace_ack_waits_for_answers_and_resends_busy(self):
        lines = self.run_with('#v2\n#pace ack 50\nc05 0013000000008301020000\nc05 0013000000008302020000\n#end\n',
                              ('autoack 1 2', 'run'))
        out = self.sent(lines)
        self.assertEqual(len(out), 4, out)                            # the first call twice more after two "busy" answers
        self.assertTrue(all(l.startswith('82/00 c05 op 6') for l in out), out)
        self.assertTrue(any('ack paced: 4 answered, 0 timed out, 2 busy retries' in l for l in lines), lines)

    def test_done_file_counts_refused_calls(self):
        # the first call "busy" six times (five resends, then given up: refused), the second answered: done "2 7 0 <ms> 1"
        done = Path(str(self.cmd) + '.done')
        done.unlink(missing_ok=True)
        self.run_with('#v2\n#pace ack 50\nc05 0013000000008301020000\nc05 0013000000008302020000\n#end\n', ('autoack 1 6', 'run'))
        n = done.read_text().split()
        self.assertEqual((n[0], n[1], n[2], n[4]), ('2', '7', '0', '1'), n)

    def test_pace_ack_times_out_without_answers(self):
        lines = self.run_with('#v2\n#pace ack 20\n204 000501\n204 000601\n#end\n', ('autoack 0 0', 'run'))
        self.assertEqual(len(self.sent(lines)), 2)
        self.assertTrue(any('ack paced: 0 answered, 2 timed out, 0 busy retries' in l for l in lines), lines)

    def test_pace_fixed_and_old_lines(self):
        lines = self.run_with('#v2\n#pace 0\n204 000501\n#end\n')
        self.assertEqual(self.sent(lines), ['82/00 204 op 6 tx 0 len 3: 00 05 01'])
        self.assertTrue(any('test channel ran 1 calls' in l for l in lines), lines)


if __name__ == '__main__':
    unittest.main()
