#!/usr/bin/env python3
"""Decode frames of the two serial links in the panel. Reads hex bytes, one capture line per line (anything before the bytes is up to you to cut off).

    frames.py door < hexdump.txt       door bus,  /dev/ttyS1, 19200 8N1
    frames.py fah  < hexdump.txt       free@home, /dev/ttyS0, 57600 8E1
"""
import sys


def crc8(data):
    """Door bus: polynomial 0x81 reflected, start 0, inverted."""
    c = 0
    for b in data:
        c ^= b
        for _ in range(8):
            c = c >> 1 ^ (0x81 if c & 1 else 0)
    return c ^ 0xFF


def crc16(data):
    """free@home: polynomial 0x1021, start 0x1d0f."""
    c = 0x1D0F
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = (c << 1 ^ (0x1021 if c & 0x8000 else 0)) & 0xFFFF
    return c


def door(buf):
    """Yields (text, frame) and leaves an incomplete rest in buf."""
    while len(buf) >= 5:
        if buf[0] != 0x55 or buf[1] not in (0xAA, 0xFF):
            del buf[0]
            continue
        if buf[1] == 0xAA:
            n = 5
        else:
            n = 10 + (buf[2] & 0x3F) + (2 if buf[2] & 0x40 else 0)
        if len(buf) < n:
            return
        f = bytes(buf[:n])
        if crc8(f[:-1]) != f[-1]:
            del buf[0]
            continue
        del buf[:n]
        if f[1] == 0xAA:
            yield "ack   cmd %02x" % f[2], f
        else:
            yield "frame cmd %02x  %s -> %s  session %02x  data %s" % (f[3], f[6:8].hex(), f[4:6].hex(), f[8], f[9:-1].hex(" ") or "-"), f


def fah(buf):
    while buf:
        if buf[0] & 7 == 7:                                  # acknowledge: one byte
            yield "ack   no %d" % (buf[0] >> 3 & 7), bytes(buf[:1])
            del buf[0]
            continue
        if len(buf) < 3:
            return
        n = 5 + (buf[1] << 8 | buf[2])
        if n > 600:
            del buf[0]
            continue
        if len(buf) < n:
            return
        f = bytes(buf[:n])
        if crc16(f[:-2]) != (f[-2] << 8 | f[-1]):
            del buf[0]
            continue
        del buf[:n]
        yield "%s no %d  %s" % ("data  " if f[0] & 3 == 1 else "system", f[0] >> 3 & 7, f[3:-2].hex(" ")), f


if __name__ == "__main__":
    if len(sys.argv) != 2 or sys.argv[1] not in ("door", "fah"):
        sys.exit(__doc__)
    rest = bytearray()
    for line in sys.stdin:
        rest += bytes.fromhex(line.strip())
        for text, _ in (door if sys.argv[1] == "door" else fah)(rest):
            print(text)
