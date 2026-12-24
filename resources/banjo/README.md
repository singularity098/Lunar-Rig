# The Plucked Strings pedal's samples

A banjo and the other plucked strings of the pedal, `<instrument>-<midi>-<layer>.mp3` (midi as it sounds; layer 0 soft,
1 hard; an instrument with one layer uses it for both), stereo. Made by `tools/prepare_struck_samples.py`, which also prints
the notes' tuning and levels for `src/engine/blocks/BanjoBlock.cpp`. The build embeds every `.mp3` here
(`cmake/EmbedSamples.cmake`); the pedal decodes an instrument's when it's first used.

All made from recordings released under CC0 1.0 (public domain):

- `banjo`: a six-string banjo, https://github.com/sfzinstruments/ganjo
- `ukulele`: https://github.com/freepats/ukulele1 (FreePats)
- `harp` ("Concert Harp"), `zither` (a đàn tranh, a Vietnamese zither): the Versilian Community Sample Library,
  https://github.com/sgossner/VCSL
- `mandolin`: not a recording but made from one, the partials and the pick's click measured in "mandolin-CDEFGABC" by
  Taku19810729 (https://freesound.org/s/255837/), one short, noisy scale
