#!/usr/bin/env python3
"""Generate the CardGroove kit as WAV files for microSD."""
import math
from pathlib import Path
import random
import struct
import wave

RATE = 32_000
TAU = math.tau
KIT = (
    ("KICK", 0.175), ("SNARE", 0.170), ("CLAP", 0.170), ("CH", 0.075),
    ("OH", 0.250), ("PERC", 0.125), ("TOM", 0.220), ("BASS", 0.250),
)


def render(index, length):
    rng = random.Random(2468 + index)
    phase = low = old_noise = 0.0
    frames = round(RATE * length)
    pcm = []
    for i in range(frames):
        t = i / RATE
        noise = rng.uniform(-1, 1)
        low += 0.18 * (noise - low)
        high = noise - low
        if index == 0:
            phase += TAU * (49 + 105 * math.exp(-t / 0.016)) / RATE
            value = math.sin(phase) * math.exp(-t / 0.068) + 0.10 * high * math.exp(-t / 0.004)
        elif index == 1:
            value = 0.70 * high * math.exp(-t / 0.045)
            value += 0.4 * math.sin(TAU * 174 * t) * math.exp(-t / 0.033)
        elif index == 2:
            bursts = sum(math.exp(-(t - d) / decay) for d, decay in
                         ((0, .004), (.012, .006), (.024, .031)) if t >= d)
            value = high * bursts * 0.75
        elif index in (3, 4):
            decay = .015 if index == 3 else .077
            metal = sum(math.sin(TAU * hz * t) for hz in (3451, 5563, 7129, 9001)) * .13
            value = (.72 * (noise - old_noise) + metal) * math.exp(-t / decay)
        elif index == 5:
            value = (math.sin(TAU * 760 * t) + .4 * math.sin(TAU * 1147 * t)) * math.exp(-t / .029)
        elif index == 6:
            phase += TAU * (99 + 84 * math.exp(-t / .032)) / RATE
            value = (.9 * math.sin(phase) + .13 * math.sin(2 * phase)) * math.exp(-t / .074)
        else:
            p = TAU * 55 * t
            value = (math.sin(p) + .3 * math.sin(2 * p) + .16 * math.sin(3 * p)) * math.exp(-t / .10)
        old_noise = noise
        pcm.append(value * min(1, i / 30, (frames - 1 - i) / 192))
    peak = max(map(abs, pcm))
    return struct.pack(f"<{frames}h", *(int(value * 24_000 / peak) for value in pcm))


def main():
    root = Path(__file__).resolve().parents[1]
    folder = root / "samples" / "CGROOVE"
    folder.mkdir(parents=True, exist_ok=True)
    for i, (name, duration) in enumerate(KIT):
        path = folder / f"{name}.WAV"
        with wave.open(str(path), "wb") as target:
            target.setparams((1, 2, RATE, 0, "NONE", "not compressed"))
            target.writeframes(render(i, duration))


if __name__ == "__main__":
    main()
