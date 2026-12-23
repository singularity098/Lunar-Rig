# SPDX-License-Identifier: MIT
# Copyright (c) 2026 singularity098
"""Three parts of the recordings for testing the note network on clips it never saw: fold k is trained without part k."""
HOLD = [
    "gtr-frets-bridge bass-frets-pick gtr-custom-e-minor-pentatonic-noodling bass-custom-311-what-was-i-thinking gtr-chords chugging-riff "
    "power-chords gtr-fast gtr-custom-axel-f-theme bass-sustain octave-shapes",
    "gtr-custom-high-frets bass-custom-drop-a-string-walk-finger bass-custom-drop-a-string-walk-pick gtr-custom-tetris-theme "
    "bass-custom-limp-bizkit-rearranged gtr-low-chords slow-riff open-g-chord bass-fast string-bends gtr-legato gtr-sustain bass-noise",
    "gtr-frets bass-frets gtr-custom-high-string_chords gtr-custom-slow-ringing-arpeggios-e-g-d-c bass-custom-metallica-anesthesia "
    "bass-custom-fast-picked open-d-chord ringing-arpeggio bass-legato bass-custom-sustain-a-open gtr-noise",
]
HOLD = [h.split() for h in HOLD]
if __name__ == "__main__":
    import sys
    import recordings
    assert sorted(sum(HOLD, [])) == recordings.clips(), set(recordings.clips()) ^ set(sum(HOLD, []))
    print(" ".join(HOLD[int(sys.argv[1])]) if len(sys.argv) > 1 else "ok")
