// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// CarPlay's cluster screen (stream 111, src/altscreen.h) as the G30 "IC High" picture-in-picture: the instrument display's map window
// (DisplaySink selection 1, 620 x 313) or the windscreen HUD's (selection 0, 277 x 160), both cut from one 800 x 480 PiP resource.
// A port of NBT-AAD's car-verified G30 PiP (PR 232, milestone-7/src/cluster: profiles/g30.hpp, video/native/control.hpp,
// native_methods.inc, presentation.hpp, native_metadata.hpp; verified there on a G30 with NBT EVO 007.039.008) to this freestanding
// plugin: no STL, no floating point, no division by a variable (udiv below), fixed buffers, socket calls looked up at run time.
//
// The exchange, as NBT-AAD does it (all SOME/IP, the cluster at 160.48.199.96):
//   1. DisplaySink (service 0xB009, TCP 30503): connect from the producer address, then subscribe to event group 1 through service
//      discovery (UDP 30490) with an endpoint option that names that connection's local port. The cluster answers newDisplaySink
//      (0xB009/0x8001: scale double, width u16, height u16, selection u8): 620 x 313 / 1 = the instrument display, 277 x 160 / 0 =
//      the HUD; anything else is refused. The producer acknowledges with the factory's completion (0xB009/0x0001, the selection).
//      The subscription is renewed every 10 s (TTL 30) and ended with TTL 0.
//   2. Guidance (service 0xB006, TCP 30502): create a controller (method 1: "BMW.IC.Guidance", "ICGuidanceController", "BMW AG"),
//      check the PiP resource 0x02000000 (2), configure it (3: 800 x 480, colour depth 0, packaging 1), activate it (4), then replay
//      the captured route start (kombitemplate.h phase_b) with the controller's handle, the detailed maneuver's high-guidance
//      resource set to the PiP resource, a 1000 m GS3 threshold, and the road and distance labels emptied. Stop: the captured
//      6-frame cancel. One RPC at a time; cookies (0xFFFF8000) skipped; a reply that is not the matching E_OK fails the session.
//   3. The picture: an 800 x 480 BGRA backing whose row 0 is the 84-byte metadata (picture counter, plane, configuration), the
//      content from row 1: 522 x 313 with 49-pixel black sidebars for the instrument display, 267 x 160 with 5-pixel sides for the
//      HUD. Posted through a Screen window on display index 1 (NBT-AAD: window "268444456", the factory's is 1056).
// Unlike kombi.h (which never calls method 1: there the factory owns the guidance instance), the PiP creates and cancels its own
// controller, as NBT-AAD's does.
//
// Here: the profile, the metadata row, the packing, every message's bytes, and the session (sockets) — host-tested against fake
// DisplaySink / discovery / Guidance peers (tests/test_pip.py). Not here yet: decoding the H.264 on the unit and the Screen window
// (pipScreen / pipDecoder below are the interface; their QNX side needs NBT-AAD's Screen binding and renderer setup), and the
// producer address 160.48.199.120 on vlan73. Nothing of this has run in a car.
#pragma once

#include <stdint.h>
#include <stddef.h>
#include "kombitemplate.h"

#ifdef PIP_HOST
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#else
extern "C" {
void *dlopen(const char *, int);
void *dlsym(void *, const char *);
int usleep(unsigned);
int close(int);
void *memcpy(void *, const void *, __SIZE_TYPE__);
void *memset(void *, int, __SIZE_TYPE__);
int memcmp(const void *, const void *, __SIZE_TYPE__);
}
#endif

namespace pip {

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
namespace T = nbt::kombinav::tmpl;

void (*g_log)(const char *) = 0;

// ---- the G30 profile (NBT-AAD profiles/g30.hpp, verified on 007.039.008) ----------------------------------------------------------
enum {
  kBackW = 800,
  kBackH = 480,
  kStride = kBackW * 4,
  kClusterW = 620,
  kClusterH = 313,
  kClusterSel = 1,
  kClusterFitW = 522,
  kClusterPad = 49,
  kHudW = 277,
  kHudH = 160,
  kHudSel = 0,
  kHudFitW = 267,  // (800 * 160 + 240) / 480
  kHudPad = 5,
  kContentY = 1,
  kColorDepth = 0,
  kPackaging = 1,
  kMetaBytes = 84,
  kGuidancePort = 30502,
  kSinkPort = 30503,
  kDiscoveryPort = 30490
};
const u32 kResource = 0x02000000;
const u16 kClientId = 0x434E;  // NBT-AAD's PiP client id

enum Sink {
  kNoSink,
  kClusterSink,
  kHudSink
};
enum Meta {
  kMetaMap = 0,
  kMetaManeuver = 1,
  kMetaHudMap = 2
};

inline void put16(u8 *d, u32 v) {
  d[0] = (u8)(v >> 8);
  d[1] = (u8)v;
}
inline void put32(u8 *d, u32 v) {
  put16(d, v >> 16);
  put16(d + 2, v);
}
inline u32 get16(const u8 *s) {
  return (u32)s[0] << 8 | s[1];
}
inline u32 get32(const u8 *s) {
  return get16(s) << 16 | get16(s + 2);
}
// n / d by shift and subtract (QNX's libc has no __aeabi_uidiv)
inline u32 udiv(u32 n, u32 d) {
  if (!d)
    return 0;
  u32 q = 0, r = 0;
  for (int i = 31; i >= 0; i--) {
    r = r << 1 | (n >> i & 1);
    if (r >= d) {
      r -= d;
      q |= 1u << i;
    }
  }
  return q;
}

// The 84-byte BGRA metadata row (row 0 of the backing): NBT-AAD's factory templates (window 1056's first bytes in their captures;
// the BE16 picture counter varies). false (nothing written) for an unknown profile.
inline bool metadata(u8 *d, u16 picture, u32 profile = kMetaMap) {
  if (profile != kMetaMap && profile != kMetaManeuver && profile != kMetaHudMap)
    return false;
  memset(d, 0, kMetaBytes);
  put16(d, picture);
  bool hud = profile == kMetaHudMap;
  d[4] = hud ? 0 : 1;  // destination plane
  d[5] = hud ? 1 : 0;  // configuration
  d[7] = 1;
  if (profile != kMetaManeuver) {
    d[18] = 0x0f;
    d[19] = hud ? 0xa1 : 0xa2;
  } else
    d[16] = 0x0f;
  return true;
}

// A decoded picture (BGRA, any size) into the backing for the selected sink: row 0 the metadata, the content from row 1, the
// picture scaled (nearest pixel, fixed point) into the fitted width with opaque black sides; the rest of the backing left as is
// (the caller clears it once). back: kBackH rows of kStride bytes.
inline bool pack(u8 *back, Sink sink, const u8 *src, u32 w, u32 h, u32 stride, u16 picture) {
  if (sink == kNoSink || !w || !h || stride < w * 4)
    return false;
  bool hud = sink == kHudSink;
  u32 cw = hud ? kHudW : kClusterW, ch = hud ? kHudH : kClusterH, fw = hud ? kHudFitW : kClusterFitW,
      pad = hud ? kHudPad : kClusterPad;
  metadata(back, picture, hud ? kMetaHudMap : kMetaMap);
  u32 sx = udiv(w << 16, fw), sy = udiv(h << 16, ch);  // 16.16 steps
  for (u32 y = 0; y < ch; y++) {
    u8 *row = back + (kContentY + y) * kStride;
    const u8 *s = src + (u32)((u32)(y * sy) >> 16) * stride;  // y * sy < 2^32 for h < 65536 / ch... checked by the sizes used
    for (u32 x = 0; x < cw; x++) {
      u8 *p = row + x * 4;
      if (x < pad || x >= pad + fw) {
        p[0] = p[1] = p[2] = 0;
        p[3] = 255;
        continue;
      }
      const u8 *q = s + (((x - pad) * sx) >> 16) * 4;
      p[0] = q[0];
      p[1] = q[1];
      p[2] = q[2];
      p[3] = 255;
    }
  }
  return true;
}

// ---- messages ---------------------------------------------------------------------------------------------------------------------
// Service discovery: subscribe to DisplaySink (0xB009) event group 1, the endpoint our producer address and the sink connection's
// local TCP port; ttl 0 ends it. 56 bytes.
inline u32 subscribe(u8 *p, u16 sdSession, bool reboot, const u8 *producerIp, u16 port, u32 ttl) {
  memset(p, 0, 56);
  put16(p, 0xffff);
  put16(p + 2, 0x8100);
  put32(p + 4, 48);
  put16(p + 10, sdSession);
  p[12] = p[13] = 1;
  p[14] = 2;
  p[16] = reboot ? 0xc0 : 0x40;
  put32(p + 20, 16);
  p[24] = 6;
  p[27] = 0x10;
  put16(p + 28, 0xb009);
  put16(p + 30, 1);
  p[32] = 1;
  p[35] = (u8)ttl;
  put16(p + 38, 1);
  put32(p + 40, 12);
  put16(p + 44, 9);
  p[46] = 4;
  memcpy(p + 48, producerIp, 4);
  p[53] = 6;
  put16(p + 54, port);
  return 56;
}
// DisplaySink.newDisplaySink (29 bytes): the sink it names, or kNoSink (not that message, or a geometry that is not the profile's)
inline Sink parseSink(const u8 *m, u32 n, u32 *w = 0, u32 *h = 0, u32 *sel = 0) {
  if (n != 29 || get32(m) != 0xb0098001 || get32(m + 4) != 21 || m[12] != 1 || m[13] != 1 || m[14] != 2 || m[15])
    return kNoSink;
  if (w)
    *w = get16(m + 24);
  if (h)
    *h = get16(m + 26);
  if (sel)
    *sel = m[28];
  if (get16(m + 24) == kClusterW && get16(m + 26) == kClusterH && m[28] == kClusterSel)
    return kClusterSink;
  if (get16(m + 24) == kHudW && get16(m + 26) == kHudH && m[28] == kHudSel)
    return kHudSink;
  return kNoSink;
}
// the factory's acknowledgement of the selected destination (18 bytes)
inline u32 completion(u8 *p, u32 selection) {
  memset(p, 0, 18);
  put32(p, 0xb0090001);
  put32(p + 4, 10);
  put16(p + 8, 1);
  p[12] = p[13] = p[14] = 1;
  p[16] = (u8)selection;
  return 18;
}
// a Guidance string: BE32 byte length, UTF-16BE BOM, the characters, NUL
inline u32 gstring(u8 *d, const char *t) {
  u32 n = 0;
  while (t[n])
    n++;
  put32(d, 4 + n * 2);
  put16(d + 4, 0xfeff);
  for (u32 i = 0; i < n; i++)
    put16(d + 6 + i * 2, (u8)t[i]);
  put16(d + 6 + n * 2, 0);
  return 8 + n * 2;
}
// method 1's body: create the controller
inline u32 createBody(u8 *b) {
  u32 n = gstring(b, "BMW.IC.Guidance");
  n += gstring(b + n, "ICGuidanceController");
  n += gstring(b + n, "BMW AG");
  put32(b + n, 3);
  put32(b + n + 4, 2);
  put32(b + n + 8, 16);
  return n + 12;
}
// methods 2 / 3 / 4: check, configure and activate the PiP resource (one body, cut to 9 / 28 / 4 bytes, as NBT-AAD sends it)
inline void resourceBody(u8 *b, u32 handle) {
  memset(b, 0, 28);
  put32(b, handle);
  put32(b + 4, kResource);
  b[8] = 2;
  put32(b + 9, 11);
  put32(b + 13, 3);
  put32(b + 17, kResource);
  b[21] = 2;
  put16(b + 22, kBackW);
  put16(b + 24, kBackH);
  b[26] = kColorDepth;
  b[27] = kPackaging;
}
// Keep the maneuver geometry that selects the PiP, empty the template's road (method 3, variant 3) and distance (method 10, variant
// 29) labels, hide the distance bar and unit (NBT-AAD presentation.hpp clearNavigationLabels). false: the frame is not as captured.
inline bool clearLabels(u32 method, u8 *b, u32 &n) {
  if (n < 9)
    return true;
  bool road = method == 3 && b[8] == 3, dist = method == 10 && b[8] == 29;
  if (!road && !dist)
    return true;
  if (n < 23 || b[21] != b[8] || get32(b + 9) != n - 17)
    return false;
  u32 bom = road ? 28 : 44;
  if (n < bom + 4 || get16(b + bom) != 0xfeff)
    return false;
  u32 sb = get32(b + bom - 4);
  if (sb < 4 || (sb & 1) || sb > n - bom || get16(b + bom + sb - 2) != 0)
    return false;
  u32 tail = bom + sb;
  if (dist && tail >= n)
    return false;
  put32(b + bom - 4, 4);
  put16(b + bom + 2, 0);
  for (u32 i = tail; i < n; i++)
    b[bom + 4 + i - tail] = b[i];
  n -= sb - 4;
  put32(b + 9, n - 17);
  if (dist) {
    b[22] = 255;
    b[bom + 4] = 255;
  }
  return true;
}
// the route start's frame i as the PiP sends it (handle, resource, threshold, labels); false: not as captured
inline bool graphFrame(u32 i, u32 handle, u8 *b, u32 &n, u16 &method) {
  const T::Frame &f = T::phase_b[i];
  if (f.len > 512 || f.len < 4)
    return false;
  memcpy(b, f.body, f.len);
  n = (u32)f.len;
  method = f.method;
  put32(b, handle);
  if (f.method == 11 && f.len == 71 && b[8] == 7)
    put32(b + 35, kResource);  // the detailed maneuver's high-guidance resource
  if (f.method == 10 && f.len == 59 && b[8] == 34) {
    put32(b + 38, 0x408f4000);  // 1000.0: a GS3 threshold above the route's 180 m
    put32(b + 42, 0);
  }
  return clearLabels(f.method, b, n);
}

// ---- sockets (as kombi.h: looked up in libsocket on the unit, the host's own in the tests) ----------------------------------------
#ifdef PIP_HOST
struct Sock {
  bool load() {
    return true;
  }
  int socket_(int a, int b, int c) {
    return ::socket(a, b, c);
  }
  int bind_(int f, const void *a, unsigned l) {
    return ::bind(f, (const sockaddr *)a, l);
  }
  int connect_(int f, const void *a, unsigned l) {
    return ::connect(f, (const sockaddr *)a, l);
  }
  int getsockname_(int f, void *a, unsigned *l) {
    socklen_t k = *l;
    int r = ::getsockname(f, (sockaddr *)a, &k);
    *l = k;
    return r;
  }
  long send_(int f, const void *b, unsigned long n, int fl) {
    return ::send(f, b, n, fl);
  }
  long sendto_(int f, const void *b, unsigned long n, int fl, const void *a, unsigned l) {
    return ::sendto(f, b, n, fl, (const sockaddr *)a, l);
  }
  long recv_(int f, void *b, unsigned long n, int fl) {
    return ::recv(f, b, n, fl);
  }
  int setsockopt_(int f, int l, int o, const void *v, unsigned n) {
    return ::setsockopt(f, l, o, v, n);
  }
};
enum {
  kAfInet = AF_INET,
  kSockStream = SOCK_STREAM,
  kSockDgram = SOCK_DGRAM,
  kSolSocket = SOL_SOCKET,
  kSoSndTimeo = SO_SNDTIMEO,
  kSoRcvTimeo = SO_RCVTIMEO,
  kIpprotoTcp = IPPROTO_TCP,
  kTcpNodelay = TCP_NODELAY,
  kMsgPeek = MSG_PEEK,
  kMsgDontwait = MSG_DONTWAIT
};
struct Tv {
  struct timeval t;
  void set(u32 ms) {
    t.tv_sec = ms / 1000;
    t.tv_usec = (ms % 1000) * 1000;
  }
};
#else
struct Sock {
  bool ok;
  int (*socket_)(int, int, int);
  int (*bind_)(int, const void *, unsigned);
  int (*connect_)(int, const void *, unsigned);
  int (*getsockname_)(int, void *, unsigned *);
  long (*send_)(int, const void *, unsigned long, int);
  long (*sendto_)(int, const void *, unsigned long, int, const void *, unsigned);
  long (*recv_)(int, void *, unsigned long, int);
  int (*setsockopt_)(int, int, int, const void *, unsigned);
  bool load() {
    if (ok)
      return true;
    void *h = 0;
    const char *const kLibs[3] = { "libsocket.so.3", "libsocket.so.2", "libsocket.so" };
    for (u32 i = 0; i < 3 && !h; i++)
      h = dlopen(kLibs[i], 0x0002);
    if (!h)
      return false;
    socket_ = (int (*)(int, int, int))dlsym(h, "socket");
    bind_ = (int (*)(int, const void *, unsigned))dlsym(h, "bind");
    connect_ = (int (*)(int, const void *, unsigned))dlsym(h, "connect");
    getsockname_ = (int (*)(int, void *, unsigned *))dlsym(h, "getsockname");
    send_ = (long (*)(int, const void *, unsigned long, int))dlsym(h, "send");
    sendto_ = (long (*)(int, const void *, unsigned long, int, const void *, unsigned))dlsym(h, "sendto");
    recv_ = (long (*)(int, void *, unsigned long, int))dlsym(h, "recv");
    setsockopt_ = (int (*)(int, int, int, const void *, unsigned))dlsym(h, "setsockopt");
    ok = socket_ && bind_ && connect_ && getsockname_ && send_ && sendto_ && recv_ && setsockopt_;
    return ok;
  }
};
enum {
  kAfInet = 2,
  kSockStream = 1,
  kSockDgram = 2,
  kSolSocket = 0xffff,
  kSoSndTimeo = 0x1005,
  kSoRcvTimeo = 0x1006,
  kIpprotoTcp = 6,
  kTcpNodelay = 1,
  kMsgPeek = 0x2,
  kMsgDontwait = 0x80
};
struct Tv {
  struct {
    long sec, usec;
  } t;
  void set(u32 ms) {
    t.sec = (long)udiv(ms, 1000);
    t.usec = (long)(ms - udiv(ms, 1000) * 1000) * 1000;
  }
};
#endif
#if defined(PIP_HOST) && defined(__linux__)
struct Addr {
  u16 family;
  u8 port[2];
  u8 ip[4];
  u8 zero[8];
  void set(const u8 *a, u16 p) {
    memset(this, 0, sizeof *this);
    family = kAfInet;
    port[0] = (u8)(p >> 8);
    port[1] = (u8)p;
    memcpy(ip, a, 4);
  }
};
#else
struct Addr {  // BSD sockaddr_in (QNX and the Mac)
  u8 len, family;
  u8 port[2];
  u8 ip[4];
  u8 zero[8];
  void set(const u8 *a, u16 p) {
    memset(this, 0, sizeof *this);
    len = sizeof *this;
    family = kAfInet;
    port[0] = (u8)(p >> 8);
    port[1] = (u8)p;
    memcpy(ip, a, 4);
  }
};
#endif

// ---- the session ------------------------------------------------------------------------------------------------------------------
// Two choices that change the car beyond what the plugin does otherwise; both off by default (switch files pip_address and
// pip_controller, read by the player):
//   producerAddress  off: the sockets use the unit's own address (whatever the stack picks; the subscription names the sink
//                    connection's local address). on: they are bound to `producer` (NBT-AAD: 160.48.199.120, which their
//                    supervisor adds on vlan73 for the session), apart from the factory producer's own subscription.
//   ownController    off: the PiP is configured on the factory's guidance instance (handle 0xC8, as kombi.h uses it: no method 1).
//                    on: our own controller (method 1 create, NBT-AAD's way), cancelled at the stop.
struct Config {
  u8 cluster[4], producer[4];
  u16 sinkPort, guidancePort, discoveryPort;
  u32 timeoutMs;
  bool producerAddress, ownController;
  void g30() {
    static const u8 kCluster[4] = { 160, 48, 199, 96 }, kProducer[4] = { 160, 48, 199, 120 };
    memcpy(cluster, kCluster, 4);
    memcpy(producer, kProducer, 4);
    sinkPort = kSinkPort;
    guidancePort = kGuidancePort;
    discoveryPort = kDiscoveryPort;
    timeoutMs = 2000;
    producerAddress = ownController = false;
  }
};
const u32 kFactoryHandle = 0xC8;  // the factory's guidance instance (kombitemplate.h's frames carry it)

struct Session {
  Sock s;
  Config c;
  int sinkFd, udpFd, gFd;
  u16 localPort, sdSession, rpc;
  bool sdReboot, broken;
  u32 handle, sel;
  u8 endpointIp[4];  // the address the subscription names
  Sink sink;
  char why[96];

  void init(const Config &cfg) {
    memset(this, 0, sizeof *this);
    c = cfg;
    sinkFd = udpFd = gFd = -1;
    sdSession = 1;
    sdReboot = true;
    rpc = 1;
  }
  void fail(const char *t) {
    u32 i = 0;
    while (t[i] && i + 1 < sizeof why) {
      why[i] = t[i];
      i++;
    }
    why[i] = 0;
    if (g_log) {
      char m[128] = "pip: ";
      u32 k = 5;
      for (u32 j = 0; why[j] && k + 1 < sizeof m; j++)
        m[k++] = why[j];
      m[k] = 0;
      g_log(m);
    }
  }
  void timeouts(int f) {
    Tv tv;
    tv.set(c.timeoutMs);
    s.setsockopt_(f, kSolSocket, kSoRcvTimeo, &tv.t, sizeof tv.t);
    s.setsockopt_(f, kSolSocket, kSoSndTimeo, &tv.t, sizeof tv.t);
  }
  // TCP from the producer address to the cluster's port (blocking connect with send / receive timeouts)
  int tcp(u16 port) {
    int f = s.socket_(kAfInet, kSockStream, 0);
    if (f < 0)
      return -1;
    Addr a;
    a.set(c.producer, 0);
    Addr r;
    r.set(c.cluster, port);
    if ((c.producerAddress && s.bind_(f, &a, sizeof a) < 0) || s.connect_(f, &r, sizeof r) < 0) {
      close(f);
      return -1;
    }
    timeouts(f);
    int one = 1;
    s.setsockopt_(f, kIpprotoTcp, kTcpNodelay, &one, sizeof one);
    return f;
  }
  bool sendAll(int f, const u8 *p, u32 n) {
    while (n) {
      long w = s.send_(f, p, n, 0);
      if (w <= 0)
        return false;
      p += w;
      n -= (u32)w;
    }
    return true;
  }
  bool recvAll(int f, u8 *p, u32 n) {
    while (n) {
      long r = s.recv_(f, p, n, 0);
      if (r <= 0)
        return false;
      p += r;
      n -= (u32)r;
    }
    return true;
  }
  static bool cookie(const u8 *m, u32 n) {
    return n == 16 && get32(m) == 0xffff8000;
  }
  // one SOME/IP message (header + body) of at most cap bytes; its size, or 0
  u32 message(int f, u8 *m, u32 cap) {
    if (!recvAll(f, m, 16))
      return 0;
    u32 len = get32(m + 4);
    if (len < 8 || len > cap - 8)
      return 0;
    if (len > 8 && !recvAll(f, m + 16, len - 8))
      return 0;
    return len + 8;
  }
  void sd(u32 ttl) {
    u8 p[56];
    subscribe(p, sdSession, sdReboot, endpointIp, localPort, ttl);
    if (++sdSession == 0) {
      sdSession = 1;
      sdReboot = false;
    }
    Addr d;
    d.set(c.cluster, c.discoveryPort);
    s.sendto_(udpFd, p, 56, 0, &d, sizeof d);
  }
  // newDisplaySink from the sink connection (cookies skipped); the sink, kNoSink on anything else (refused)
  Sink waitSink() {
    u8 m[64];
    for (u32 k = 0; k < 16; k++) {
      u32 n = message(sinkFd, m, sizeof m);
      if (!n) {
        fail("no newDisplaySink from the cluster");
        return kNoSink;
      }
      if (cookie(m, n))
        continue;
      u32 w = 0, h = 0, se = 0;
      Sink k2 = parseSink(m, n, &w, &h, &se);
      if (k2 == kNoSink) {
        fail("newDisplaySink not the G30's 620x313/1 or 277x160/0: refused");
        return kNoSink;
      }
      sel = se;
      return k2;
    }
    fail("only cookies on the sink connection");
    return kNoSink;
  }
  bool connectSink() {
    if (!s.load()) {
      fail("no socket library");
      return false;
    }
    sinkFd = tcp(c.sinkPort);
    if (sinkFd < 0) {
      fail("DisplaySink connect failed (producer address not on this unit?)");
      return false;
    }
    Addr l;
    unsigned ll = sizeof l;
    if (s.getsockname_(sinkFd, &l, &ll) < 0)
      return false;
    localPort = (u16)(l.port[0] << 8 | l.port[1]);
    memcpy(endpointIp, c.producerAddress ? c.producer : l.ip, 4);
    udpFd = s.socket_(kAfInet, kSockDgram, 0);
    Addr a;
    a.set(c.producer, 0);
    if (udpFd < 0 || (c.producerAddress && s.bind_(udpFd, &a, sizeof a) < 0)) {
      fail("discovery socket failed");
      return false;
    }
    sd(30);
    sink = waitSink();
    if (sink == kNoSink)
      return false;
    u8 p[18];
    completion(p, sel);
    if (!sendAll(sinkFd, p, 18)) {
      fail("completion not sent");
      return false;
    }
    return true;
  }
  // one Guidance RPC: request, then exactly its reply (cookies skipped); handle out of method 1's reply
  bool call(u16 method, const u8 *body, u32 n, u32 *outHandle = 0) {
    if (broken || n > 512)
      return false;
    static u8 req[16 + 512];
    put16(req, 0xb006);
    put16(req + 2, method);
    put32(req + 4, n + 8);
    put16(req + 8, kClientId);
    u16 sess = rpc++;
    put16(req + 10, sess);
    req[12] = req[13] = 1;
    req[14] = req[15] = 0;
    memcpy(req + 16, body, n);
    if (!sendAll(gFd, req, 16 + n)) {
      broken = true;
      fail("guidance send failed");
      return false;
    }
    static u8 m[4096];
    for (u32 k = 0; k < 16; k++) {
      u32 r = message(gFd, m, sizeof m);
      if (!r) {
        broken = true;
        fail("guidance: no reply");
        return false;
      }
      if (cookie(m, r))
        continue;
      if (get32(m) != (0xb0060000u | method) || get16(m + 8) != kClientId || get16(m + 10) != sess || m[12] != 1 || m[13] != 1 ||
          (m[14] != 0x80 && m[14] != 0x81)) {
        broken = true;
        fail("guidance: a reply that is not this request's");
        return false;
      }
      if (m[14] != 0x80 || m[15]) {
        fail("guidance: refused");
        return false;
      }
      if (outHandle) {
        if (r < 24 || !get32(m + 16) || get32(m + 16) == 0xffffffff) {
          fail("guidance: no controller handle");
          return false;
        }
        *outHandle = get32(m + 16);
      }
      return true;
    }
    broken = true;
    return false;
  }
  bool startGuidance() {
    gFd = tcp(c.guidancePort);
    if (gFd < 0) {
      fail("Guidance connect failed");
      return false;
    }
    u8 b[512];
    u32 n = 0;
    if (c.ownController) {
      n = createBody(b);
      if (!call(1, b, n, &handle))
        return false;
    } else
      handle = kFactoryHandle;
    resourceBody(b, handle);
    if (!call(2, b, 9) || !call(3, b, 28) || !call(4, b, 4))
      return false;
    for (u32 i = 0; i < T::phase_b_count; i++) {
      u16 m;
      if (!graphFrame(i, handle, b, n, m)) {
        fail("route start frame not as captured");
        return false;
      }
      if (!call(m, b, n))
        return false;
    }
    if (g_log)
      g_log(c.ownController ? "pip: guidance configured (own controller), PiP resource 800x480"
                            : "pip: guidance configured (factory instance 0xC8), PiP resource 800x480");
    return true;
  }
  bool start() {
    return connectSink() && startGuidance();
  }
  // between pictures: a new newDisplaySink (selection change) is acknowledged; cookies and other traffic read away
  bool pump() {
    u8 h[16];
    long r = s.recv_(sinkFd, h, 16, kMsgPeek | kMsgDontwait);
    if (r == 0) {
      fail("sink connection closed");
      return false;
    }
    if (r < 16)
      return true;
    u8 m[64];
    u32 n = message(sinkFd, m, sizeof m);
    if (!n)
      return false;
    if (cookie(m, n))
      return true;
    u32 se = 0;
    Sink k = parseSink(m, n, 0, 0, &se);
    if (k == kNoSink)
      return true;  // not ours to answer
    sink = k;
    sel = se;
    u8 p[18];
    completion(p, sel);
    return sendAll(sinkFd, p, 18);
  }
  void renew() {
    if (udpFd >= 0 && localPort)
      sd(30);
  }
  bool stop() {
    bool ok = !broken;
    if (gFd >= 0 && handle && ok) {
      u8 b[512];
      for (u32 i = 0; i < T::cancel_count && ok; i++) {
        const T::Frame &f = T::cancel[i];
        if (f.len > sizeof b || f.len < 4) {
          ok = false;
          break;
        }
        memcpy(b, f.body, f.len);
        put32(b, handle);
        ok = call(f.method, b, (u32)f.len);
      }
    }
    if (gFd >= 0)
      close(gFd);
    if (udpFd >= 0 && localPort)
      sd(0);
    if (udpFd >= 0)
      close(udpFd);
    if (sinkFd >= 0)
      close(sinkFd);
    gFd = udpFd = sinkFd = -1;
    handle = 0;
    sink = kNoSink;
    return ok;
  }
};

}  // namespace pip
