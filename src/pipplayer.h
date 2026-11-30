// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Required Notice: Copyright (c) 2026 nanaisu - NBT-AAD (https://github.com/Sq00ky/Supra-iDrive6-Android-Auto)
//
// The G30 PiP player: CarPlay's cluster stream in, the cluster's picture-in-picture out. NBT-AAD's player loop (PR 232 player.cpp)
// on our parts: the access units come from the alt-screen probe in Connectivity over a loopback TCP connection (u32 big-endian
// length, then one Annex-B access unit; length 0 = the end); the first decodes open the decoder (pipdecoder.h) and its capture
// worker; the first picture connects the DisplaySink and, once the cluster named its sink, opens the Screen window (pipscreen.h)
// and the Guidance PiP session (pip.h), then posts it; later pictures are posted as they come (at most 15 a second), and a sink
// selection change posts the last picture again at once. Any failure ends the session cleanly (cancel, unsubscribe, window and
// renderer context removed): the probe starts a new player for the next stream. A (pipapi.h on the unit, fakes in the tests).
#pragma once
#include "pipdecoder.h"

namespace pip {

template <class A>
struct Player {
  A *api;
  Session pip;
  ScreenOutput<A> out;
  Decoder<A> dec;
  Capture<A> cap;
  Sock feed;
  int feedFd;
  bool decOpen, active, presenting, havePic;
  u32 posts, lastRenew;
  u8 *pic, *au;
  u32 auHave, auWant;  // the access unit being read: bytes so far / its length (0 = the length still to read)
  u8 lenBuf[4];
  u32 lenHave;

  bool init(A *a, const Config &c) {
    api = a;
    pip.init(c);
    out.init(a, 0);
    dec.init(a);
    feedFd = -1;
    decOpen = active = presenting = havePic = false;
    posts = lastRenew = 0;
    auHave = auWant = lenHave = 0;
    pic = (u8 *)a->malloc_(kContentBytes);
    au = (u8 *)a->malloc_(kMaxPayload);
    return pic && au;
  }
  // the probe's end of the feed: 127.0.0.1:port, reads time out after 20 ms (so the loop keeps the sink and the pictures going)
  bool connectFeed(u16 port) {
    if (!feed.load())
      return false;
    feedFd = feed.socket_(kAfInet, kSockStream, 0);
    if (feedFd < 0)
      return false;
    static const u8 kLoop[4] = { 127, 0, 0, 1 };
    Addr r;
    r.set(kLoop, port);
    if (feed.connect_(feedFd, &r, sizeof r) < 0)
      return false;
    Tv tv;
    tv.set(20);
    feed.setsockopt_(feedFd, kSolSocket, kSoRcvTimeo, &tv.t, sizeof tv.t);
    return true;
  }
  // 1 a whole access unit in au[0 .. auWant), 0 not yet, -1 the feed ended (closed, an end mark or a bad length)
  int readUnit() {
    if (!auWant) {
      while (lenHave < 4) {
        long r = feed.recv_(feedFd, lenBuf + lenHave, 4 - lenHave, 0);
        if (r == 0)
          return -1;
        if (r < 0)
          return 0;
        lenHave += (u32)r;
      }
      u32 n = get32(lenBuf);
      lenHave = 0;
      if (!n || n > kMaxPayload)
        return -1;
      auWant = n;
      auHave = 0;
    }
    while (auHave < auWant) {
      long r = feed.recv_(feedFd, au + auHave, auWant - auHave, 0);
      if (r == 0)
        return -1;
      if (r < 0)
        return 0;
      auHave += (u32)r;
    }
    return 1;
  }
  bool present() {
    out.profile = pip.sink == kHudSink ? kMetaHudMap : kMetaMap;
    if (!out.present(pic, (0x5678u + posts) & 0xffff))
      return false;
    posts++;
    return true;
  }
  // a new picture: the sink, then the window and the guidance, then the post
  bool picture() {
    havePic = true;
    if (!active) {
      if (!pip.connectSink())
        return false;
      active = true;
      lastRenew = (u32)(api->now_us() >> 10);
    }
    if (!presenting) {
      if (!out.inspect() || !out.create()) {
        if (g_log)
          g_log("pip: the Screen window on display 1 could not be made");
        return false;
      }
      if (!pip.startGuidance())
        return false;
      presenting = true;
    }
    return present();
  }
  // one turn of the loop; false = the session ends
  bool step() {
    int r = readUnit();
    if (r < 0)
      return false;
    if (r > 0) {
      u32 n = auWant;
      auWant = 0;
      if (!decOpen) {
        if (!dec.open() || !cap.start(api, &dec)) {
          if (g_log)
            g_log("pip: the decoder could not be opened");
          return false;
        }
        decOpen = true;
      }
      if (dec.decode(au, n) < 0)
        return false;
    }
    int k = decOpen ? cap.take(pic) : 0;
    if (k < 0)
      return false;
    if (k > 0 && !picture())
      return false;
    if (active) {
      Sink before = pip.sink;
      if (!pip.pump())
        return false;
      if (presenting && havePic && pip.sink != before && !present())
        return false;
      u32 now = (u32)(api->now_us() >> 10);
      if (now - lastRenew >= 9766) {  // 10 s in 1.024 ms units (now_us >> 10: no 64-bit division helper)
        pip.renew();
        lastRenew = now;
      }
    }
    return true;
  }
  void stop() {
    if (decOpen) {
      cap.stop();
      dec.close();
    }
    bool ok = pip.stop();
    out.close();
    if (feedFd >= 0)
      close(feedFd);
    feedFd = -1;
    if (g_log)
      g_log(ok ? "pip: session ended (cancelled, unsubscribed, window and renderer context removed)"
               : "pip: session ended; the guidance cancel was not acknowledged");
    api->free_(pic);
    api->free_(au);
    pic = au = 0;
  }
};

}  // namespace pip
