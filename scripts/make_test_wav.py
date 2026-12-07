#!/usr/bin/env python3
"""Generate the CardGroove SD fixture with the Python standard library."""
import argparse
import math
import struct
import wave
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, nargs="?", default=Path("CARDGRV.WAV"))
    args = parser.parse_args()
    rate = 32_000
    frames = rate * 3 // 4
    pcm = bytearray()
    for i in range(frames):
        edge = min(i, frames - i - 1, 320) / 320
        frequency = (330, 440, 550)[(3 * i) // frames]
        beat = i % (frames // 3)
        contour = min(beat, frames // 3 - 1 - beat, 160) / 160
        value = int(4000 * edge * contour * math.sin(math.tau * frequency * i / rate))
        pcm.extend(struct.pack("<h", value))
    with wave.open(str(args.output), "wb") as target:
        target.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        target.writeframes(pcm)


if __name__ == "__main__":
    main()
