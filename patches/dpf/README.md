# DPF patches

CMake applies these to the `deps/DPF` checkout at configure time on every platform (in name order, skipping ones already applied), so
the submodule keeps pointing at upstream DPF. `.gitmodules` sets `ignore = dirty` for DPF, so the patched checkout
doesn't show as modified.

To change a patch: edit `deps/DPF`, then `git -C deps/DPF diff > patches/dpf/<name>.patch` (one patch per change:
reverse-apply the others first, or keep them in separate files). After updating the submodule, reconfigure; CMake
stops with an error if a patch no longer applies.

- `0001-vst3-x11-event-handler.patch`: on Linux, the VST3 UI registers its X11 connection with the host run loop
  (`IRunLoop::registerEventHandler`), so mouse events are handled and redrawn as soon as they arrive. DPF only
  registers a 16 ms timer, which Reaper runs at about 30 Hz, so dragging was choppy. The event callback only
  processes window events (no `uiIdle`), so a redraw's own X11 traffic can't keep waking it; the timer still drives
  idle work. Events Xlib queued while drawing (the fd stays quiet for those) are handled in the same call, for up to
  8 ms; the timer callback does the same after its idle work (its redraws can leave events queued, which then waited
  a whole tick: the owner saw 21 ms worst gaps at ~80 frames/s). In a test host with a 30 ms timer and 125 Hz mouse motion, frames went from 33/s to 53-66/s under software
  OpenGL (llvmpipe, ~16 ms a frame); with a GPU it should keep up with the mouse. Worth offering upstream.
- `0002-report-latency-changes.patch`: hosts hear about a latency that changes while the plugin runs. For VST3, DPF sends
  it as a hidden output parameter; the host passes it on to the edit controller, which then calls
  `restartComponent(kLatencyChanged)`. But DPF sent the value from when the plugin was made, always the same, which a host
  may take for no change; now it sends the new one. For AU, the latency property's listeners are called, which DPF never
  did. LV2 needed nothing (a port). Worth offering upstream.
- `0003-host-position.patch`: the host's bar and beat in every time signature (2026-12-26). VST3: a bar's length in
  quarters was a whole number, wrong in 7/8 and 5/8 and zero in 3/16, where it divided by it and took the host down;
  positions before the song's start (pre-roll) were off; and the bar is the host's own where it gives one
  (`kBarPositionValid`, now asked for), so it's right after the time signature changes. LV2: between the host's
  position messages, the next bar came a buffer early. Worth offering upstream.
- `0004-lv2-tempo.patch`: an LV2 host's tempo in quarter notes (2026-12-26). Hosts count different notes with it (Ardour
  the tempo's own, mostly quarters; qtractor the time signature's beats); our `src/engine/metronome/HostBeatRate.hpp`,
  which this includes, finds out which from how fast the host's positions move. The plugin gets quarter notes, as in
  VST3, and the position between the host's messages goes by at the right rate (in 6/8 it could go at half speed).
- `0005-windows-context-leak.patch`: on Windows, pugl (DPF's window library) made two OpenGL contexts for every window and kept only the
  second, so each time the plugin's window opened it leaked one, about 27 MB in Wine, until the host closed (2026-12-27).
  The one that was used is the one that's left. It changes `dgl/src/pugl-upstream`, a submodule of DPF's: resetting DPF's
  checkout (below) leaves it as it is, so if this patch itself changes, reset that one by hand
  (`git -C deps/DPF/dgl/src/pugl-upstream checkout .`). Worth offering upstream.

When a patch doesn't apply because the checkout has an older version of our patches, CMake resets the submodule and
applies them all afresh; what it had is saved as `<build>/DPF-before-reset.patch`.
