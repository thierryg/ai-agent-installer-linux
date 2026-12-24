#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Draw assets/sounds/done.wav again: two quiet bell-like notes, with a slow decay."""
import math
import struct
import wave
from pathlib import Path

RATE = 44100
NOTES = [(0.0, 659.26), (0.16, 987.77)]  # E5, then B5
samples = []
for n in range(int(RATE * 1.1)):
    t = n / RATE
    value = 0.0
    for start, pitch in NOTES:
        age = t - start
        if age >= 0:
            envelope = min(1.0, age / 0.012) * math.exp(-5.5 * age)
            value += envelope * (math.sin(2 * math.pi * pitch * age) + 0.18 * math.sin(4 * math.pi * pitch * age))
    fade = min(1.0, (1.1 - t) / 0.08)
    samples.append(int(32767 * 0.16 * value * fade))
with wave.open(str(Path(__file__).resolve().parent.parent / "assets/sounds/done.wav"), "wb") as out:
    out.setnchannels(1)
    out.setsampwidth(2)
    out.setframerate(RATE)
    out.writeframes(struct.pack(f"<{len(samples)}h", *samples))
