// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The tracking benchmark on real playing: the owner's DI recordings (tests/recordings, see its README.md: a 6-string's
// chords, riffs and bends, then a 7-string in drop A and a 5-string bass playing every fret, sustained notes, fast
// picking, legato, chords and riffs) against note lists (<clip>.notes). Decode them first with
// tools/decode_recordings.sh (ffmpeg), then:
//   LUNAR_RIG_TRACKING_BENCH=1 ./build/lunar-rig-tests -tc="*real recordings*"
// LUNAR_RIG_TRACKING_CLIPS=1 prints each clip, LUNAR_RIG_TRACKING_DEBUG=1 each miss and stray note, and
// LUNAR_RIG_TRACKING_ONLY=<part of a name> takes only those clips. The scoring is in RealTracking.hpp.
//
// A .notes line is "start end notes" (seconds): a note listed is played and must sound (after a grace for its band
// to ring up, scored as delay), ?X may sound or not (a doubling or harmonic the recording can't settle), A|B is one of
// them (bends), and * is anything. Any other note sounding is a stray note.

#include "TestSupport.hpp"

#include "RealTracking.hpp"

#include <doctest/doctest.h>

using namespace lunarrig;

using namespace lunarrig::realtracking;

TEST_CASE("tracking benchmark on real recordings" * doctest::skip(std::getenv("LUNAR_RIG_TRACKING_BENCH") == nullptr))
{
    if (clips().empty())
    {
        std::printf("no decoded recordings: run tools/decode_recordings.sh\n");
        return;
    }
    realBench("poly note finder", polyFinder(0.0), false);
    realBench("poly note finder, lookahead 20 ms", polyFinder(20.0), false);
    realBench("poly note finder, with hiss and hum at -66 dB", polyFinder(0.0, 0.0005f), false);
    realBench("note tracker (mono)", monoTracker(0.0f, 0.0), true);
    realBench("note tracker (mono), lookahead 15 ms", monoTracker(0.0f, 15.0), true);
}

TEST_CASE("the poly note finder on the owner's recordings")
{
    if (clips().empty() || std::getenv("LUNAR_RIG_TRACKING_ONLY") != nullptr)
    {
        MESSAGE("no decoded recordings (tools/decode_recordings.sh), or only some of them: skipped");
        return;
    }
    // The finder rewritten on 2026-11-09 (PolyNoteFinder.hpp) against the filter bank before it, on all 34 clips
    // (908 notes, 842 s of note time): never found 55 (was 37: a strummed chord's octave doublings are often one note
    // with their lower octave now), missing note time 125 s (was 193 s), missing in every octave 26 s (was 76 s),
    // stray notes 1453, 84 s (was 4351, 401 s: 328 s of it harmonics of single notes). On the first eight clips alone
    // (chords, with their doublings listed as played) the filter bank, tuned on them, did better: 4 never found, 16 s
    // missing, 7 s of strays.
    // 2026-11-12 (the single-note tracker's note taken as one note alone in more cases: picked over and over, held
    // through its harmonics, and notes a semitone or two from it dropped): strays 86.1 s -> 58.9 s, missing 124.1 s ->
    // 123.4 s, never found 54 (bass 32.7 -> 17.7 s of strays, guitar 34.3 -> 24.9 s, first clips 19.1 -> 16.3 s).
    // 2026-11-17 (a louder peak's side lobes are no peaks; what's left of the note before in the windows ends once
    // the next one is clear by its period; and the single-note tracker's changes of that day): strays 58.9 s -> 48.8 s,
    // missing 123.4 s -> 121.1 s, never found 54 (bass 17.7 -> 12.8 s of strays, guitar 24.9 -> 21.3 s, first clips
    // 16.3 -> 14.7 s); no clip lost 30 ms.
    // 2026-11-17, pick scrapes (the single-note tracker holds back a faint picked note): strays 48.8 s -> 47.3 s,
    // missing 121.1 s (bass 12.8 -> 12.5 s of strays, guitar 21.3 -> 20.2 s).
    // 2026-12-23, the note network (NoteHearing.hpp), which was trained on these very clips, so its score here flatters
    // it (never found 25, 28.1 s missing, 30.1 s of strays): three networks each trained without a third of them score
    // 25, 30.0 s and 34.7 s on what they never heard (tools/notenet/folds.py). These bounds catch the code breaking;
    // judge a change by the folds. Most of the first clips' missing time is octave doublings in strummed chords.
    // 2026-12-24 (a note starts on evidence added up; docs/Architecture.md 4.11, "The network leads"): strays 30.1 s ->
    // 23.2 s for 28.1 -> 30.5 s missing (the bass 7.8 -> 5.3 s of strays, 0.65 -> 1.0 s missing), 31 never found; by the
    // folds 49.6 -> 30.7 s of strays and 28.7 -> 29.7 s missing.
    const auto plain = realBench("poly note finder", polyFinder(0.0), false, false);
    const RealScore& first = plain.sets[static_cast<int>(ClipSet::First)];
    CHECK(first.missed <= 25);
    CHECK(first.missingMs <= 17500.0);
    CHECK(first.missingClassMs <= 2300.0);
    CHECK(first.strayMs <= 10000.0);
    const RealScore& guitar = plain.sets[static_cast<int>(ClipSet::Guitar)];
    CHECK(guitar.missed <= 4);
    CHECK(guitar.missingMs <= 13000.0);
    CHECK(guitar.missingClassMs <= 3000.0);
    CHECK(guitar.strayMs <= 9200.0);
    const RealScore& bass = plain.sets[static_cast<int>(ClipSet::Bass)];
    CHECK(bass.missed <= 4);
    CHECK(bass.missingMs <= 1100.0);
    CHECK(bass.missingClassMs <= 850.0);
    CHECK(bass.strayMs <= 5700.0);
    // a live input's hiss and hum (-66 dB) cost some of the quiet bass notes' time, and add few strays
    // (the filter bank with them: 199 s missing, 365 s of strays; before 2026-11-12: 156 s missing, 94 s of strays;
    // before 2026-11-17: 153.4 s and 62.4 s, then 150.8 s and 51.8 s; with pick scrapes held back 150.8 s and 51.4 s)
    const auto noisy = realBench("poly note finder, with hiss and hum", polyFinder(0.0, 0.0005f), false, false);
    CHECK(noisy.total.missed <= 30);
    CHECK(noisy.total.missingMs <= 47000.0);
    CHECK(noisy.total.missingClassMs <= 23000.0);
    CHECK(noisy.total.strayMs <= 27000.0);
}

TEST_CASE("the note tracker on the owner's recordings")
{
    if (clips().empty() || std::getenv("LUNAR_RIG_TRACKING_ONLY") != nullptr)
    {
        MESSAGE("no decoded recordings (tools/decode_recordings.sh), or only some of them: skipped");
        return;
    }
    // (a chord counts as found when any of its notes plays)
    // Before the pitch tracker's rework of 2026-11-09 (PitchTracker.hpp; NoteTracker.hpp's repeated notes and mutes),
    // on all 34 clips (770 notes, 629 s of note time): 25 never found, 160 s missing (a sustained low string read an
    // octave up within seconds, a bass's fundamental under 60 Hz was taken for strings ringing together, notes
    // ended at every pick of a tremolo), 2501 stray notes, 72 s. Then 2 never found, 28 s missing, 1017 strays, 29 s.
    // With notes ringing together told apart (2026-11-10: a note found since its pick stays that note over the period
    // it shares with an open string ringing along, and the louder of a period's notes wins), on 35 clips (791 notes):
    // 2 never found, 26.3 s missing (was 28.3 s), 1005 strays, 27.3 s (was 30.1 s). With a low note's sharp picks and
    // a long note's harmonics held as that note (2026-11-12): 24.0 s missing, 25.5 s of strays (the bass 8.3 -> 6.0 s
    // missing, 11.1 -> 9.2 s of strays; bass-sustain 3.0 s of both -> 0.1 s).
    // With the reported pitch holding back from unclear estimates, a click in a repeated low note given a period to
    // show whether the level fell, and a pick-less new note judged against the last 60 ms' level (2026-11-17): 1
    // never found, 21.6 s missing, 22.5 s of strays (the bass 6.0 -> 4.7 s missing, 9.2 -> 6.9 s of strays; gtr-fast
    // 1.8 -> 1.0 s missing; bass-fast 3.0 -> 2.3 s missing, 1.6 -> 1.1 s of strays); no clip lost 30 ms.
    // Pick scrapes (2026-11-17: a faint picked note holds its pitch 40 ms first, a jump in the level is a pick): 21.6 s
    // missing, 21.0 s of strays (guitar 9.4 -> 8.5 s, bass 7.0 -> 6.5 s; gtr-frets-bridge 590 -> 257 ms).
    // The note network (2026-12-23; trained on these clips, see the poly test above): 3 never found, 11.2 s missing,
    // 17.6 s of strays; on clips it never heard 3, 13.0 s and 18.7 s.
    // The network leads (2026-12-24, NoteTracker.hpp): 4 never found (the bass 3, was 2), 7.8 s missing, 14.4 s of strays;
    // by the folds 15.2 -> 8.8 s missing and 21.9 -> 16.2 s of strays.
    const auto mono = realBench("note tracker (mono)", monoTracker(0.0f, 0.0), true, false);
    const RealScore& first = mono.sets[static_cast<int>(ClipSet::First)];
    CHECK(first.missed <= 1);
    CHECK(first.missingMs <= 6200.0);
    CHECK(first.strayMs <= 6400.0);
    CHECK(first.straySubMs <= 6100.0); // (palm-muted power chords, an octave below: the mute's thump is their fundamental)
    const RealScore& guitar = mono.sets[static_cast<int>(ClipSet::Guitar)];
    CHECK(guitar.missed <= 1);
    CHECK(guitar.missingMs <= 1100.0);
    CHECK(guitar.strayMs <= 4500.0);
    const RealScore& bass = mono.sets[static_cast<int>(ClipSet::Bass)];
    CHECK(bass.missed <= 3);
    CHECK(bass.missingMs <= 1500.0);
    CHECK(bass.strayMs <= 4800.0);
}

TEST_CASE("the note tracker follows a melody's high notes over an open string ringing along")
{
    // The owner's Axel F theme (2026-11-10, gtr-custom-axel-f-theme, in F# minor): the open D3 string rings along 10 dB
    // under the C#4 and D4, and the C#4 is left ringing 8 dB under the F#4 picked next. They used to play C#3, D3 and
    // F#2, the period each pair shares: 668 ms of the melody missing, 596 ms of notes an octave or two below it.
    // (With the note network, 2026-12-23, 214 ms of wrong notes, was 76: one of the few clips it does worse on.)
    const Clip* clip = nullptr;
    for (const Clip& c : clips())
        if (c.name == "gtr-custom-axel-f-theme")
            clip = &c;
    if (clip == nullptr)
    {
        MESSAGE("no decoded recordings (tools/decode_recordings.sh): skipped");
        return;
    }
    std::vector<Notes> out;
    const size_t latency = monoTracker(0.0f, 0.0)(clip->signal, out);
    const RealScore s = score(*clip, out, latency, true, false);
    CHECK(s.missed == 0);
    CHECK(s.missingMs <= 150.0);
    CHECK(s.straySubMs <= 100.0);
    CHECK(s.strayMs <= 250.0);
}
