# The Bass pedal's samples

Nine basses, `<bass>-<midi>-<layer>.mp3` (midi as it sounds; layer 0 soft, 1 hard), mono: a bass goes down the middle. Made by
`tools/prepare_bass_samples.py`, which also prints the notes' levels for `src/engine/blocks/BassBlock.cpp`. The build embeds
every `.mp3` here (`cmake/EmbedSamples.cmake`); the pedal decodes them when it's first used, and rings them on past their ends
while a note is held.

All made from recordings by Karoryfer Samples, released under CC0 1.0 (public domain):

- `studio`: an electric bass with round wound strings, its neck pickup, https://github.com/sfzinstruments/karoryfer.fashionbass
- `rock`: a picked one, https://github.com/sfzinstruments/karoryfer.black-and-blue-basses ("babyblue")
- `metal`: a Jazz bass with round wound strings, both pickups, played hard, https://github.com/sfzinstruments/karoryfer.growlybass
- `vintage`: old, dead flatwound strings, https://github.com/sfzinstruments/karoryfer.swagbass
- `muted`: flatwounds, picked and muted, https://github.com/sfzinstruments/karoryfer.pastabass ("tagliatelle")
- `upright`: a double bass, plucked, https://github.com/sfzinstruments/karoryfer.meatbass

Three are not recordings of what they're named after, for want of a free one, but made from those (how: the script's header):

- `slap`: the Jazz bass of `metal` played hard enough that its strings hit the frets, its mids scooped, its attack and highs up
- `fretless`: the same bass played less hard, each note opening after it's plucked, as a string on a bare fingerboard does
- `acoustic`: a short-scale bass's round wounds (`pastabass`, "spaghetti") through a wooden body's resonances

Every note is put in tune, and held up where it dies away sooner than its neighbours (a neck's dead spots).
