# The Xylophone pedal's samples

A xylophone, eight bars from G4 to C8 (as they sound), struck with soft (0), medium (1) and hard (2) mallets, softly
(`<mallet>-<midi>-0.mp3`) and hard (`<mallet>-<midi>-1.mp3`), stereo. Made by `tools/prepare_xylophone_samples.py`, which
also prints the bars' tuning and levels for `src/engine/blocks/XylophoneBlock.cpp`.

The pedal's other instruments the same way, `<instrument>-<midi>-<layer>.mp3`, made by `tools/prepare_struck_samples.py`:
`marimba`, `vibes0` and `vibes1` (a vibraphone with soft and hard mallets, its motor off), `glock` (glockenspiel), `bells`
(tubular bells; their midi is the note heard, which is none of their partials) and `balafon`.

The build embeds every `.mp3` here (`cmake/EmbedSamples.cmake`); the pedal decodes an instrument's when it's first used.

The recordings are all from the **Versilian Community Sample Library** (https://github.com/sgossner/VCSL), released under
CC0 1.0 (public domain).
