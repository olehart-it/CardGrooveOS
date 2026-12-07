"""Check the two arrangement fixtures with an independent SMF parser."""
import sys
import mido


def verify(path, expected_notes):
    midi = mido.MidiFile(path)
    assert midi.type == 0 and midi.ticks_per_beat == 480 and len(midi.tracks) == 1
    time = 0
    notes, off, tempo, signatures = [], [], [], []
    for msg in midi.tracks[0]:
        assert msg.time >= 0
        time += msg.time
        if msg.type == "set_tempo":
            tempo.append((time, msg.tempo))
        elif msg.type == "time_signature":
            signatures.append((time, msg.numerator, msg.denominator))
        elif msg.type == "note_on":
            assert (msg.note, msg.velocity, msg.channel) == (60, 100, 0)
            notes.append(time)
        elif msg.type == "note_off":
            assert (msg.note, msg.channel) == (60, 0)
            off.append(time)
    assert tempo == [(0, 500000)]
    assert signatures == [(0, 4, 4)]
    assert notes == expected_notes and off == [tick + 60 for tick in notes]
    assert midi.tracks[0][-1].type == "end_of_track" and time == 3840


verify(sys.argv[1], [144, 1824])
verify(sys.argv[2], [1920])
print("Mido independently validated Format 0, Tempo, 4/4, swing, Note On/Off, EOT and aligned tracks")
