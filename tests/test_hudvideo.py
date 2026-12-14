"""src/hudvideo.h (the F54 HUD video: CarPlay's cluster stream decoded on the unit, drawn on the HUD as C05 pictures):
- the C05 coder against tools/hud_c05.py's rle16 (car-verified 2026-11-30 / 2026-12-02), byte for byte, and back with unrle16;
- the median cut: at most N colours, close to the picture;
- the batch: #v2, ack pacing, clear, the C05 calls (handle 0x13, x / y, format 0x83, k of n), frame 3 shown only when asked, #end;
- the switch file's numbers;
- the loop on a fake renderer / Screen (as tests/test_pipplayer.py) and a fake plugin: one batch at a time, the next only after the
  plugin's done mark, pictures decoded meanwhile dropped, frame 3 shown with the first, frame 1 back at the end."""
import random
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))
import hud_c05  # noqa: E402

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <pthread.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "src/hudvideo.h"
static void say(const char *t) { printf("LOG %s\n", t); fflush(stdout); }
static int W = 248, H = 116;
struct Fake {
  int ctx, dsp[2], parentw, rwin, ev, pixmap, capBuf, conn, rend, outWin;
  unsigned char capPx[512 * 4 * 128];
  std::string winid; int pendingWin = 0, reads = 0, packets = 0; bool noRenderer = false;
  unsigned long long t = 1000000;
  pthread_t th; pthread_mutex_t m;
  void *mmr_connect(const char *) { return noRenderer ? 0 : &conn; }
  void mmr_disconnect(void *) {}
  void *mmr_context_create(void *, const char *, unsigned, unsigned) { return &rend; }
  void mmr_context_destroy(void *) {}
  int mmr_context_parameters(void *, void *d) { delete (std::string *)d; return 0; }
  int mmr_output_attach(void *, const char *u, const char *) { const char *w = strstr(u, "winid="); winid = std::string(w + 6, strchr(w, '&') - w - 6); pendingWin = 1; return 1; }
  int mmr_output_parameters(void *, unsigned, void *d) { delete (std::string *)d; return 0; }
  int mmr_input_attach(void *, const char *, const char *) { return 0; }
  int mmr_input_parameters(void *, void *d) { delete (std::string *)d; return 0; }
  int mmr_speed_set(void *, int) { return 0; }
  int mmr_play(void *) { return 0; }
  int mmr_stop(void *) { return 0; }
  void *strm_dict_new() { return new std::string(); }
  void *strm_dict_set(void *d, const char *, const char *) { return d; }
  void strm_dict_destroy(void *d) { delete (std::string *)d; }
  int screen_create_context(void **c, int) { *c = &ctx; return 0; }
  int screen_destroy_context(void *) { return 0; }
  int screen_get_context_property_iv(void *, int, int *v) { *v = 2; return 0; }
  int screen_get_context_property_pv(void *, int, void **v) { v[0] = &dsp[0]; v[1] = &dsp[1]; return 0; }
  int screen_get_display_property_iv(void *, int, int *v) { v[0] = 800; v[1] = 480; return 0; }
  int screen_create_window(void **w, void *) { *w = &parentw; return 0; }
  int screen_destroy_window(void *) { return 0; }
  int screen_create_window_group(void *, const char *) { return 0; }
  int screen_create_window_buffers(void *, int) { return 0; }
  int screen_set_window_property_iv(void *, int, const int *) { return 0; }
  int screen_set_window_property_pv(void *, int, void **) { return 0; }
  int screen_set_window_property_cv(void *, int, int, const char *) { return 0; }
  int screen_get_window_property_iv(void *, int p, int *v) {
    if (p == 5) { v[0] = 896; v[1] = 576; } else if (p == 41) { v[0] = 32; v[1] = 24; } else if (p == 42 || p == 40) { v[0] = 800; v[1] = 480; } else if (p == 14) *v = 12;
    return 0; }
  int screen_get_window_property_cv(void *w, int, int, char *id) { strcpy(id, w == &rwin ? winid.c_str() : "x"); return 0; }
  int screen_get_window_property_pv(void *, int, void **v) { *v = &capBuf; return 0; }
  int screen_post_window(void *, void *, int, const int *, int) { return 0; }
  int screen_flush_context(void *, int) { return 0; }
  int screen_create_event(void **e) { *e = &ev; return 0; }
  int screen_destroy_event(void *) { return 0; }
  int screen_get_event(void *, void *, unsigned long long) { return 0; }
  int screen_get_event_property_iv(void *, int, int *v) { *v = pendingWin == 1 ? 1 : 0; return 0; }
  int screen_get_event_property_pv(void *, int, void **v) { *v = &rwin; if (pendingWin == 1) pendingWin = 2; return 0; }
  int screen_create_pixmap(void **p, void *) { *p = &pixmap; return 0; }
  int screen_destroy_pixmap(void *) { return 0; }
  int screen_set_pixmap_property_iv(void *, int, const int *) { return 0; }
  int screen_create_pixmap_buffer(void *) { return 0; }
  int screen_get_pixmap_property_pv(void *, int, void **v) { *v = &capBuf; return 0; }
  int screen_get_buffer_property_pv(void *, int, void **v) { *v = capPx; return 0; }
  int screen_get_buffer_property_iv(void *, int p, int *v) {
    if (p == 44) *v = W * 4 + 16; else if (p == 5) { v[0] = W; v[1] = H; } else *v = 8; return 0; }
  unsigned long process_id() { return 4242; }
  unsigned long long now_us() { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return (unsigned long long)s.tv_sec * 1000000 + s.tv_nsec / 1000; }
  void sleep_ms(unsigned ms) { usleep(ms * 1000); }
  int open_endpoint(const char *) { return 9; }
  void close_endpoint(int) {}
  // every read-back a new picture: a moving bar over a gradient (BGRA), rows W * 4 + 16 apart
  int read_picture(void *, void *) {
    reads++;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
      unsigned char *p = capPx + y * (W * 4 + 16) + x * 4;
      bool bar = (x + reads * 7) % 60 < 12;
      p[0] = bar ? 255 : (unsigned char)(x * 255 / W); p[1] = bar ? 255 : (unsigned char)(y * 255 / H); p[2] = bar ? 0 : 128; p[3] = 255; }
    return 0; }
  int send_packet(int, unsigned, const void *, unsigned, const unsigned long long *) { packets++; return 0; }
  void *malloc_(unsigned long n) { return malloc(n); }
  void free_(void *p) { free(p); }
  void *mutex_new() { pthread_mutex_init(&m, 0); return &m; }
  void lock(void *x) { pthread_mutex_lock((pthread_mutex_t *)x); }
  bool trylock(void *x) { return pthread_mutex_trylock((pthread_mutex_t *)x) == 0; }
  void unlock(void *x) { pthread_mutex_unlock((pthread_mutex_t *)x); }
  bool thread_start(void *(*f)(void *), void *a) { return pthread_create(&th, 0, f, a) == 0; }
  void thread_join() { pthread_join(th, 0); }
};
// the fake plugin: takes a batch 30 ms after it is put, "draws" it for 250 ms, then writes its done mark
static pthread_mutex_t pm = PTHREAD_MUTEX_INITIALIZER;
static std::vector<std::string> batches;
static bool cmd = false, doneMark = false, overlap = false;
static unsigned long long takeAt = 0, doneAt = 0;
static unsigned long long nowUs() { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return (unsigned long long)s.tv_sec * 1000000 + s.tv_nsec / 1000; }
static void tick() {
  unsigned long long n = nowUs();
  if (cmd && n >= takeAt) { cmd = false; doneAt = n + 250000; }
  if (doneAt && n >= doneAt) { doneMark = true; doneAt = 0; }
}
static bool put(const char *t, unsigned n) { pthread_mutex_lock(&pm); tick(); if (cmd || doneAt) overlap = true;
  batches.push_back(std::string(t, n)); cmd = true; takeAt = nowUs() + 30000; pthread_mutex_unlock(&pm); return true; }
static bool pending() { pthread_mutex_lock(&pm); tick(); bool r = cmd; pthread_mutex_unlock(&pm); return r; }
static bool done() { pthread_mutex_lock(&pm); tick(); bool r = doneMark; pthread_mutex_unlock(&pm); return r; }
static void clearDone() { pthread_mutex_lock(&pm); doneMark = false; pthread_mutex_unlock(&pm); }
// the fake clusterhud service (sender 1): a picture is "going out" for 200 ms; chs_bitmap meanwhile says busy
static unsigned long long chsFreeAt = 0;
static int chsTaken = 0, chsBusy = 0, chsIdle = 0, chsEnd = 0, chsBadSize = 0, chsSmall = 0;
static unsigned chsW = 248, chsH = 116;
static int picture(const unsigned char *bgra, unsigned w, unsigned h, int x, int y) {
  if (w != chsW || h != chsH || x != 0 || y != 0 || bgra[3] != 255) chsBadSize++;
  if ((w == 120 && h == 56) || (w == 200 && h == 40)) chsSmall++;
  unsigned long long n = nowUs();
  if (n < chsFreeAt) { chsBusy++; return 0; }
  chsFreeAt = n + 200000; chsTaken++; return 1; }
static void idle() { chsIdle++; }
static void end() { chsEnd++; }
static Fake A;
static pip::HudVideo<Fake> V;
static int feedListen;
static const char *auFile;
static void *feeder(void *) {  // the probe: the access units of a real H.264 clip (u32 big-endian length + Annex-B), 40 ms apart, the end
  int c = accept(feedListen, 0, 0);
  FILE *fp = fopen(auFile, "rb"); unsigned char h[4];
  while (fread(h, 1, 4, fp) == 4) {
    unsigned n = (unsigned)h[0] << 24 | h[1] << 16 | h[2] << 8 | h[3]; std::vector<unsigned char> d(n);
    if (fread(d.data(), 1, n, fp) != n) break;
    write(c, h, 4); write(c, d.data(), n); usleep(40000); }
  fclose(fp);
  close(c);
  return 0;
}
static void hexdump(const unsigned char *d, unsigned n) { for (unsigned i = 0; i < n; i++) printf("%02x", d[i]); printf("\n"); }
static std::vector<unsigned char> readAll(const char *f) { std::vector<unsigned char> v; FILE *fp = fopen(f, "rb"); int c; while ((c = fgetc(fp)) != EOF) v.push_back((unsigned char)c); fclose(fp); return v; }
int main(int argc, char **argv) {
  std::string mode = argv[1];
  if (mode == "rle") {  // rle <w> <h> <file of big-endian u16 pixels>
    unsigned w = atoi(argv[2]), h = atoi(argv[3]); auto b = readAll(argv[4]);
    std::vector<unsigned short> px(w * h); for (unsigned i = 0; i < w * h; i++) px[i] = (unsigned short)(b[2 * i] << 8 | b[2 * i + 1]);
    static unsigned char out[pip::kHvDataMax]; unsigned n = pip::hvRle16(w, h, px.data(), out, sizeof out); hexdump(out, n); return 0; }
  if (mode == "quant") {  // quant <w> <h> <colours> <file of BGRA> -> the 16-bit pixels
    unsigned w = atoi(argv[2]), h = atoi(argv[3]), k = atoi(argv[4]); auto b = readAll(argv[5]);
    static pip::HvQuant q; std::vector<unsigned short> px(w * h); q.run(b.data(), w, h, k, px.data());
    printf("boxes %u\n", q.nBoxes); for (unsigned i = 0; i < w * h; i++) printf("%04x", px[i]); printf("\n"); return 0; }
  if (mode == "batch") {  // batch <x> <y> <show> <file of data>
    auto b = readAll(argv[5]); static char out[pip::kHvBatchMax + 1];
    if (argc > 9) {  // batch <x> <y> <show> <file> <seg> <tx> <handle> <term>
      unsigned n = pip::hvBatch(b.data(), (unsigned)b.size(), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]) != 0, out, sizeof out - 1,
                                atoi(argv[6]), atoi(argv[7]), atoi(argv[8]), atoi(argv[9]));
      printf("%u\n%s", n, n ? out : ""); return 0; }
    unsigned n = argc > 7 ? pip::hvBatch(b.data(), (unsigned)b.size(), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]) != 0, out, sizeof out - 1,
                                         atoi(argv[6]), atoi(argv[7]))
                         : pip::hvBatch(b.data(), (unsigned)b.size(), atoi(argv[2]), atoi(argv[3]), atoi(argv[4]) != 0, out, sizeof out - 1);
    printf("%u\n%s", n, n ? out : ""); return 0; }
  if (mode == "parse") { pip::HvConfig c; c.defaults(); c.parse(argv[2]); printf("%u %u %u %d %d %u %u %u\n", c.w, c.h, c.colours, c.x, c.y, c.seg, c.tx, c.sender); return 0; }
  if (mode == "parse3") { pip::HvConfig c; c.defaults(); c.parse(argv[2]); printf("%u %d %u %u\n", c.handle, c.term, c.w, c.h); return 0; }
  if (mode == "restore") { static char out[128]; unsigned n = pip::hvRestoreOther(atoi(argv[2]), atoi(argv[3]), out, sizeof out); printf("%u\n%s", n, out); return 0; }
  if (mode == "parse2") { pip::HvConfig c; c.defaults(); c.parse(argv[2]); printf("%u %u %u %u\n", c.colours, c.keep, c.display, c.w); return 0; }
  // loop <access units file>
  auFile = argv[2];
  pip::g_log = say;
  pip::HvConfig c; c.defaults();
  pip::HvIo io = { put, pending, done, clearDone, 0, 0, 0, 0 };
  bool chs = argc > 3 && !strcmp(argv[3], "chs");
  if (chs) { c.parse("248 116 8 0 0 438 0 1"); io.picture = picture; io.idle = idle; io.end = end; }
  if (argc > 4) c.parse(argv[4]);  // loop <file> cfg "<hud_video numbers>"
  for (int i = 3; i < argc; i++) {  // hud_video_hw: "hw", "hwfail" (no renderer to connect to)
    if (!strcmp(argv[i], "hw")) c.hw = true;
    if (!strcmp(argv[i], "hwfail")) c.hw = A.noRenderer = true;
  }
  feedListen = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7f000001);
  bind(feedListen, (struct sockaddr *)&a, sizeof a); listen(feedListen, 1);
  socklen_t al = sizeof a; getsockname(feedListen, (struct sockaddr *)&a, &al);
  pthread_t ft; pthread_create(&ft, 0, feeder, 0);
  bool ok = V.init(&A, c, io) && V.connectFeed(ntohs(a.sin_port));
  printf("video %d\n", ok); fflush(stdout);
  bool shrink = argc > 3 && !strcmp(argv[argc - 1], "shrink"), cover = argc > 3 && !strcmp(argv[argc - 1], "cover");
  while (ok && V.step()) {
    if (shrink && chsTaken == 1 && chsW == 248) { chsW = 120, chsH = 56; printf("shrink %d\n", (int)V.shrink(120, 56)); }  // the map area is smaller (pipplayer.cpp)
    // the cluster's box (cover): a wider box than the picture's aspect, filled from the middle rows
    if (cover && chsTaken == 1 && chsW == 248) { chsW = 200, chsH = 40; printf("cover %d\n", (int)V.shrink(200, 40, true)); }
  }
  unsigned taken = V.taken, dropped = V.dropped, drawn = V.drawn;
  V.stop();
  pthread_join(ft, 0);
  printf("taken %u dropped %u drawn %u batches %zu overlap %d reads %d packets %d\n", taken, dropped, drawn, batches.size(), (int)overlap, A.reads, A.packets);
  if (chs) printf("chs taken %d busy %d idle %d end %d badsize %d small %d\n", chsTaken, chsBusy, chsIdle, chsEnd, chsBadSize, chsSmall);
  for (auto &s : batches) { printf("BATCH %zu ", s.size()); for (char ch : s) putchar(ch == '\n' ? '|' : ch); printf("\n"); }
  return 0;
}
'''


def px16_bytes(px):
    return b''.join(bytes([v >> 8, v & 255]) for v in px)


class HudVideo(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN)
        cls.exe = str(d / 'hv')
        cls.d = d
        h = ROOT / 'third_party' / 'openh264' / 'codec'
        inc = ['-I', str(h / 'api' / 'wels'), '-I', str(h / 'common' / 'inc'), '-I', str(h / 'decoder' / 'core' / 'inc'),
               '-I', str(h / 'decoder' / 'plus' / 'inc')]
        srcs = sorted(str(f) for f in list((h / 'common' / 'src').glob('*.cpp')) + list((h / 'decoder' / 'core' / 'src').glob('*.cpp')) +
                      list((h / 'decoder' / 'plus' / 'src').glob('*.cpp')))
        objs = []
        procs = []
        for f in srcs + [str(ROOT / 'src' / 'h264' / 'threads.cpp'), str(ROOT / 'src' / 'h264sw.cpp')]:
            o = str(d / (Path(f).stem + '.o'))
            objs.append(o)
            procs.append(subprocess.Popen(['c++', '-std=c++11', '-O1', '-w', '-DPIP_HOST', *inc, '-c', f, '-o', o]))
        for pr in procs:
            if pr.wait():
                raise RuntimeError('OpenH264 build failed')
        subprocess.run(['c++', '-std=c++14', '-O1', '-DPIP_HOST', '-I', str(ROOT), '-I', str(ROOT / 'src'), '-o', cls.exe,
                        str(d / 'm.cpp'), *objs, '-lpthread'], check=True)
        # a High profile CABAC clip at the HUD size, cut into access units as the probe sends them (SPS / PPS with the IDR)
        cls.clip = d / 'clip.h264'
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', 'testsrc2=size=248x116:rate=25',
                        '-frames:v', '50', '-c:v', 'libx264', '-profile:v', 'high', '-coder', 'cabac', '-bf', '0', '-pix_fmt',
                        'yuvj420p', '-f', 'h264', str(cls.clip)], check=True)  # full range, as the iPhone's
        data = cls.clip.read_bytes()
        nals = []
        idx = [i for i in range(len(data) - 3) if data[i:i + 3] == b'\0\0\1']
        for k, s0 in enumerate(idx):
            b0 = s0 - 1 if s0 > 0 and data[s0 - 1] == 0 else s0
            e = (idx[k + 1] - 1 if data[idx[k + 1] - 1] == 0 else idx[k + 1]) if k + 1 < len(idx) else len(data)
            nals.append(data[b0:e])
        aus, cur = [], b''
        for nal in nals:
            t = nal[nal.index(b'\0\0\1') + 3] & 31
            cur += nal
            if t in (1, 5):  # a slice ends the access unit (one slice a picture)
                aus.append(cur)
                cur = b''
        cls.aus = d / 'aus.bin'
        cls.aus.write_bytes(b''.join(len(a).to_bytes(4, 'big') + a for a in aus))
        cls.naus = len(aus)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_exe(self, *args):
        return subprocess.run([self.exe, *map(str, args)], capture_output=True, text=True, check=True, timeout=60).stdout

    def test_rle_matches_hud_c05(self):
        rnd = random.Random(7)
        for w, h in ((248, 116), (408, 120), (4, 1), (12, 3)):
            pal = [0x8000 | rnd.randrange(32768) for _ in range(6)]
            px, cur = [], pal[0]
            for _ in range(w * h):  # runs of varied length, some single pixels
                if rnd.random() < 0.3:
                    cur = rnd.choice(pal)
                px.append(cur)
            f = self.d / 'px.bin'
            f.write_bytes(px16_bytes(px))
            got = bytes.fromhex(self.run_exe('rle', w, h, f).strip())
            want = hud_c05.rle16(w, h, lambda i, j: px[j * w + i])
            self.assertEqual(got, want, '%dx%d' % (w, h))
            ww, hh, rows = hud_c05.unrle16(got)
            self.assertEqual((ww, hh), (w, h))
            self.assertEqual([v for r in rows for v in r], px)

    def test_rle_rejects_width_not_multiple_of_4(self):
        f = self.d / 'px6.bin'
        f.write_bytes(px16_bytes([0x8000] * 6))
        self.assertEqual(self.run_exe('rle', 6, 1, f).strip(), '')

    def test_quantize_n_colours(self):
        w, h = 248, 116
        bgra = bytearray()
        for y in range(h):
            for x in range(w):
                bgra += bytes([x * 255 // w, y * 255 // h, (x + y) % 256, 255])
        f = self.d / 'img.bin'
        f.write_bytes(bytes(bgra))
        for k in (8, 4, 2):
            out = self.run_exe('quant', w, h, k, f).split('\n')
            self.assertEqual(out[0], 'boxes %d' % k)
            px = [int(out[1][i:i + 4], 16) for i in range(0, len(out[1]), 4)]
            self.assertEqual(len(px), w * h)
            self.assertLessEqual(len(set(px)), k)
            self.assertTrue(all(v & 0x8000 for v in px))
        # 8 colours: every pixel close to its own colour (blue channel = byte 0, red = byte 2)
        out = self.run_exe('quant', w, h, 8, f).split('\n')
        px = [int(out[1][i:i + 4], 16) for i in range(0, len(out[1]), 4)]
        err = 0
        for i, v in enumerate(px):
            b, g, r = bgra[4 * i], bgra[4 * i + 1], bgra[4 * i + 2]
            err += abs((v >> 10 & 31) - (r >> 3)) + abs((v >> 5 & 31) - (g >> 3)) + abs((v & 31) - (b >> 3))
        self.assertLess(err / len(px), 12)
        # a picture of 3 colours stays 3 colours with 8 asked
        f.write_bytes(bytes([0, 0, 255, 255] * 100 + [0, 255, 0, 255] * 100 + [255, 255, 255, 255] * 48))
        out = self.run_exe('quant', 248, 1, 8, f).split('\n')
        self.assertEqual(out[0], 'boxes 3')

    def test_batch(self):
        data = bytes(range(256)) * 4  # 1024 bytes: 3 calls of 438 / 438 / 148
        f = self.d / 'data.bin'
        f.write_bytes(data)
        out = self.run_exe('batch', -158, 0, 1, f)
        n, text = out.split('\n', 1)
        self.assertEqual(int(n), len(text))
        lines = text.rstrip('\n').split('\n')
        self.assertEqual(lines[:3], ['#v2', '#pace ack 300', '220 0013'])
        c05 = [l for l in lines if l.startswith('c05 ')]
        self.assertEqual(len(c05), 3)
        self.assertEqual(c05[0][4:24], '0013ff62000083010300')
        self.assertEqual(c05[2][4:24], '0013ff62000083030300')
        self.assertEqual(b''.join(bytes.fromhex(l[24:]) for l in c05), data)
        self.assertEqual(lines[-5:], ['204 000100', '204 001001', '204 001301', '20e 00140013', '#end'])
        text0 = self.run_exe('batch', 0, 0, 0, f).split('\n', 1)[1]
        self.assertNotIn('204 ', text0)
        self.assertEqual(text0.rstrip('\n').split('\n')[-1], '#end')
        self.assertIn('c05 001300000000830103', text0)

    def test_batch_long_calls_tx_1(self):
        data = bytes(range(256)) * 20  # 5120 bytes: 3 calls of 2002 / 2002 / 1116, as one MOST High block each
        f = self.d / 'data.bin'
        f.write_bytes(data)
        n, text = self.run_exe('batch', 0, 0, 0, f, 2002, 1).split('\n', 1)
        lines = text.rstrip('\n').split('\n')
        self.assertEqual(lines[:4], ['#v2', '#pace ack 300', 'tx 1', '220 0013'])
        c05 = [l for l in lines if l.startswith('c05 ')]
        self.assertEqual([len(l[4:]) // 2 for l in c05], [2012, 2012, 1126])
        self.assertEqual(b''.join(bytes.fromhex(l[24:]) for l in c05), data)
        self.assertEqual(self.run_exe('batch', 0, 0, 0, f, 2003, 1), '0\n')      # more than one block: refused

    def test_batch_other_handle_and_terminal(self):
        """the 6WB cluster's top strip: Road_Icon_11_1 (0x18) on HUDTerminal 82/00, shown by its own SetVisibility"""
        data = bytes(range(256)) * 4
        f = self.d / 'data.bin'
        f.write_bytes(data)
        n, text = self.run_exe('batch', 0, 0, 1, f, 2002, 1, 0x18, 0).split('\n', 1)
        lines = text.rstrip('\n').split('\n')
        self.assertEqual(lines[:5], ['#v2', '#pace ack 300', '@0', 'tx 1', '220 0018'])
        c05 = [l for l in lines if l.startswith('c05 ')]
        self.assertEqual(c05[0][4:24], '0018000000008301' + '0100')
        self.assertEqual(b''.join(bytes.fromhex(l[24:]) for l in c05), data)
        self.assertEqual(lines[-2:], ['204 001801', '#end'])                    # no frame 1 / 3 switching
        n, text = self.run_exe('batch', 0, 0, 0, f, 438, 0, 0x13, 2).split('\n', 1)
        self.assertEqual(text.split('\n')[:4], ['#v2', '#pace ack 300', '@2', '220 0013'])
        self.assertEqual(self.run_exe('batch', 0, 0, 0, f, 438, 0, 0, -1), '0\n')   # handle 0: refused
        self.assertEqual(self.run_exe('restore', 0x18, 0), '35\n#v2\n#pace ack 300\n@0\n220 0018\n#end\n')

    def test_parse_handle_and_terminal(self):
        self.assertEqual(self.run_exe('parse3', ''), '19 -1 248 116\n')
        self.assertEqual(self.run_exe('parse3', '304 44 16 0 0 2002 1 0 0 0 0x18 0'), '24 0 304 44\n')
        self.assertEqual(self.run_exe('parse3', '304 44 16 0 0 2002 1 0 0 0 24 2'), '24 2 304 44\n')
        self.assertEqual(self.run_exe('parse3', '248 116 8 0 0 438 0 0 0 0 0x100 1'), '19 -1 248 116\n')   # out of range: defaults

    def test_parse(self):
        self.assertEqual(self.run_exe('parse', ''), '248 116 8 0 0 438 0 0\n')
        self.assertEqual(self.run_exe('parse', '408 120 6 -158 0\n'), '408 120 6 -158 0 438 0 0\n')
        self.assertEqual(self.run_exe('parse', '250 116 300'), '248 116 8 0 0 438 0 0\n')
        self.assertEqual(self.run_exe('parse', '248 116 8 0 0 2002 1'), '248 116 8 0 0 2002 1 0\n')
        self.assertEqual(self.run_exe('parse', '408 119 8 -158 0 438 0 1'), '408 119 8 -158 0 438 0 1\n')
        # colours 0 (no cut), keep %, display 1 (the cluster's picture-in-picture, 800 x 480)
        self.assertEqual(self.run_exe('parse2', '800 480 0 0 0 438 0 1 40 1'), '0 40 1 800\n')
        self.assertEqual(self.run_exe('parse2', '248 116 8 0 0 438 0 1 40 2'), '8 40 0 248\n')
        self.assertEqual(self.run_exe('parse2', '801 480'), '8 0 0 248\n')
        self.assertEqual(self.run_exe('parse', '248 116 8 0 0 2003 2'), '248 116 8 0 0 438 0 0\n')  # too long a call, no type 2

    def test_loop_clusterhud_sender(self):
        out = self.run_exe('loop', self.aus, 'chs')
        self.assertIn('video 1', out)
        chs = [l for l in out.splitlines() if l.startswith('chs ')][0].split()
        taken, busy, idle, end, bad = (int(chs[i]) for i in (2, 4, 6, 8, 10))
        stats = [l for l in out.splitlines() if l.startswith('taken ')][0].split()
        self.assertEqual(int(stats[7]), 0, 'no test channel batch with sender 1')
        self.assertGreaterEqual(taken, 3)
        self.assertEqual(int(stats[5]), taken)                       # drawn = pictures the service took
        self.assertGreater(busy, 0)                                  # the service was busy at times: pictures dropped, not queued
        self.assertGreater(idle, taken)                              # the heartbeat every turn
        self.assertEqual((end, bad), (1, 0), out)
        self.assertIn('to clusterhud', out)

    def test_shrink_to_a_smaller_map_area(self):
        # 2026-12-11: clusterhud's map area smaller than the picture (MINI digital cluster 356 x 144): the player goes on smaller
        out = self.run_exe('loop', self.aus, 'chs', 'shrink')
        self.assertIn('shrink 1', out)
        chs = [l for l in out.splitlines() if l.startswith('chs ')][0].split()
        self.assertEqual(int(chs[10]), 0, out)   # every picture the size asked at its time
        self.assertGreaterEqual(int(chs[12]), 1, out)  # pictures at the smaller size after

    def test_cover_fills_the_clusters_box(self):
        # 2026-12-12: "Map in cluster" on the MINI digital: the junction view's 356 x 144 filled (the middle of the picture), not a
        # letterboxed 240 x 144 at the box's left edge
        out = self.run_exe('loop', self.aus, 'chs', 'cover')
        self.assertIn('cover 1', out)
        chs = [l for l in out.splitlines() if l.startswith('chs ')][0].split()
        self.assertEqual(int(chs[10]), 0, out)
        self.assertGreaterEqual(int(chs[12]), 1, out)

    def test_loop_one_batch_at_a_time_dropping_between(self):
        out = self.run_exe('loop', self.aus)
        self.assertIn('video 1', out)
        self.assertIn('LOG hud video: software decoder ready (OpenH264)', out)
        self.assertIn('LOG hud video: first picture decoded on the unit, 248 x 116', out)
        self.assertNotIn('decode error', out)
        stats = [l for l in out.splitlines() if l.startswith('taken ')][0].split()
        taken, dropped, drawn, nb, overlap = int(stats[1]), int(stats[3]), int(stats[5]), int(stats[7]), int(stats[9])
        self.assertEqual(overlap, 0, 'a batch was put while the plugin still had one')
        self.assertGreaterEqual(drawn, 3)
        self.assertEqual(taken, self.naus)  # every access unit decoded to a picture
        self.assertGreater(taken, drawn)  # 2 s of pictures, 280 ms a drawing: many dropped
        self.assertGreater(dropped, 0)
        batches = [l for l in out.splitlines() if l.startswith('BATCH ')]
        self.assertEqual(len(batches), nb)
        pics, last = batches[:-1], batches[-1]
        self.assertTrue(all('|c05 0013000000008301' in b and b.endswith('#end|') for b in pics))
        self.assertIn('204 000100|204 001001|204 001301|20e 00140013|#end|', pics[0])
        self.assertTrue(all('204 001301' not in b for b in pics[1:]))
        self.assertTrue(last.endswith('204 001300|204 001000|204 000101|#end|'), last)
        self.assertIn('LOG hud video: ended, ', out)
        # the first picture drawn = the clip's first frame in 8 colours: its colours, in the right order
        data = b''.join(bytes.fromhex(l[24:]) for l in pics[0][6:].split('|') if l.startswith('c05 '))
        w, h, rows = hud_c05.unrle16(data)
        self.assertEqual((w, h), (248, 116))
        ref = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-i', str(self.clip), '-frames:v', '1', '-f', 'rawvideo',
                              '-pix_fmt', 'rgb24', '-'], capture_output=True, check=True).stdout
        got = [hud_c05.rgb16(v) for r in rows for v in r]
        right = sum(abs(g[0] - ref[3 * i]) + abs(g[1] - ref[3 * i + 1]) + abs(g[2] - ref[3 * i + 2]) for i, g in enumerate(got)) / (3 * w * h)
        swapped = sum(abs(g[2] - ref[3 * i]) + abs(g[1] - ref[3 * i + 1]) + abs(g[0] - ref[3 * i + 2]) for i, g in enumerate(got)) / (3 * w * h)
        # against PIL's own median cut to 8 colours of the same frame (no dithering): the coding adds little to that
        from PIL import Image
        im = Image.frombytes('RGB', (w, h), ref).quantize(colors=8, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE).convert('RGB')
        pil = im.tobytes()
        base = sum(abs(pil[i] - ref[i]) for i in range(3 * w * h)) / (3 * w * h)
        self.assertLess(right, base + 8, (right, base))
        self.assertLess(right, swapped)


    def stats(self, out):
        f = [l for l in out.splitlines() if l.startswith('taken ')][0].split()
        return {f[i]: int(f[i + 1]) for i in range(0, len(f), 2)}

    def test_hardware_decoder_switch(self):
        """hud_video_hw: every access unit to the second renderer context, the pictures from Screen's read-back at the HUD size;
        OpenH264 never opened, the renderer context closed at the end."""
        out = self.run_exe('loop', self.aus, '-', '', 'hw')
        self.assertIn('LOG hud video: hardware decoder ready (second renderer context), read back at 248 x 116', out)
        self.assertNotIn('software decoder ready', out)
        self.assertNotIn('hardware decoder closed', out)
        st = self.stats(out)
        self.assertEqual(st['packets'], 2 + 1 + self.naus)  # sync, format, the SPS / PPS once, then every access unit
        self.assertGreater(st['reads'], 0)
        self.assertGreaterEqual(st['drawn'], 3)
        self.assertEqual(st['overlap'], 0)
        pics = [l for l in out.splitlines() if l.startswith('BATCH ')][:-1]
        self.assertTrue(all('|c05 0013000000008301' in b and b.endswith('#end|') for b in pics))
        # the fake's read-back (a gradient with a moving bar, alpha 255) reaches the HUD, not the clip's picture
        data = b''.join(bytes.fromhex(l[24:]) for l in pics[0][6:].split('|') if l.startswith('c05 '))
        w, h, rows = hud_c05.unrle16(data)
        self.assertEqual((w, h), (248, 116))
        self.assertIn('LOG hud video: ended, ', out)

    def test_hardware_decoder_switch_clusterhud(self):
        out = self.run_exe('loop', self.aus, 'chs', '', 'hw')
        self.assertIn('hardware decoder ready', out)
        chs = [l for l in out.splitlines() if l.startswith('chs ')][0].split()
        self.assertGreaterEqual(int(chs[2]), 3)   # pictures taken by the service
        self.assertEqual(int(chs[10]), 0, out)    # every one 248 x 116 at 0, 0, opaque

    def test_hardware_decoder_fails_open_software_goes_on(self):
        """No renderer: logged, and OpenH264 decodes the same stream from its first access unit (the keyframe)."""
        out = self.run_exe('loop', self.aus, '-', '', 'hwfail')
        self.assertIn('LOG hud video: the hardware decoder could not be opened', out)
        self.assertIn('LOG hud video: hardware decoder closed: the software decoder (OpenH264) goes on', out)
        self.assertIn('LOG hud video: software decoder ready (OpenH264)', out)
        self.assertNotIn('decode error', out)
        st = self.stats(out)
        self.assertEqual(st['taken'], self.naus)
        self.assertGreaterEqual(st['drawn'], 3)
        self.assertEqual(st['reads'], 0)

    def test_bigger_screen_is_averaged_down(self):
        """alt_screen twice hud_video's size ("Map detail" 2x): each HUD pixel is the mean of the 2 x 2 it covers, not one of them.
        One-pixel black / white stripes: averaged they are grey, picked they are black or white."""
        d = self.d
        clip2 = d / 'stripes.h264'
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-y', '-f', 'lavfi', '-i', 'color=c=black:size=496x232:rate=25',
                        '-vf', "geq=lum='255*mod(X,2)':cb=128:cr=128", '-frames:v', '5', '-c:v', 'libx264', '-profile:v', 'high',
                        '-qp', '4', '-bf', '0', '-pix_fmt', 'yuvj420p', '-f', 'h264', str(clip2)], check=True)
        data = clip2.read_bytes()
        idx = [i for i in range(len(data) - 3) if data[i:i + 3] == b'\0\0\1']
        aus, cur = [], b''
        for k, s0 in enumerate(idx):
            b0 = s0 - 1 if s0 > 0 and data[s0 - 1] == 0 else s0
            e = (idx[k + 1] - 1 if data[idx[k + 1] - 1] == 0 else idx[k + 1]) if k + 1 < len(idx) else len(data)
            nal = data[b0:e]
            cur += nal
            if nal[nal.index(b'\0\0\1') + 3] & 31 in (1, 5):
                aus.append(cur)
                cur = b''
        f = d / 'stripes.bin'
        f.write_bytes(b''.join(len(a).to_bytes(4, 'big') + a for a in aus))
        out = self.run_exe('loop', f, 'cfg', '248 116 0 0 0 2002 1 0')  # no colour cut
        self.assertIn('first picture decoded on the unit, 496 x 232', out)
        pic = [l for l in out.splitlines() if l.startswith('BATCH ')][0]
        raw = b''.join(bytes.fromhex(l[24:]) for l in pic[6:].split('|') if l.startswith('c05 '))
        w, h, rows = hud_c05.unrle16(raw)
        self.assertEqual((w, h), (248, 116))
        g = [hud_c05.rgb16(v)[1] for r in rows for v in r]
        mean = sum(g) / len(g)
        far = sum(1 for v in g if abs(v - 128) > 40)
        self.assertLess(abs(mean - 128), 16, mean)
        self.assertLess(far, len(g) // 20, (far, mean))  # nearly every pixel grey, none picked black or white

if __name__ == '__main__':
    unittest.main()
