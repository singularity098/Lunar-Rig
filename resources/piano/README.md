# The Piano's samples

A Steinway B, 20 notes from A#0 to D7, four semitones apart, struck softly (`<midi>-0.mp3`) and hard (`<midi>-1.mp3`),
stereo. Made by `tools/prepare_piano_samples.py`, which also prints the notes' tuning and levels for `kPianoNotes`
(`src/engine/blocks/PianoBlock.cpp`). The build embeds every `.mp3` here (`cmake/EmbedSamples.cmake`); the pedal decodes
them when the first Piano is made (about 0.1 s, 45 MB, shared by every Piano).

The recordings are from the **Versilian Community Sample Library** (https://github.com/sgossner/VCSL, "Grand Piano,
Steinway B"), released under CC0 1.0 (public domain).
