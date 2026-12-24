# The Xylophone's samples

A xylophone, eight bars from G4 to C8 (as they sound), struck with soft (0), medium (1) and hard (2) mallets, softly
(`<mallet>-<midi>-0.mp3`) and hard (`<mallet>-<midi>-1.mp3`), stereo. Made by `tools/prepare_xylophone_samples.py`, which
also prints the bars' tuning and levels for `kXyloNotes` (`src/engine/blocks/XylophoneBlock.cpp`). The build embeds every
`.mp3` here (`cmake/EmbedSamples.cmake`); the pedal decodes them when the first Xylophone is made (about 10 MB, shared).

The recordings are from the **Versilian Community Sample Library** (https://github.com/sgossner/VCSL, "Xylophone"),
released under CC0 1.0 (public domain).
