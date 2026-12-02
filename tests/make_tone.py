#!/usr/bin/env python3
"""2 s of 440 Hz stereo PCM16LE @ 44.1 kHz for the audio smoke test."""
import math, struct, sys
with open(sys.argv[1], "wb") as f:
    for i in range(44100 * 2):
        v = int(12000 * math.sin(2 * math.pi * 440 * i / 44100))
        f.write(struct.pack("<hh", v, v))
