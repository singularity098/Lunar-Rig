# The drive pedals against SPICE

The overdrives, distortions, fuzzes and the treble boost run their schematics (`src/engine/dsp/Circuit.hpp`,
`src/engine/blocks/DriveCircuits.hpp`; `docs/Architecture.md` 4.11, "The drives, from their schematics").
`compare.py` holds them against ngspice solving the whole pedal (`pedals.py`): the response to a tiny signal, the
harmonics of a tone, and the error on a guitar recording. It needs ngspice, g++, and Python 3 with NumPy, SciPy and
soundfile.

```sh
python3 tools/circuits/compare.py                                    # responses
python3 tools/circuits/compare.py --table                            # the numbers in tests/CircuitTests.cpp
tools/decode_recordings.sh
python3 tools/circuits/compare.py --clip build/recordings/gtr-chords.wav --only face muff
```

Metal, Octave, Gated Fuzz and the Chainsaw have no netlist here: they follow the plan of the pedals they are after, not a schematic.

Parts and values: the circuits in LiveSPICE (MIT; Tube Screamer, RAT, Big Muff, Blues Breaker, Fuzz Face) and
published schematics of the Klon, the DS-1 and the Rangemaster. The DS-1's come from the published analysis as
remembered, and the Tone Bender MkII's (`bender`) are the published ones as remembered; neither is checked against a drawing.
