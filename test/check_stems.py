from pathlib import Path
from array import array
import sys
import wave

import mido

folder = Path(sys.argv[1]) / "CardGroove" / "Exports"
expected = [[144, 1824], [1920, 2160], []]
audio_expected = [[4800, 60800], [64000, 72000], []]

for track, (ticks, frames) in enumerate(zip(expected, audio_expected)):
    base = folder / f"Blue Beat_{track + 1:02d}_L{track:02d}"
    midi = mido.MidiFile(base.with_suffix(".mid"))
    assert midi.type == 0 and midi.ticks_per_beat == 480
    at = 0
    notes = []
    offs = []
    for msg in midi.tracks[0]:
        at += msg.time
        if msg.type == "set_tempo":
            assert msg.tempo == 500000
        elif msg.type == "time_signature":
            assert (msg.numerator, msg.denominator) == (4, 4)
        elif msg.type == "note_on":
            assert (msg.note, msg.velocity) == (60, 100)
            notes.append(at)
        elif msg.type == "note_off":
            offs.append(at)
    assert notes == ticks and offs == [n + 60 for n in ticks] and at == 3840
    with wave.open(str(base.with_suffix(".wav")), "rb") as wav:
        assert (wav.getnchannels(), wav.getsampwidth(), wav.getframerate(), wav.getnframes()) == (1, 2, 32000, 128000)
        pcm = array("h", wav.readframes(wav.getnframes()))
        if sys.byteorder != "little":
            pcm.byteswap()
    assert pcm[-1] == 0
    if not frames:
        assert not any(pcm)
        continue
    assert not any(pcm[:frames[0]])
    assert pcm[frames[0] + 34] in ((4798, 4799, 4800) if track == 0 else (3199, 3200))
    # A RAM onset follows a silence, whereas a STREAM retrigger fades out its prior voice.
    if track == 0:
        assert not any(pcm[15000:frames[1]])
        assert pcm[frames[1] + 34] in (4798, 4799, 4800)
    else:
        assert all(pcm[i] != 0 for i in range(frames[0] + 64, frames[1] - 1))
        assert pcm[frames[1] + 34] in (3199, 3200)
    assert frames == [round(mido.tick2second(t, midi.ticks_per_beat, 500000) * 32000) for t in ticks]

print("Mido + Python wave validated shared starts, swing, gaps, retrigger, levels, empty stem and 128000-frame duration")
