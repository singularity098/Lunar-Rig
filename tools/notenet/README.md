# The note network

**Not in the plugin yet** (2026-12-23): it's being trained and tuned, so the network's weights, the trackers that use it and
Architecture's section on it aren't here.

What the plugin's note tracking listens to (`src/engine/dsp/NoteHearing.hpp`; how it's used and how well it does:
`docs/Architecture.md` 4.11, "The note network"). It needs Python 3 with NumPy, SciPy and PyTorch (the CPU build is
enough), g++, and the recordings decoded (`tools/decode_recordings.sh`).

```sh
cd tools/notenet
python3 dataset.py /tmp/notes --hours 3                  # about 7 GB: scenes, the recordings, their features
python3 train.py /tmp/notes /tmp/net.pt --steps 2600     # about 25 minutes on four cores
python3 export.py /tmp/net.pt                            # writes src/engine/dsp/NoteNetWeights.cpp
```

- `recordings.py`: the owner's recordings and their note lists as targets, and their single notes cut into a bank.
- `scenes.py`: plays the bank's notes as fast runs, tremolos, hammer-ons, strums, chugs, arpeggios and long notes, so that
  what sounds is known at every moment; `Modelled` does the same on made-up guitars and basses, so that the network
  doesn't only know the owner's.
- `features.cpp`: the network's input, computed by the plugin's own code (`NoteFeatures.hpp`). A change there needs a new
  data set and a new training.
- `model.py`: the network, the same as `NoteNet.hpp`. `train.py --start NET.pt` goes on from another; `--more DIR` adds data.
- `folds.py`: three parts of the recordings to leave out in turn (`dataset.py --hold $(python3 folds.py 0)`), so that a
  change can be tried on clips the network never heard. The network in the plugin is trained on all of them, so its own
  score on the recordings says little: judge a change by the folds.
- `fast_clips.py`: fast playing composed from the recordings' notes as benchmark clips.
