"""src/pipplayer.h end to end on the Mac: a feeder thread plays the alt-screen probe (access units over loopback TCP, then the end),
a fake renderer / Screen plays the unit's libraries (the capture gives a picture once the decoder has input), and test_pip.py's fake
peers play the G30 cluster (discovery, DisplaySink, Guidance). Checked for both switch settings: the decoder opened by the first unit,
the first picture connecting the sink, opening the window and the guidance, and being posted with the map metadata; a HUD sink giving
the HUD metadata; the feed's end cancelling the guidance, unsubscribing and removing window and renderer context."""
import subprocess
import tempfile
import unittest
from pathlib import Path

from test_pip import Peers, ROOT

MAIN = r'''
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <pthread.h>
#include <unistd.h>
#include <arpa/inet.h>
#include "src/pipplayer.h"
static void say(const char *t) { printf("LOG %s\n", t); fflush(stdout); }
struct Fake {
  // handles
  int ctx, dsp[2], outWin, outBuf, parentw, rwin, ev, pixmap, capBuf, conn, rend;
  unsigned char capPx[522 * 4 * 313], outMem[800 * 480 * 4];
  std::string winid; int pendingWin = 0, posts = 0, visible = 0, ctxCount = 0, destroyedOut = 0, destroyedCtx = 0;
  std::vector<std::string> calls; unsigned long long t = 1000000;
  pthread_t th; pthread_mutex_t m;
  void *mmr_connect(const char *) { return &conn; }
  void mmr_disconnect(void *) { calls.push_back("renderer disconnect"); }
  void *mmr_context_create(void *, const char *n, unsigned, unsigned) { calls.push_back(std::string("renderer context ") + n); return &rend; }
  void mmr_context_destroy(void *) { calls.push_back("renderer context destroy"); }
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
  // Screen: two contexts (the decoder's and the output's), two displays, the output window with its own 800 x 480 buffer
  int screen_create_context(void **c, int) { *c = &ctx; ctxCount++; return 0; }
  int screen_destroy_context(void *) { destroyedCtx++; return 0; }
  int screen_get_context_property_iv(void *, int, int *v) { *v = 2; return 0; }
  int screen_get_context_property_pv(void *, int, void **v) { v[0] = &dsp[0]; v[1] = &dsp[1]; return 0; }
  int screen_get_display_property_iv(void *, int, int *v) { v[0] = 800; v[1] = 480; return 0; }
  int screen_create_window(void **w, void *) { static int n = 0; *w = n++ == 0 ? (void *)&parentw : (void *)&outWin; return 0; }
  int screen_destroy_window(void *w) { if (w == &outWin) destroyedOut++; return 0; }
  int screen_create_window_group(void *, const char *) { return 0; }
  int screen_create_window_buffers(void *, int) { return 0; }
  std::vector<int> iv[64];
  int screen_set_window_property_iv(void *w, int p, const int *v) {
    if (w == &outWin) { iv[p] = {v[0], (p == 5 || p == 40 || p == 42 || p == 35) ? v[1] : 0}; if (p == 51) visible = v[0]; } return 0; }
  void *outDisplay = 0;
  int screen_set_window_property_pv(void *w, int p, void **v) { if (w == &outWin && p == 11) outDisplay = *v; return 0; }
  int screen_set_window_property_cv(void *, int, int, const char *) { return 0; }
  int screen_get_window_property_iv(void *w, int p, int *v) {
    if (w == &outWin) { if (p == 53) { *v = 2; return 0; } if (iv[p].empty()) return -1; v[0] = iv[p][0]; v[1] = iv[p][1]; return 0; }
    if (p == 5) { v[0] = 896; v[1] = 576; } else if (p == 41) { v[0] = 32; v[1] = 24; } else if (p == 42 || p == 40) { v[0] = 800; v[1] = 480; } else if (p == 14) *v = 12;
    return 0; }
  int screen_get_window_property_cv(void *w, int, int, char *id) { strcpy(id, w == &rwin ? winid.c_str() : "x"); return 0; }
  int screen_get_window_property_pv(void *w, int p, void **v) {
    if (w == &outWin) { if (p == 11) { *v = outDisplay; return 0; } if (p == 37) { v[0] = &outBuf; v[1] = &outBuf; return 0; } }
    *v = &capBuf; return 0; }
  int screen_post_window(void *w, void *, int, const int *, int) { if (w == &outWin) posts++; return 0; }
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
  int screen_get_buffer_property_pv(void *b, int, void **v) { *v = b == &outBuf ? (void *)outMem : (void *)capPx; return 0; }
  int screen_get_buffer_property_iv(void *b, int p, int *v) {
    if (b == &outBuf) { if (p == 44) *v = 3200; else if (p == 5) { v[0] = 800; v[1] = 480; } else *v = 8; return 0; }
    if (p == 44) *v = 522 * 4; else if (p == 5) { v[0] = 522; v[1] = 313; } else *v = 8; return 0; }
  unsigned long process_id() { return 4242; }
  unsigned long long now_us() { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return (unsigned long long)s.tv_sec * 1000000 + s.tv_nsec / 1000; }
  void sleep_ms(unsigned ms) { usleep(ms * 1000); }
  int open_endpoint(const char *) { return 9; }
  void close_endpoint(int) {}
  int read_picture(void *, void *) { for (int i = 0; i < 522 * 313; i++) { capPx[i * 4] = 77; capPx[i * 4 + 1] = 88; capPx[i * 4 + 2] = 99; } return 0; }
  int send_packet(int, unsigned type, const void *, unsigned n, const unsigned long long *) { if (type == 3) calls.push_back("unit " + std::to_string(n)); return 0; }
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
static pip::Player<Fake> P;
static int feedListen;
static void *feeder(void *) {  // the probe: a keyframe unit, three more, a pause, the end
  int c = accept(feedListen, 0, 0);
  const unsigned char key[] = {0,0,0,1,0x67,1,2,3, 0,0,0,1,0x68,4,5, 0,0,0,1,0x65,9,9,9}, p[] = {0,0,0,1,0x41,7,7};
  auto send1 = [&](const unsigned char *d, unsigned n) { unsigned char h[4] = {(unsigned char)(n >> 24), (unsigned char)(n >> 16), (unsigned char)(n >> 8), (unsigned char)n};
    write(c, h, 4); write(c, d, n); };
  send1(key, sizeof key);
  for (int i = 0; i < 3; i++) { usleep(50000); send1(p, sizeof p); }
  usleep(1500000);  // pictures, sink, window, guidance meanwhile
  close(c);
  return 0;
}
int main(int argc, char **argv) {
  pip::g_log = say;
  pip::Config c; c.g30();
  const unsigned char lo[4] = {127, 0, 0, 1};
  memcpy(c.cluster, lo, 4); memcpy(c.producer, lo, 4);
  c.sinkPort = atoi(argv[1]); c.guidancePort = atoi(argv[2]); c.discoveryPort = atoi(argv[3]);
  c.producerAddress = atoi(argv[4]) != 0; c.ownController = atoi(argv[5]) != 0;
  feedListen = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {0}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(0x7f000001);
  bind(feedListen, (struct sockaddr *)&a, sizeof a); listen(feedListen, 1);
  socklen_t al = sizeof a; getsockname(feedListen, (struct sockaddr *)&a, &al);
  pthread_t ft; pthread_create(&ft, 0, feeder, 0);
  bool ok = P.init(&A, c) && P.connectFeed(ntohs(a.sin_port));
  printf("player %d\n", ok); fflush(stdout);
  int steps = 0;
  while (ok && P.step()) steps++;
  int postsBefore = A.posts;
  printf("ended after %d steps: posts %d visible %d sink %d meta %02x%02x %02x %02x%02x pixel %02x%02x%02x%02x\n", steps, A.posts, A.visible, (int)P.pip.sink,
         A.outMem[0], A.outMem[1], A.outMem[4], A.outMem[18], A.outMem[19],
         A.outMem[3200 + 49 * 4], A.outMem[3200 + 49 * 4 + 1], A.outMem[3200 + 49 * 4 + 2], A.outMem[3200 + 49 * 4 + 3]);
  P.stop();
  pthread_join(ft, 0);
  for (auto &s : A.calls) printf("CALL %s\n", s.c_str());
  printf("after stop: output window destroyed %d contexts destroyed %d of %d posts %d\n", A.destroyedOut, A.destroyedCtx, A.ctxCount, A.posts - postsBefore);
  return 0;
}
'''


class PipPlayer(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        d = Path(cls.tmp.name)
        (d / 'm.cpp').write_text(MAIN)
        cls.exe = str(d / 'm')
        subprocess.run(['c++', '-std=c++14', '-O1', '-DPIP_HOST', '-I', str(ROOT), '-o', cls.exe, str(d / 'm.cpp'), '-lpthread'],
                       check=True)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def play(self, address, controller, **kw):
        p = Peers(**kw)
        try:
            out = subprocess.run([self.exe, *map(str, p.ports()), str(address), str(controller)], capture_output=True, text=True,
                                 timeout=60).stdout
        finally:
            p.close()
        return out, p

    def check(self, out, p, first_methods, meta):
        self.assertIn('player 1', out, out)
        self.assertIn('pip: decoder ready', out)
        self.assertIn('CALL renderer context kombi_hw_4242', out)
        self.assertEqual([l for l in out.splitlines() if l.startswith('CALL unit')], ['CALL unit 23'] + ['CALL unit 7'] * 3)
        self.assertIn('pip: Screen: first picture posted', out)
        self.assertIn(meta, out, out)
        self.assertIn('pixel 4d5863ff', out)                         # the capture's picture from x 49, opaque
        self.assertEqual([c[0] for c in p.calls[:len(first_methods)]], first_methods)
        self.assertEqual(len(p.calls), len(first_methods) + 97 + 6)  # the route start, then the cancel at the end
        self.assertEqual(p.sd[-1][35], 0)                            # unsubscribed
        self.assertIn('CALL renderer context destroy', out)
        self.assertIn('after stop: output window destroyed 1 contexts destroyed 2 of 2 posts 0', out)
        self.assertIn('pip: session ended (cancelled', out)

    def test_defaults_factory_instance(self):
        out, p = self.play(0, 0)
        self.check(out, p, [2, 3, 4], 'posts 1 visible 1 sink 1 meta 5678 01 0fa2')
        self.assertIn('factory instance 0xC8', out)

    def test_own_controller_and_address(self):
        out, p = self.play(1, 1)
        self.check(out, p, [1, 2, 3, 4], 'posts 1 visible 1 sink 1 meta 5678 01 0fa2')
        self.assertIn('own controller', out)

    def test_hud_sink(self):
        out, p = self.play(0, 0, w=277, h=160, sel=0)
        self.assertIn('posts 1 visible 1 sink 2 meta 5678 00 0fa1', out, out)


if __name__ == '__main__':
    unittest.main()
