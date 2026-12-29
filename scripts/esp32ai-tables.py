#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Turn the ESP-AI TinyStories tables into two SD-card files.

firmware/tdeck-plus/esp32ai/generated/vocab.h and tokenizer_encoder.h are C
arrays; compiled into the image they cost about 407 KB of flash. This script
writes the same bytes as card assets instead:

  out/assets/esp32ai-vocab.bin      VOCB header + token offsets + token bytes
  out/assets/esp32ai-tokenizer.bin  the BTK1 encoder asset, unchanged

The firmware loads both from /esp32ai/tinystories/ and binds pointers
(firmware/tdeck-plus/esp32ai/llm_port.cpp), so the flash keeps no tables.

The inputs are committed, so this needs no network. To rebuild them:
  scripts/esp32ai-headers.sh

Usage: scripts/esp32ai-tables.py [--vocab IN] [--encoder IN] [--out DIR]
"""

import argparse
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
GEN = os.path.join(ROOT, "firmware/tdeck-plus/esp32ai/generated")

VALUE = re.compile(r"\d+")


def read_values(path, name):
    """Return the integers of `... NAME[...] = { ... };` in file order."""
    with open(path, "r", encoding="utf-8") as f:
        lines = f.readlines()
    start = None
    for i, line in enumerate(lines):
        if name in line and "=" in line:
            start = i
            break
    if start is None:
        raise SystemExit("error: %s not found in %s" % (name, path))
    out = []
    for line in lines[start + 1:]:
        if line.strip().startswith("};"):
            return out
        body = line.split("/*")[0]
        out.extend(int(tok) for tok in VALUE.findall(body))
    raise SystemExit("error: unterminated array %s in %s" % (name, path))


def read_bytes(path, name):
    values = read_values(path, name)
    if any(v > 255 for v in values):
        raise SystemExit("error: %s has a value over 255 in %s" % (name, path))
    return bytes(values)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--vocab", default=os.path.join(GEN, "vocab.h"))
    ap.add_argument("--encoder", default=os.path.join(GEN, "tokenizer_encoder.h"))
    ap.add_argument("--out", default=os.path.join(ROOT, "out/assets"))
    args = ap.parse_args()

    for p in (args.vocab, args.encoder):
        if not os.path.exists(p):
            raise SystemExit("error: %s is missing; run scripts/esp32ai-headers.sh" % p)

    with open(args.vocab, "r", encoding="utf-8") as f:
        head = f.read(4096)
    m = re.search(r"#define\s+VOCAB_N\s+(\d+)", head)
    if not m:
        raise SystemExit("error: VOCAB_N not found in %s" % args.vocab)
    n = int(m.group(1))

    blob = read_bytes(args.vocab, "VOCAB_BLOB")
    off = read_values(args.vocab, "VOCAB_OFF")
    if len(off) != n + 1:
        raise SystemExit("error: VOCAB_OFF holds %d offsets, expected %d"
                         % (len(off), n + 1))
    if off[0] != 0 or off[-1] != len(blob):
        raise SystemExit("error: token offsets do not span the vocab blob")
    if off != sorted(off):
        raise SystemExit("error: token offsets are not monotonic")

    enc = read_bytes(args.encoder, "TOKENIZER_ENCODER_ASSET")

    os.makedirs(args.out, exist_ok=True)
    vocab_path = os.path.join(args.out, "esp32ai-vocab.bin")
    enc_path = os.path.join(args.out, "esp32ai-tokenizer.bin")

    with open(vocab_path, "wb") as f:
        f.write(b"VOCB")
        f.write(struct.pack("<II", 1, n))
        f.write(struct.pack("<%dI" % (n + 1), *off))
        f.write(blob)
    with open(enc_path, "wb") as f:
        f.write(enc)

    print("wrote %s (%d bytes, %d tokens)" % (vocab_path, os.path.getsize(vocab_path), n))
    print("wrote %s (%d bytes)" % (enc_path, len(enc)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
