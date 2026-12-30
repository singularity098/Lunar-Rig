<h1>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="resources/logo/lunar-rig.png">
    <img src="resources/logo/lunar-rig-light.png" alt="Lunar Rig" width="460">
  </picture>
</h1>

**A free, open source guitar rig plugin for Linux, Windows and macOS.** Load your [Neural Amp Modeler](https://github.com/sdatkinson/NeuralAmpModelerCore) captures and cab IRs, put them in a chain with over 100 built-in pedals, synths and bass DI boxes, and play. VST3 and LV2, plus AU on macOS.

![Lunar Rig](docs/images/screenshot.png)

> **Status: pre-release.** Everything below works and is tested, but v1.0 isn't out yet: for now, use the [development build](#download), or [build it yourself](#building). Bug reports and ideas are welcome in [Issues](https://github.com/singularity098/lunar-rig/issues).

## Download

No GitHub account needed:

- [Latest release](https://github.com/singularity098/lunar-rig/releases/latest)
- [Development build](https://github.com/singularity098/lunar-rig/releases/tag/dev): the latest build of main, newer and less tested

On Windows, get the installer (`...-windows-x86_64-setup.exe`).

## Features

**Amps and cabs**
- Ready to play when it's installed: six NAM models of a two-channel combo amp are built in (**Add Block → NAM → Defaults**), with presets that use them.
- NAM models, both A1 and the newer A2. One A2 file runs in Full or Lite mode (Lite costs less CPU), set globally or per block.
- Cab IRs from `.wav` files, at any sample rate, with low and high cut, and zero latency.
- Bass, middle and treble on every NAM block, to shape each side of a split.
- Optional per-block level normalization (on by default): NAM models from the loudness stored in the file, IRs on a guitar amp's spectrum, so everything comes in at a similar level. The target levels are in Settings.
- Every block shows a picture: amp heads, half stacks and speaker cabinets for your NAM models and IRs (changeable), and pedals whose knobs and footswitches work. An amp's channels all show the same amp, its channel light in the colour the file names ("green", "red", "blue"...).

**Your library**
- Point it at your NAM and IR folders. It browses them as they're organised, looks inside `.zip` files without unpacking them, and searches everything at once (names, folders, gear metadata).
- Star your favorites. Favorites follow the file's content, so they survive renaming and moving.
- Shows each model's gear type (amp head, amp + cab, pedal...) and architecture, and warns about a missing or doubled cab.
- Use your own pictures for any block (PNG, JPEG or WebP): right-click its image, or **Image…** on its panel. For a NAM model or IR, put a picture with the same name next to it (`My Amp.png` next to `My Amp.nam`) and it shows up by itself; **Image…** can save one there for you too.

**Tones from TONE3000**

<a href="https://www.tone3000.com"><img src="resources/tone3000/tone3000-logo.png" alt="TONE3000" height="28"></a>

- Powered by [TONE3000](https://www.tone3000.com): a free library of NAM captures and IRs of real amps, pedals and cabinets, made by musicians around the world. Open **Add Block → TONE3000**, sign in once (in your browser), and pick from your favorites, your uploads and your downloads, TONE3000's trending and latest tones, or browse the whole library. A model you pick is downloaded and heard in your chain at once, with its creator, license and a link back to its page.
- Presets with TONE3000 tones carry where each one came from rather than the file, so whoever opens one gets it from TONE3000 with a click.

**The chain**
- Up to 32 blocks, left to right. Drag to reorder, middle-click to enable or bypass, double-click to replace, copy and paste. Add Block plays the block you pick in the chain before you commit to it.
- Split the chain into two parallel paths and merge them back, with balance, level, pan and phase invert per path. Run two amps at once, or a wet/dry rig. A fine time alignment lines the paths up, Lunar Rig warns when two amps or cabs are out of phase, and the second path can run on a second CPU core.
- Zero latency by default: nothing in the chain adds latency unless you turn on a pedal's Lookahead (a few ms, reported to your DAW).
- Mono or stereo processing, with a global input level, Retune (a virtual capo and drop tuner that keeps chords clean, before the chain), output level, meters and an output limiter.

**Built-in pedals**, written from scratch, most with several types:

| Category | Pedals |
| --- | --- |
| DI (bass) | Studio DI, Valve DI, Opto DI, Hi-Fi Preamp, Tube Preamp, British Preamp, Driver DI, Dual Drive, Modern Drive, Crossover Drive |
| Distortion | Boost, Overdrive, Distortion, Chainsaw, Fuzz, Bender Fuzz, Gated Fuzz, Envelope Drive, Bitcrusher, Jawari |
| Dynamics | Compressor, Diode Bridge, Console Comp, Opto Leveler, Opto Stomp, FET Limiter, Squash Comp, Multiband Comp, Noise Gate, Hum Eliminator, Volume, Auto Swell, Kill Switch |
| EQ | Graphic EQ, 10-Band EQ, 15-Band EQ, Parametric EQ, Enhancer, Single Coil, Acoustic Sim |
| Modulation | Chorus (and vibrato), Flanger, Phaser, Barber Pole, Modulation Sweeper, Tremolo, Rotary, Doubler, Ring Mod, Warble, Slicer, Swarm, Chaos Mod |
| Reverb | Reverb (room, hall, plate), Spring Reverb, Shimmer, Freeze, Bloom Reverb, Gated Reverb, Reverse Reverb, Sympathetic Strings |
| Delay | Delay, Doppelganger Delay, Tape Echo, Analog Delay, Ducking Delay, Reverse Delay, Pitch Delay, Beat Repeat, Grain Cloud, Tape Stop, Bouncing Ball, Pattern Delay |
| Pitch | Octave, Poly Octave, Pitch Shifter, Whammy, Auto Whammy, Harmonizer, Strum Machine, Hard Tune, Detune, Feedback |
| Synth | Arpeggiator, Organ, Synth, Super Saw, FM Synth, Fold Synth, Acid Synth, String Machine, Chip Synth, Theremin, Sync Lead, Phase Distortion, Wavetable, Sub Bass, Laser, Drone Keeper, Harmonic Painter, Bass (electric, upright, acoustic and synth basses), Brass (trumpet, flugelhorn, French horn, trombones, tuba), Woodwinds (saxophones, flutes, clarinets), Harmonica & Accordion, Violin (viola, cello), Plucked Strings (banjo, mandolin, ukulele, harp, zither), Piano, Mallets (xylophone, marimba, vibraphone, glockenspiel, tubular bells, balafon), Fart, Sampler, MIDI Out |
| Filter | Filter, Robot Filter |
| Wah | Wah, Auto Wah, Talk Box |

A few that you won't find everywhere: the **Doppelganger Delay**, whose echoes alternate between a flanger and a chorus; the **Modulation Sweeper**, which morphs back and forth between two or three of chorus, flanger, phaser and vibrato; the **Hum Eliminator**, which learns a single coil's hum while you turn the guitar about with the strings muted, like calibrating a compass, then subtracts it whichever way you point it, without filtering your guitar; a **Poly** mode on every synth and every other pedal that follows your notes, so the synths play chords, each note with its own voice; **MIDI Out**, which turns your playing into MIDI notes for a synth plugin after Lunar Rig; and an optional **HQ** mode on the pitch shifting pedals for a cleaner sound.

Delay times and modulation rates can sync to your DAW's tempo, and synced LFOs lock to the beat.

**Built-in tools**
- **Tuner**: accurate to ±0.1 cent from a 5-string bass's low B to the 24th fret of the high E. Three views (a needle, the Aurora strobe and Runes), adjustable reference pitch (A4 = 415–466 Hz), mutes your guitar while you tune.
- **Metronome**: 20–300 BPM, tap tempo, odd meters with beat grouping (7/8 as 2+2+3), per-beat accents, subdivisions including swing, tempo and gap trainers, and DAW sync. Sample-accurate.
- **Looper**: always at hand from the top bar, and outside the chain, so a loop keeps playing when you change presets. Record a set number of bars after a count-in with a click, or freely; overdub, delete any pass, reverse, half speed, set where playback starts, compensate for your interface's latency, and save the loop as a WAV or FLAC file.

**Everything else**
- Presets: start from the built-in ones (the **Defaults** folder in the preset menu: amps, synths and instruments), save your own into your own folders, step through a folder with the arrows beside the preset's name, sort and preview them in **Manage Presets**, set a default for new instances, and export a preset with its NAM files, IRs and images embedded to share it. If a file is missing when a preset loads, Lunar Rig finds it in your library by its content.
- Undo and redo (200 steps) for every chain edit and block setting.
- Every block control can be automated in your DAW and mapped to MIDI (right-click → MIDI Learn). Automation and MIDI follow the block when you move it.
- MIDI footswitches that send Program Change work too: learn one onto any switch, or assign one to a preset in **Manage Presets** to load it, even with the plugin window closed.
- Hover over any knob, button or pedal for a plain-English explanation of what it does.
- A resizable, HiDPI-aware, interface in five bases, Darker, Dark, Normal, Light and Lighter, each in a choice of colors, and any one pedal or amp can be shown in another. It scales down evenly to fit small screens, and a touch mode suits a touchscreen on a pedalboard.
- A notice in the top bar when a newer build is out, from releases or from the development builds (checked at most once a day; turn it off, pick the channel or Check Now in About). Lunar Rig never updates itself.

## Requirements

- **Linux or Windows**, 64-bit x86, or **macOS 11** (Big Sur) or later, on Apple Silicon or Intel.
- **On x86 (including Intel Macs), a CPU with AVX2 and FMA**: Intel Haswell (2013) or newer, AMD Excavator or Zen or newer.
- **A DAW that hosts VST3, LV2 or (on macOS) AU plugins.** Lunar Rig is mainly tested in [Reaper](https://www.reaper.fm/). In Reaper on Linux, the VST3 version redraws more smoothly than the LV2 one.

## Installing

**Windows**: run the installer (`LunarRig-<version>-windows-x86_64-setup.exe`). It puts the plugin where your DAW looks for it, updates an older version, and can be uninstalled from Windows' list of apps. It isn't code-signed yet, so Windows may say it protected your PC: click **More info**, then **Run anyway**.

**By hand**, on any system: copy the plugin bundles (from a download, or built below, in `build/bin/`) to your plugin folders:

| | VST3 | LV2 | AU |
| --- | --- | --- | --- |
| Linux | `~/.vst3/lunar-rig.vst3` | `~/.lv2/lunar-rig.lv2` | |
| Windows | `C:\Program Files\Common Files\VST3\lunar-rig.vst3` | `C:\Program Files\Common Files\LV2\lunar-rig.lv2` | |
| macOS | `~/Library/Audio/Plug-Ins/VST3/lunar-rig.vst3` | `~/Library/Audio/Plug-Ins/LV2/lunar-rig.lv2` | `~/Library/Audio/Plug-Ins/Components/lunar-rig.component` |

Then rescan plugins in your DAW and add **Lunar Rig** to a track.

On macOS the plugins aren't signed with an Apple Developer ID yet, so after downloading them, clear the quarantine
flag or macOS will refuse to load them:

```sh
xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/*/lunar-rig.*
```

## Getting started

1. Choose your NAM folder and IR folder in the short tour that opens the first time, or later in **Settings** (the gear at the top right), where you can also take the tour again.
2. Click **+** in the chain to add a block: pick **NAM** for an amp, **IR** for a cab, or any pedal category. The search box at the top searches all of them.
3. Click a block to see its controls below the chain. Drag blocks to reorder them; right-click one to bypass, replace, remove, copy it, change its image or MIDI-learn its bypass.
4. Hover the gap between two blocks for buttons to insert a block there or split the chain.
5. Save the rig from the preset menu at the top, next to the logo.

Handy shortcuts: double-click a knob to reset it, Shift-drag (or Shift + mouse wheel) for fine control, Ctrl+Z / Ctrl+Shift+Z (or Ctrl+Y) to undo and redo.

## Building

You need a C++20 compiler and CMake 3.24 or newer.

**Linux** (Debian/Ubuntu package names):

```sh
sudo apt install build-essential cmake ninja-build git \
    libgl1-mesa-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libdbus-1-dev
git clone --recursive https://github.com/singularity098/lunar-rig
cd lunar-rig
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

**macOS** (Xcode or its Command Line Tools, and [Homebrew](https://brew.sh) for CMake and Ninja); builds a
universal binary:

```sh
brew install cmake ninja
git clone --recursive https://github.com/singularity098/lunar-rig
cd lunar-rig
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

**Windows** (Visual Studio 2022):

```sh
git clone --recursive https://github.com/singularity098/lunar-rig
cd lunar-rig
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The plugins are written to `build/bin/` (`lunar-rig.vst3` and `lunar-rig.lv2`, and `lunar-rig.component` on macOS). If you cloned without `--recursive`, run `git submodule update --init --recursive` first.

To run the tests: `ctest --test-dir build --output-on-failure`.

TONE3000 uses Lunar Rig's publishable API key, the default of `LUNAR_RIG_TONE3000_CLIENT_ID`. A fork that ships its own builds should use its own key ([tone3000.com](https://www.tone3000.com) → Settings → API Keys); `-DLUNAR_RIG_TONE3000_CLIENT_ID=` leaves TONE3000 out. Never use a secret key (`t3k_cs_…`); CMake refuses it.

## Contributing

Bug reports, ideas and pull requests are welcome. For a larger change, open an issue first so we can talk it through. The design is described in [docs/Architecture.md](docs/Architecture.md) and the agreed feature list is in [docs/Requirements.md](docs/Requirements.md). New effects are one class and one line in the block registry; see `src/engine/BlockRegistry.cpp`.

## Credits

Lunar Rig is built on:

- [NeuralAmpModelerCore](https://github.com/sdatkinson/NeuralAmpModelerCore) by Steven Atkinson (MIT), with [Eigen](https://eigen.tuxfamily.org/) and [nlohmann/json](https://github.com/nlohmann/json)
- [DPF](https://github.com/DISTRHO/DPF), the DISTRHO Plugin Framework (ISC), with NanoVG
- [FFTConvolver](https://github.com/HiFi-LoFi/FFTConvolver) (MIT), [miniz](https://github.com/richgel999/miniz) (MIT), [xxHash](https://github.com/Cyan4973/xxHash) (BSD-2), [libwebp](https://github.com/webmproject/libwebp) (BSD-3, decoding the built-in images) and [stb_image](https://github.com/nothings/stb) (public domain/MIT, decoding your own images), [dr_libs](https://github.com/mackron/dr_libs) (public domain/MIT-0: dr_wav, dr_flac, dr_mp3, reading the Sampler's samples) and [doctest](https://github.com/doctest/doctest) (MIT)
- The Brass, the Violin and the Woodwinds' flutes and clarinets are made from recordings in Versilian Studios' [VSCO 2 Community Edition](https://github.com/sgossner/VSCO-2-CE), and the saxophones, harmonicas, Piano, mallet instruments, harp and zither from their [Versilian Community Sample Library](https://github.com/sgossner/VCSL) (both CC0; recorded by Sam Gossner and Simon Dalzell); the banjo from [ganjo](https://github.com/sfzinstruments/ganjo), the ukulele and accordion from [FreePats](https://freepats.zenvoid.org) and the mandolin from a [freesound](https://freesound.org/s/255837/) scale by Taku19810729 (all CC0)
- The Bass is made from [Karoryfer Samples](https://github.com/sfzinstruments)' bass guitars and double bass (CC0), listed in [resources/bass](resources/bass/README.md)
- The Sampler's built-in sounds are CC0 recordings from freesound.org, listed in [resources/sounds](resources/sounds/README.md)
- The [Jost](https://github.com/indestructible-type/Jost) font (SIL Open Font License)
- Tones from [TONE3000](https://www.tone3000.com), through its API; the TONE3000 logos in `resources/tone3000/` are TONE3000's trademarks, not covered by Lunar Rig's license

Also from the same author: [Fretbored](https://singularity098.github.io/fretbored/), a free web app for learning the guitar neck.

## License

MIT. See [LICENSE](LICENSE).

<p align="center">
  <sub>Lunar Rig is free software by</sub><br><br>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="resources/logo/lunar-magma-dark.svg">
    <img src="resources/logo/lunar-magma-light.svg" alt="Lunar Magma" width="200">
  </picture>
</p>
