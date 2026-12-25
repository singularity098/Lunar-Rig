# The built-in presets

The presets Lunar Rig comes with (owner, 2026-12-25), listed in the **Defaults** folder of the preset menu and of Manage Presets, in a folder per amp and
one for the synths and instruments, **Synth** (the ones in `Synth/` here; owner, 2026-12-25).
Each is a saved preset's `preset.json` (a `.lunar` file is a zip with that inside), named after the preset, and is
embedded at build time as `builtin:/Presets/<name>.lunar` (`src/state/Preset.*`). They're read-only in the plugin.

Magnetar 5420 Clean is the one a new instance starts with until the user picks another default (`kFirstPreset`).

A preset's name starts with its amp's, which is the folder it's listed in (`kBuiltinPresetAmps` in
`src/state/Preset.hpp`: add a new amp there); one in `Synth/` is listed in Synth whatever its name. The folder isn't part of
the path, so no two may share a name.

To add one: save it in the plugin, using only built-in models (`builtin:/...`), so that it works on every computer, take
`preset.json` out of the `.lunar` file, put it here (or in `Synth/`) as `<name>.json`, reconfigure CMake, and list it in
`tests/PresetTests.cpp`. Never rename or remove one
that has shipped: projects, the default preset and Program Changes point at them by name.
