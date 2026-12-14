// hudseen.h — factory signs for the clusterhud service (part of hud.h, inside namespace hud).
//
// With the installer's cluster "chs" the clusterhud service is the one MOST sender (librghook-chs.so hands it CarPlay's pictures).
// It has a DSI client of its own, and a DSI client gets only the messages addressed to it: in the MINI F54 (2026-12-09) the
// service never saw BMW's navigation draw, so BMW's arrow drew over ours, then the HUD stayed blank until the service was
// restarted. This plugin's client, inside HmiMain3D, sees all HUDTerminal traffic ("HUD seen 0101>205a ..."), so it forwards
// what the service needs to its UDP port as CHS_M_SEEN (clusterhud docs/PROTOCOL.md, "Factory signs"):
//   * the cluster's answers (ResultAck, op D) to another client's drawing calls on 82/xx (200..22B, C03..C09): what this
//     client sees of BMW's navigation drawing. Every car log so far has only those ("HUD seen 0101>201f ... op d", the
//     navigation's client on the F06, issue #28), never a call another client of this unit sent. They include the navigation's
//     set-up and text answers (200 / 22B / 210), answers to the service (dst its device: it ignores them) and copies of answers
//     to the service's own calls (F54: 204 / 219 / 21B to 201f, data equal to the call's): the service drops those by function,
//     length and FNV-1a hash over the whole data, which is why the hash is of all of it;
//   * another client's drawing calls themselves (op <= 8), except our own (isOurs), should a unit deliver them;
//   * HUDSelection status (C01, op C) from anyone but us;
//   * CarPlay's night mode (24/70 CD7), for the service's day / night colours.
// No session, no answer: one datagram of up to 8 records (52 bytes each: addresses, FBlock, instance, op, function, the first 32
// data bytes, the whole length, the hash), header + 424 bytes, little endian.
// Rate: a datagram goes when 8 records are waiting, or when the oldest has waited 100 ms, never sooner than 50 ms after the last
// (at most 20 a second, 160 records). A record that finds the queue full and the gap not over is left out and counted
// (`dropped` in the next datagram). What is left goes with the next MOST message of any kind (the cluster answers the service's
// calls all the time while it draws) or at the worker's next cycle (0.3-1 s).
// Neither side ever waits for the other: the DSI thread and the worker each take the queue with a try-lock and drop / skip when
// it is held; sendto has MSG_DONTWAIT. No service running: the datagrams go nowhere (UDP), nothing else happens.
// Switch: none; on when carplaymenu/cluster says "chs" (read when the worker starts). Tests set g_seenOn / g_seenPort.
#pragma once

#ifndef HUD_CHS_PORT
#define HUD_CHS_PORT 42890  // clusterhud's CHS_PORT (src/proto/chs_wire.h)
#endif

const u32 kSeenMax = 8, kSeenData = 32, kSeenGapMs = 50, kSeenHoldMs = 100;
struct SeenRec {
  u16 src, dst, fkt;
  u8 fb, inst, op, n;
  u32 t, full, hash;
  u8 d[32];
};
volatile int g_seenOn;  // 1: forward (cluster "chs")
u32 g_seenPort = HUD_CHS_PORT;
SeenRec g_seenQ[kSeenMax];
volatile u32 g_seenN, g_seenDropped, g_seenLast, g_seenDgrams, g_seenRecs, g_seenLostTotal;
volatile int g_seenLock, g_seenFd = -1, g_seenFailed;
int (*g_seenSocket)(int, int, int);
long (*g_seenSendto)(int, const void *, unsigned long, int, const void *, unsigned);

// the installer's cluster file (HUD_SWITCHES "cluster", as kombiOnly reads it): "chs"
bool seenWanted() {
  int fd = open(HUD_SWITCHES "cluster", 0);
#ifdef HUD_NO_MOST
  // 2.0.0-beta.7: clusterhud is the one MOST sender whatever the file says, except with the Ethernet KOMBI ("kombi")
  if (fd < 0)
    return true;
#else
  if (fd < 0)
    return false;
#endif
  char b[8] = { 0 };
  long n = read(fd, b, sizeof b - 1);
  close(fd);
#ifdef HUD_NO_MOST
  return !(n >= 1 && b[0] == 'k');
#endif
  return n >= 3 && b[0] == 'c' && b[1] == 'h' && b[2] == 's';
}

// the socket: libsocket.so.3 by dlsym (HmiMain3D links it; no new import), the process's own symbols on the Mac (tests)
bool seenSocket() {
  if (g_seenFd >= 0)
    return true;
  if (g_seenFailed)
    return false;
  void *h = 0;
  const char *const kLibs[3] = { "libsocket.so.3", "libsocket.so.2", "libsocket.so" };
  for (u32 i = 0; i < 3 && !h; i++)
    h = dlopen(kLibs[i], 2 /* RTLD_NOW */);
  if (!h)
    h = dlopen(0, 2);
  if (h) {
    g_seenSocket = (int (*)(int, int, int))dlsym(h, "socket");
    g_seenSendto = (long (*)(int, const void *, unsigned long, int, const void *, unsigned))dlsym(h, "sendto");
  }
  int fd = g_seenSocket && g_seenSendto ? g_seenSocket(2 /* AF_INET */, 2 /* SOCK_DGRAM */, 0) : -1;
  if (fd < 0) {
    g_seenFailed = 1;
    if (g_log)
      g_log("CarPlayMenu: HUD: no UDP socket for clusterhud's factory signs");
    return false;
  }
  g_seenFd = fd;
  return true;
}

void put16(u8 *p, u32 v) {
  p[0] = (u8)v;
  p[1] = (u8)(v >> 8);
}
void put32(u8 *p, u32 v) {
  p[0] = (u8)v;
  p[1] = (u8)(v >> 8);
  p[2] = (u8)(v >> 16);
  p[3] = (u8)(v >> 24);
}

// one datagram of what is queued; the caller holds g_seenLock
void seenSend(u32 now) {
  u32 n = g_seenN;
  if (!n || !seenSocket())
    return;
  static u8 b[16 + 8 + kSeenMax * 52];
  memset(b, 0, sizeof b);
  put32(b, 0x31534843u);  // CHS_MAGIC "CHS1"
  put16(b + 4, 1);        // CHS_WIRE_VERSION
  put16(b + 6, 16);       // CHS_M_SEEN
  put32(b + 8, 0);        // session 0: none needed
  put32(b + 12, ++g_seenDgrams);
  b[16] = (u8)n;
  put16(b + 18, g_seenDropped > 0xffff ? 0xffff : g_seenDropped);
  for (u32 k = 0; k < n; k++) {
    const SeenRec &r = g_seenQ[k];
    u8 *o = b + 24 + k * 52;
    put16(o, r.src);
    put16(o + 2, r.dst);
    o[4] = r.fb;
    o[5] = r.inst;
    o[6] = r.op;
    o[7] = r.n;
    put16(o + 8, r.fkt);
    u32 age = now - r.t;
    put16(o + 10, age > 0xffff ? 0xffff : age);
    put32(o + 12, r.full);
    put32(o + 16, r.hash);
    memcpy(o + 20, r.d, r.n);
  }
  struct {
    u8 len, family;
    u16 port;  // network order
    u32 addr;
    u8 zero[8];
  } to;  // BSD sockaddr_in (QNX io-pkt, the Mac)
  memset(&to, 0, sizeof to);
  to.len = sizeof to;
  to.family = 2;
  to.port = (u16)((g_seenPort & 255) << 8 | (g_seenPort >> 8 & 255));
  to.addr = 0x0100007fu;  // 127.0.0.1 in network order
  g_seenSendto(g_seenFd, b, sizeof b, 0x80 /* MSG_DONTWAIT */, &to, sizeof to);
  g_seenRecs += n;
  g_seenN = 0;
  g_seenDropped = 0;
  g_seenLast = now ? now : 1;
  if (g_seenDgrams == 1 && g_log)
    g_log("CarPlayMenu: HUD: first factory signs sent to clusterhud");
}

bool seenGapOver(u32 now) {
  return !g_seenLast || now - g_seenLast >= kSeenGapMs;
}

// a message onData chose (DSI thread)
void seenNote(u16 src, u16 dst, u8 fb, u8 inst, u8 op, u16 fkt, const u8 *d, u32 n) {
  if (!g_seenOn)
    return;
  u32 now = nowMs();
  if (__sync_lock_test_and_set(&g_seenLock, 1)) {  // the worker is sending: this one is left out
    g_seenDropped++;
    g_seenLostTotal++;
    return;
  }
  if (g_seenN == kSeenMax && seenGapOver(now))
    seenSend(now);
  if (g_seenN < kSeenMax) {
    SeenRec &r = g_seenQ[g_seenN];
    r.src = src;
    r.dst = dst;
    r.fb = fb;
    r.inst = inst;
    r.op = op;
    r.fkt = fkt;
    r.n = (u8)(n > kSeenData ? kSeenData : n);
    r.t = now;
    r.full = n;
    r.hash = hashOf(d, n);
    memcpy(r.d, d, r.n);
    g_seenN++;
  } else {
    g_seenDropped++;
    g_seenLostTotal++;
  }
  if (g_seenN && seenGapOver(now) && (g_seenN == kSeenMax || now - g_seenQ[0].t >= kSeenHoldMs))
    seenSend(now);
  __sync_lock_release(&g_seenLock);
}

// what still waits goes now when the gap allows: the worker every cycle (all), onData on every message (once the oldest has
// waited kSeenHoldMs), so a tail goes with the next message of any kind
void seenFlush(bool all) {
  if (!g_seenOn || !g_seenN)
    return;
  if (__sync_lock_test_and_set(&g_seenLock, 1))
    return;
  u32 now = nowMs();
  if (g_seenN && seenGapOver(now) && (all || now - g_seenQ[0].t >= kSeenHoldMs))
    seenSend(now);
  __sync_lock_release(&g_seenLock);
}

// which messages go (onData's view of one HUDTerminal message; normal: not the send status of one of ours)
void seenHud(u16 src, u16 dst, u8 inst, u16 fkt, u8 op, bool normal, const u8 *d, u32 n) {
  if (!g_seenOn || src == g_self || !normal)
    return;
  bool drawing = (fkt >= 0x200 && fkt <= 0x22B) || (fkt >= 0xC03 && fkt <= 0xC09);
  if ((op <= 8 && drawing && !isOurs(fkt, d, n)) || (fkt == 0xC01 && op == 0xC) ||
      (op == kOpResultAck && dst != g_self && drawing && !isOurs(fkt, d, n)))
    seenNote(src, dst, kFBlock, inst, op, fkt, d, n);
}
