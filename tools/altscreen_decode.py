#!/usr/bin/env python3
"""altscreen_decode.py: turn a captured CarPlay alternate-screen stream (stream 111) into H.264 / H.265 on the computer.

The capture comes from libcppinch.so's alt_screen probe with the fifth number 2 (src/altscreen.h): on the head unit
/dev/shmem/altscreen.raw (the bytes the iPhone sent, as they came) and /dev/shmem/altscreen.key (32-byte key, then the
streamConnectionID as decimal text). Copy both into BACKUP/ (car data) and run:

  python3 tools/altscreen_decode.py BACKUP/.../altscreen.raw BACKUP/.../altscreen.key -o BACKUP/.../cluster.h264 [--png]

The stream (as LIVI's receiver reads it, github.com/f-io/LIVI native/crates/livi-screen-stream):
  each message  128-byte header + body; body size = u32 little-endian at header 0 (the header not counted), opcode at header 4
  opcode 1      codec configuration, NOT encrypted: an "avcC" (H.264) or "hvcC" (H.265) record after the marker
  opcode 0      a frame: ChaCha20-Poly1305, key = the stream key, nonce = 4 zero bytes + a 64-bit little-endian counter (0 on
                each connection, +1 after each frame that authenticates), AAD = the 128-byte header, tag = the last 16 bytes
  frame data    Annex-B (00 00 00 01 ...) or 4-byte big-endian NAL lengths; written out as Annex-B
--png writes the first decoded picture as <out>.png with ffmpeg (when it is installed).
"""
import argparse
import struct
import subprocess
import sys

HEADER = 128
MAX_BODY = 8 << 20
START = b'\x00\x00\x00\x01'


def messages(raw):
    """(header, body) pairs; stops at a truncated or implausible message"""
    p = 0
    while p + HEADER <= len(raw):
        h = raw[p:p + HEADER]
        n = struct.unpack_from('<I', h, 0)[0]
        if n > MAX_BODY:
            raise ValueError('message at %d: body size %d is implausible (wrong framing or offset?)' % (p, n))
        if p + HEADER + n > len(raw):
            break
        yield h, raw[p + HEADER:p + HEADER + n]
        p += HEADER + n


def nonce(counter):
    return b'\0\0\0\0' + struct.pack('<Q', counter)


def avcc_to_annexb(rec):
    """an AVCDecoderConfigurationRecord -> SPS and PPS with start codes"""
    out, p = b'', 5
    ns = rec[p] & 0x1f
    p += 1
    for _ in range(ns):
        n = struct.unpack_from('>H', rec, p)[0]
        out += START + rec[p + 2:p + 2 + n]
        p += 2 + n
    npps = rec[p]
    p += 1
    for _ in range(npps):
        n = struct.unpack_from('>H', rec, p)[0]
        out += START + rec[p + 2:p + 2 + n]
        p += 2 + n
    return out


def hvcc_to_annexb(rec):
    """an HEVCDecoderConfigurationRecord -> VPS, SPS, PPS with start codes"""
    out, p = b'', 22
    arrays = rec[p]
    p += 1
    for _ in range(arrays):
        p += 1  # array_completeness, NAL type
        cnt = struct.unpack_from('>H', rec, p)[0]
        p += 2
        for _ in range(cnt):
            n = struct.unpack_from('>H', rec, p)[0]
            out += START + rec[p + 2:p + 2 + n]
            p += 2 + n
    return out


def config(body):
    """(codec, Annex-B parameter sets) from an opcode-1 body"""
    for marker, codec, conv in ((b'avcC', 'h264', avcc_to_annexb), (b'hvcC', 'h265', hvcc_to_annexb)):
        i = body.find(marker, 4)
        if i >= 0:
            return codec, conv(body[i + 4:])
    if len(body) > 6 and body[0] == 1:  # a bare avcC record
        return 'h264', avcc_to_annexb(body)
    raise ValueError('codec configuration without avcC / hvcC')


def to_annexb(frame):
    if frame.startswith(START):
        return frame
    out, p = b'', 0
    while p + 4 <= len(frame):
        n = struct.unpack_from('>I', frame, p)[0]
        if n == 0 or p + 4 + n > len(frame):
            break
        out += START + frame[p + 4:p + 4 + n]
        p += 4 + n
    return out


def decode(raw, key):
    """-> (codec, Annex-B bytes, stats)"""
    from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
    aead = ChaCha20Poly1305(key)
    counter, codec, out = 0, None, b''
    st = {'messages': 0, 'configs': 0, 'frames': 0, 'bad': 0, 'other': 0}
    for h, body in messages(raw):
        st['messages'] += 1
        op = h[4]
        if op == 1:
            codec, ps = config(body)
            out += ps
            st['configs'] += 1
        elif op == 0:
            if len(body) < 16:
                st['bad'] += 1
                continue
            try:
                plain = aead.decrypt(nonce(counter), body, h)
            except Exception:
                st['bad'] += 1
                continue
            counter += 1
            out += to_annexb(plain)
            st['frames'] += 1
        else:
            st['other'] += 1
    return codec, out, st


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('raw')
    ap.add_argument('key')
    ap.add_argument('-o', '--out', required=True)
    ap.add_argument('--png', action='store_true')
    a = ap.parse_args(argv)
    kf = open(a.key, 'rb').read()
    if len(kf) < 32:
        sys.exit('key file: 32 bytes expected')
    codec, data, st = decode(open(a.raw, 'rb').read(), kf[:32])
    print('stream id %s: %d messages, %d configs, %d frames, %d not authenticated, %d other; codec %s'
          % (kf[32:].decode('ascii', 'replace') or '?', st['messages'], st['configs'], st['frames'], st['bad'], st['other'],
             codec or '?'))
    with open(a.out, 'wb') as f:
        f.write(data)
    print('written:', a.out, len(data), 'bytes')
    if a.png and data:
        fmt = 'hevc' if codec == 'h265' else 'h264'
        r = subprocess.run(['ffmpeg', '-v', 'error', '-y', '-f', fmt, '-i', a.out, '-frames:v', '1', a.out + '.png'])
        print('picture:', a.out + '.png' if r.returncode == 0 else 'ffmpeg failed')


if __name__ == '__main__':
    main()
