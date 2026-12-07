#!/usr/bin/env python3
"""Create 10, 30 and 60 second PCM16 audition fixtures without holding them in RAM."""
import argparse
import math
from pathlib import Path
import struct
import wave


def make_fixture(folder, seconds, rate, channels):
    total = seconds * rate
    path = folder / f"Stream_{seconds:02d}s_{rate}Hz.wav"
    with wave.open(str(path), "wb") as out:
        out.setparams((channels, 2, rate, total, "NONE", "not compressed"))
        for start in range(0, total, 2048):
            block = bytearray()
            for frame in range(start, min(start + 2048, total)):
                second, tick = divmod(frame, rate)
                # A short marker every second, a higher marker every ten seconds,
                # and a sustained lower tone make skipped and repeated blocks audible.
                marker = (3500 if second % 10 == 0 else 2200) if tick < rate // 12 else 0
                tone = int((4400 + marker) * math.sin(math.tau * (265 if marker else 147) * frame / rate))
                block.extend(struct.pack("<h", tone))
                if channels == 2:
                    block.extend(struct.pack("<h", int(tone * 0.75)))
            out.writeframesraw(block)
    print(path)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    args.folder.mkdir(parents=True, exist_ok=True)
    for seconds, rate, channels in ((10, 8000, 1), (30, 32000, 1), (60, 48000, 2)):
        make_fixture(args.folder, seconds, rate, channels)


if __name__ == "__main__":
    main()
