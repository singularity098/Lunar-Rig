# What the Trumpet (with the other brass), the Violin, the Saxophone (with the other woodwinds) and the Harmonica play from

Measurements of real players' notes, not audio: for each recorded note the level of each of its harmonics and of the
noise around them, and for some notes how the pitch, the loudness, the noise and every harmonic moved, 100 times a
second. `tools/prepare_instruments.py` makes them (it says how, and its `write()` is the file format);
`src/engine/dsp/PerformedTone.*` plays them. The build embeds every `.bin` here (`cmake/EmbedSamples.cmake`).

- `violin`: a solo violin, soft and loud, with its motion
- `viola`, `cello`: sections, their tone only; the viola moves as the violin does, the cello as `bass`
- `bass`: a solo double bass, for its motion
- `trumpet`: a solo trumpet at three levels, with its motion; `harmon`, `straight`: the same with a mute, their tone only
- `horn`: a French horn at three levels, the middle one's motion; `hornmute`: with a mute, its tone; `flugelhorn`: its notes 5
  semitones up
- `trombone`, `tuba`: the same way; `basstrombone`: the trombone's notes 5 semitones down
- `piccolotrumpet`: the trumpet's notes 9 semitones up; `harmonlow`, `straightlow`, `straighttuba`: its mutes on the low
  brass, 14 and 24 down

- `tenor`, `soprano`: a tenor saxophone and a saxello (a soprano's sister), soft and loud, their tone only; `tenorvib`,
  `sopranovib`: notes with vibrato, for their motion; `alto`, `baritone`: the tenor's notes 5 semitones up, 7 down
- `flute`, `flutevib`: a flute the same way; `piccolo`, `altoflute`, `bassflute`: its notes 12 up, 5 and 12 down
- `clarinet`: a clarinet at three levels; `clarinetplay`: its motion; `altoclarinet`, `bassclarinet`: its notes 7 and 12
  semitones down
- `harmonica`: a blues harp in C, soft to hard; `chromatic`: a chromatic harmonica; `harmonicavib`, `chromaticvib`: notes with
  vibrato, for their motion
- `accordion`: a button accordion, one reed a note

The recordings are from Versilian Studios' **VSCO 2 Community Edition** (https://github.com/sgossner/VSCO-2-CE) and, for
the saxophones and harmonicas, their **Versilian Community Sample Library** (https://github.com/sgossner/VCSL), and for the accordion FreePats'
https://github.com/freepats/button-accordion-HN, all released under CC0 1.0 (public domain).
