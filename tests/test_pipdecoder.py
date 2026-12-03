"""src/pipdecoder.h (the G30 PiP's hardware decoder: a second mm-renderer context, Screen read-back) against a fake renderer and
Screen: the set-up as NBT-AAD's car-tested one (context and window names, the parameter dictionaries, the output and mdev input URLs,
the pixmap, the sync and format packets), the first access unit (SPS / PPS / IDR required; the codec configuration packet holds only
SPS and PPS), the read-back (the output window found by its id, 15 a second at most, the 522 x 313 picture placed between 49-pixel
sides, an equal picture not handed on, a read-back that wrote nothing, a window closed by the renderer, no window 5 s after the first
input), and the capture worker on a thread."""
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <pthread.h>
#include <unistd.h>
#include "src/pipdecoder.h"
static void say(const char *t) { printf("LOG %s\n", t); }
struct Fake {
  unsigned long long t = 1000000; std::vector<std::string> calls; std::string winid, outUrl, inUrl;
  int ctx, parentw, rwin, ev, pixmap, buf, conn, rend; unsigned char px[522 * 4 * 313];
  int pending = 0, windowShown = 0, closeWindow = 0, writeNothing = 0, readColour = 100, endpointTries = 0;
  std::vector<std::pair<unsigned, std::vector<unsigned char> > > packets;
  pthread_t th; pthread_mutex_t m;
  // mm-renderer, libstrm
  void *mmr_connect(const char *) { calls.push_back("connect"); return &conn; }
  void mmr_disconnect(void *) { calls.push_back("disconnect"); }
  void *mmr_context_create(void *, const char *n, unsigned, unsigned mode) { calls.push_back(std::string("context ") + n + " " + std::to_string(mode)); return &rend; }
  void mmr_context_destroy(void *) { calls.push_back("context destroy"); }
  int mmr_context_parameters(void *, void *d) { calls.push_back("context parameters " + *(std::string *)d); delete (std::string *)d; return 0; }
  int mmr_output_attach(void *, const char *u, const char *t) { outUrl = u; calls.push_back(std::string("output ") + t);
    const char *w = strstr(u, "winid="); winid = std::string(w + 6, strchr(w, '&') - w - 6); pending = 1; return 3; }
  int mmr_output_parameters(void *, unsigned o, void *d) { calls.push_back("output parameters " + std::to_string(o) + " " + *(std::string *)d); delete (std::string *)d; return 0; }
  int mmr_input_attach(void *, const char *u, const char *t) { inUrl = u; calls.push_back(std::string("input ") + t); return 0; }
  int mmr_input_parameters(void *, void *d) { calls.push_back("input parameters " + *(std::string *)d); delete (std::string *)d; return 0; }
  int mmr_speed_set(void *, int s) { calls.push_back("speed " + std::to_string(s)); return 0; }
  int mmr_play(void *) { calls.push_back("play"); return 0; }
  int mmr_stop(void *) { calls.push_back("stop"); return 0; }
  void *strm_dict_new() { return new std::string(); }
  void *strm_dict_set(void *d, const char *k, const char *v) { *(std::string *)d += std::string(k) + "=" + v + ";"; return d; }
  void strm_dict_destroy(void *d) { delete (std::string *)d; }
  // Screen
  int screen_create_context(void **c, int) { *c = &ctx; return 0; }
  int screen_destroy_context(void *) { calls.push_back("screen destroy"); return 0; }
  int screen_get_context_property_iv(void *, int, int *v) { *v = 2; return 0; }
  int screen_get_context_property_pv(void *, int, void **v) { v[0] = &ctx; v[1] = &ctx; return 0; }
  int screen_create_window(void **w, void *) { *w = &parentw; return 0; }
  int screen_destroy_window(void *w) { calls.push_back(w == &rwin ? "destroy output window" : "destroy parent"); return 0; }
  int screen_create_window_group(void *, const char *g) { calls.push_back(std::string("group ") + g); return 0; }
  int screen_create_window_buffers(void *, int) { return 0; }
  int screen_set_window_property_iv(void *w, int p, const int *v) { if (w == &rwin) calls.push_back("output window " + std::to_string(p) + " " + std::to_string(v[0])); return 0; }
  int screen_set_window_property_pv(void *, int, void **) { return 0; }
  int screen_get_window_property_iv(void *, int p, int *v) {
    if (p == 5) { v[0] = 896; v[1] = 576; } else if (p == 41) { v[0] = 32; v[1] = 24; } else if (p == 42 || p == 40) { v[0] = 800; v[1] = 480; }
    else if (p == 14) *v = 12; return 0; }
  int screen_get_window_property_cv(void *w, int, int, char *id) { strcpy(id, w == &rwin ? winid.c_str() : "other"); return 0; }
  int screen_get_window_property_pv(void *, int, void **v) { *v = &buf; return 0; }
  int screen_post_window(void *, void *, int, const int *, int) { calls.push_back("anchor post"); return 0; }
  int screen_create_event(void **e) { *e = &ev; return 0; }
  int screen_destroy_event(void *) { return 0; }
  int screen_get_event(void *, void *, unsigned long long) { return 0; }
  int screen_get_event_property_iv(void *, int, int *v) {
    if (pending == 1) { *v = 1; return 0; } if (closeWindow == 1) { *v = 3; return 0; } *v = 0; return 0; }
  int screen_get_event_property_pv(void *, int, void **v) {
    *v = &rwin; if (pending == 1) pending = 2; if (closeWindow == 1) closeWindow = 2; return 0; }
  int screen_create_pixmap(void **p, void *) { *p = &pixmap; return 0; }
  int screen_destroy_pixmap(void *) { return 0; }
  int screen_set_pixmap_property_iv(void *, int p, const int *v) { if (p == 5) calls.push_back("pixmap " + std::to_string(v[0]) + "x" + std::to_string(v[1])); if (p == 48) calls.push_back("pixmap usage " + std::to_string(v[0])); return 0; }
  int screen_create_pixmap_buffer(void *) { return 0; }
  int screen_get_pixmap_property_pv(void *, int, void **v) { *v = &buf; return 0; }
  int screen_get_buffer_property_pv(void *, int, void **v) { *v = px; return 0; }
  int screen_get_buffer_property_iv(void *, int p, int *v) { if (p == 44) *v = 522 * 4; else if (p == 5) { v[0] = 522; v[1] = 313; } else *v = 8; return 0; }
  // the rest
  unsigned long process_id() { return 123456; }
  unsigned long long now_us() { return t += 70000; }
  void sleep_ms(unsigned) {}
  int open_endpoint(const char *n) { calls.push_back(std::string("endpoint ") + n); return ++endpointTries >= 2 ? 7 : -1; }
  void close_endpoint(int) { calls.push_back("endpoint close"); }
  int read_picture(void *, void *) {
    if (writeNothing) return 0;
    for (int i = 0; i < 522 * 313; i++) { px[i * 4] = (unsigned char)readColour; px[i * 4 + 1] = 2; px[i * 4 + 2] = 3; px[i * 4 + 3] = 0; }
    return 0; }
  int send_packet(int, unsigned type, const void *d, unsigned n, const unsigned long long *ts) {
    packets.push_back({type, std::vector<unsigned char>((const unsigned char *)d, (const unsigned char *)d + n)});
    if (ts) packets.back().second.insert(packets.back().second.begin(), 0xee);  // marks "with timestamp"
    return 0; }
  void *malloc_(unsigned long n) { return malloc(n); }
  void free_(void *p) { free(p); }
  void *mutex_new() { pthread_mutex_init(&m, 0); return &m; }
  void lock(void *x) { pthread_mutex_lock((pthread_mutex_t *)x); }
  bool trylock(void *x) { return pthread_mutex_trylock((pthread_mutex_t *)x) == 0; }
  void unlock(void *x) { pthread_mutex_unlock((pthread_mutex_t *)x); }
  bool thread_start(void *(*f)(void *), void *a) { return pthread_create(&th, 0, f, a) == 0; }
  void thread_join() { pthread_join(th, 0); }
};
static Fake A;
static pip::Decoder<Fake> D;
static unsigned char out[620 * 313 * 4];
static const unsigned char SPS[] = {0, 0, 0, 1, 0x67, 1, 2, 3}, PPS[] = {0, 0, 0, 1, 0x68, 4, 5}, IDR[] = {0, 0, 0, 1, 0x65, 9, 9, 9},
  P[] = {0, 0, 0, 1, 0x41, 7, 7};
int main(int argc, char **argv) {
  pip::g_log = say;
  std::string mode = argv[1];
  D.init(&A);
  bool o = D.open();
  printf("open %d\n", o);
  if (mode == "setup") {
    for (auto &c : A.calls) printf("CALL %s\n", c.c_str());
    printf("OUT %s\nIN %s\n", A.outUrl.c_str(), A.inUrl.c_str());
    for (auto &p : A.packets) { printf("PKT %u", p.first); for (auto b : p.second) printf(" %02x", b); printf("\n"); }
    D.close(); return 0;
  }
  if (mode == "first") {
    unsigned char au1[64]; memcpy(au1, P, sizeof P);
    printf("p first %d\n", D.decode(au1, sizeof P));
    unsigned char au[64]; unsigned n = 0;
    memcpy(au + n, SPS, sizeof SPS); n += sizeof SPS; memcpy(au + n, PPS, sizeof PPS); n += sizeof PPS; memcpy(au + n, IDR, sizeof IDR); n += sizeof IDR;
    printf("idr %d\n", D.decode(au, n));
    printf("p %d\n", D.decode(P, sizeof P));
    for (size_t i = 2; i < A.packets.size(); i++) { printf("PKT %u", A.packets[i].first); for (auto b : A.packets[i].second) printf(" %02x", b); printf("\n"); }
    D.close(); return 0;
  }
  unsigned char au[64]; unsigned n = 0;
  memcpy(au + n, SPS, sizeof SPS); n += sizeof SPS; memcpy(au + n, PPS, sizeof PPS); n += sizeof PPS; memcpy(au + n, IDR, sizeof IDR); n += sizeof IDR;
  if (mode == "nowindow") { A.pending = 5; D.decode(au, n); int r = 0; for (int i = 0; i < 100 && r == 0; i++) r = D.poll(out); printf("poll %d\n", r); return 0; }
  printf("before input %d\n", D.poll(out));
  D.decode(au, n);
  int r1 = D.poll(out), r2 = D.poll(out);
  printf("poll %d %d\n", r1, r2);
  for (auto &c : A.calls) if (c.find("output window") == 0) printf("CALL %s\n", c.c_str());
  printf("PIX %02x%02x%02x%02x %02x%02x%02x%02x %02x%02x%02x%02x\n", out[0], out[1], out[2], out[3],
         out[49 * 4], out[49 * 4 + 1], out[49 * 4 + 2], out[49 * 4 + 3], out[571 * 4], out[571 * 4 + 1], out[571 * 4 + 2], out[571 * 4 + 3]);
  if (mode == "nothing") { A.writeNothing = 1; printf("nothing %d\n", D.poll(out)); }
  if (mode == "closed") { A.closeWindow = 1; printf("closed %d\n", D.poll(out)); }
  if (mode == "worker") {
    pip::Capture<Fake> C; A.readColour = 150;
    printf("worker %d\n", C.start(&A, &D));
    int got = 0; for (int i = 0; i < 2000 && got == 0; i++) { got = C.take(out); usleep(1000); }
    printf("take %d colour %d\n", got, out[49 * 4]);
    C.stop();
  }
  D.close();
  printf("closed all\n");
  return 0;
}
'''


class PipDecoder(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN)
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++11', '-O1', '-DPIP_HOST', '-I', str(ROOT), '-o', cls.exe, str(d / 'm.cpp'), '-lpthread'],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def run_mode(self, mode):
        return subprocess.run([self.exe, mode], capture_output=True, text=True, timeout=60).stdout

    def test_setup_as_nbt_aad(self):
        out = self.run_mode('setup')
        self.assertIn('open 1', out, out)
        calls = [l[5:] for l in out.splitlines() if l.startswith('CALL ')]
        self.assertIn('group kombi_hw_group_123456_1', calls)
        self.assertIn('pixmap 522x313', calls)
        self.assertIn('pixmap usage 14', calls)
        self.assertIn('context kombi_hw_123456 384', calls)            # mode 0600
        self.assertIn('context parameters prefetch_mode=-1;VideoDecoderLowLatencyMode=1;ColorSpaceMode=1;', calls)
        self.assertIn('output parameters 3 mmf.SCREEN_WRITER_DISABLE_CADENCE=1;mmf.SCREEN_WRITER_DISABLE_MEDIACLOCK=1;'
                      'mmf.SCREEN_WRITER_POST_BUFFER_NOSYNC=1;', calls)
        self.assertLess(calls.index('connect'), calls.index('play'))
        self.assertIn('OUT screen:/any?winid=53456&nodstviewport=0&dstx=0&dsty=0&dstw=800&dsth=480&wingrp=kombi_hw_group_123456_1', out)
        self.assertIn('IN mdevpush:/dev/name/local/kombi_hw_123456?fourcc=H264&queue_capacity=8&video.frame_rate=30&video.depth=16'
                      '&video.width=800&video.height=480', out)
        pk = [l for l in out.splitlines() if l.startswith('PKT ')]
        self.assertEqual(pk[0], 'PKT 5 01 00 00 00')                    # sync 1 (little endian u32)
        self.assertEqual(pk[1], 'PKT 2 ' + ' '.join('%02x' % b for b in
                         b''.join(v.to_bytes(4, 'little') for v in (2, 0x48323634, 800, 480, 16, 30, 0, 0))))
        self.assertEqual(calls.count('endpoint /dev/name/local/kombi_hw_123456'), 2)  # tried until it appears

    def test_first_access_unit(self):
        out = self.run_mode('first')
        self.assertIn('p first -1', out)
        self.assertIn('no SPS / PPS / IDR', out)
        self.assertIn('idr 0', out)
        self.assertIn('p 0', out)
        pk = [l for l in out.splitlines() if l.startswith('PKT ')]
        self.assertEqual(pk[0], 'PKT 4 00 00 00 01 67 01 02 03 00 00 00 01 68 04 05')   # only SPS + PPS
        self.assertTrue(pk[1].startswith('PKT 3 ee 00 00 00 01 67'))      # the whole unit, with a timestamp
        self.assertEqual(pk[2], 'PKT 3 ee 00 00 00 01 41 07 07')

    def test_readback(self):
        out = self.run_mode('readback')
        self.assertIn('before input 0', out)
        self.assertIn('poll 1 0', out, out)                              # a picture, then the same one not handed on
        self.assertIn('CALL output window 51 0', out)                    # the renderer's window hidden at once
        self.assertIn('CALL output window 54 -1000', out)
        self.assertIn('PIX 000000ff 640203ff 000000ff', out)             # sides black, the picture opaque from x 49

    def test_failures(self):
        self.assertIn('nothing -1', self.run_mode('nothing'))
        out = self.run_mode('closed')
        self.assertIn('closed -1', out)
        self.assertIn('renderer closed its window', out)
        out = self.run_mode('nowindow')
        self.assertIn('poll -1', out)
        self.assertIn('no output window 5 s', out)

    def test_capture_worker(self):
        out = self.run_mode('worker')
        self.assertIn('worker 1', out)
        self.assertIn('take 1 colour 150', out, out)
        self.assertIn('closed all', out)


if __name__ == '__main__':
    unittest.main()
