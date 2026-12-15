#!/usr/bin/env python3
r"""Decode a sigrok capture of the Roth/TECH RS bus into frames and ASCII messages.

Usage: tools/rs_decode.py CAPTURE.sr [--frames]

Expects channels named `yellow` (pin 1, module -> controller) and `red`
(pin 3, controller -> module), as recorded with:
  sigrok-cli -d fx2lafw --config samplerate=200k \
    --channels D0=yellow,D1=red,D2=green,D3=orange --time 180s -o captures/NN-name.sr

Needs sigrok-cli on PATH.
"""
import re
import subprocess
import sys

CHANNELS = {"yellow": "M>C", "red": "C>M"}
TEXT_BLOCK = {"yellow": 0x0400, "red": 0x1788}  # block that carries ASCII in each direction


def crc16(data: bytes) -> int:
    """CRC-16/MCRF4XX: init 0xFFFF, reflected poly 0x8408, no final XOR."""
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            crc = (crc >> 1) ^ 0x8408 if crc & 1 else crc >> 1
    return crc


def uart_bytes(capture: str, channel: str):
    out = subprocess.run(
        ["sigrok-cli", "-i", capture,
         "-P", f"uart:rx={channel}:baudrate=9600:invert_rx=yes",
         "-A", "uart=rx-data", "--protocol-decoder-samplenum"],
        capture_output=True, text=True, check=True).stdout
    rate = 200_000
    m = re.search(r"Samplerate: (\d+)", subprocess.run(
        ["sigrok-cli", "-i", capture, "--show"], capture_output=True, text=True).stdout)
    if m:
        rate = int(m[1])
    for line in out.splitlines():
        m = re.match(r"(\d+)-\d+ \S+ ([0-9A-F]{2})$", line.strip())
        if m:
            yield int(m[1]) / rate, int(m[2], 16)


def frames(bs):
    """Yield (time, frame_bytes) for every CRC-valid frame: 02 26 .. 02 18 CRC."""
    i = 0
    while i < len(bs) - 1:
        if bs[i][1] == 0x02 and bs[i + 1][1] == 0x26:
            j = i + 2
            while j + 3 < len(bs) and j - i < 600 and not (
                    bs[j][1] == 0x02 and bs[j + 1][1] == 0x18):
                j += 2
            if j + 3 < len(bs) and j - i < 600:
                fb = bytes(b for _, b in bs[i:j + 4])
                if crc16(fb[:-4]) == int.from_bytes(fb[-2:], "big"):
                    yield bs[i][0], fb
                    i = j + 4
                    continue
        i += 1


def blocks(fb: bytes):
    """Split a frame body (after the address, before 02 18) into (cmd, data) blocks."""
    i = 4
    while i < len(fb) - 4:
        cmd = int.from_bytes(fb[i:i + 2], "big")
        ln = int.from_bytes(fb[i + 2:i + 4], "big")
        yield cmd, fb[i + 4:i + 4 + ln]
        i += 4 + (ln + 3) // 4 * 4


def main():
    if len(sys.argv) < 2 or sys.argv[1] in ("-h", "--help"):
        sys.exit(__doc__.strip())
    capture = sys.argv[1]
    show_frames = "--frames" in sys.argv
    events = []
    for ch, tag in CHANNELS.items():
        bs = list(uart_bytes(capture, ch))
        buf, start = b"", None
        for t, fb in frames(bs):
            if show_frames:
                events.append((t, tag, fb.hex(" ").upper()))
            for cmd, d in blocks(fb):
                if cmd != TEXT_BLOCK[ch] or d[:2] != b"\x03\x01" or len(d) <= 2:
                    continue
                p = d[2:]
                if p.startswith(b"<"):
                    buf, start = b"", t
                if buf or p.startswith(b"<"):
                    buf += p
                    if b">" in buf:
                        events.append((start, tag, buf[:buf.index(b">") + 1].decode("latin1")))
                        buf = b""
    for t, tag, text in sorted(events):
        print(f"{t:8.2f} {tag} {text}")


if __name__ == "__main__":
    main()
