# OpenH264 decoder (third-party)

The H.264 decoder of Cisco's OpenH264 **v2.4.1**, unchanged, for the F54 HUD video (`src/hudvideo.h`): CarPlay's cluster stream
(High profile, CABAC) decoded in software on the head unit, so that no second hardware decoder context disturbs CarPlay's own
video (car 2026-12-02: with a second mm-renderer context the main screen was torn down, reason 248, and the session restarted).

- Source: https://github.com/cisco/openh264/archive/refs/tags/v2.4.1.tar.gz
  (sha256 8ffbe944e74043d0d3fb53d4a2a14c94de71f58dbea6a06d0dc92369542958ea), licence BSD-2-Clause (`LICENSE`).
- Kept: `codec/api/wels`, `codec/common` (without `WelsThreadLib.cpp`), `codec/decoder` (without `wels_decoder_thread.cpp`).
  No assembly, no encoder, no tests, no build files.
- Built by `build.sh` into `libcppip.so` for the unit: freestanding ARMv7VE (hardware divide), softfp with VFP, against the stand-in
  libc headers in `src/h264/`; threads replaced by `src/h264/threads.cpp` (one thread; the decoder never waits); trace output goes
  nowhere. The rest (malloc, memcpy, ...) comes from the unit's libc at run time; operator new / delete, the static-local guards,
  `log`, `ceil` and `__aeabi_l2d` from `src/h264sw.cpp`.
- Checked on the computer (2026-12-02): today's 408 x 120 capture of the iPhone's cluster stream decodes to the same pictures as
  ffmpeg, bit for bit (727 of 727).
