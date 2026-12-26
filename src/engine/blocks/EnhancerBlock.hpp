// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include "engine/Block.hpp"

namespace lunarrig {

// Enhancer: the two classic ways to make a dull sound clear, in one pedal (2026-12-26). First the BBE Sonic Maximizer's:
// the sound taken apart into lows, mids and highs whose sum leaves the lows some 2.5 ms and the mids half a millisecond
// behind the highs (a loudspeaker does the opposite), the lows (Low Contour) and the highs (Process) turned up in it, the
// highs by as much as the playing lacks them. Then the Aphex Aural Exciter's: harmonics made from what's above Tune, as
// strong for soft playing as for loud, and only they are added (Harmonics). No config.
extern const BlockDescriptor kEnhancerBlockDescriptor;

enum EnhancerParam {
    kEnhancerParamLowContour, // %
    kEnhancerParamProcess,    // %
    kEnhancerParamHarmonics,  // %
    kEnhancerParamTune,       // Hz
    kEnhancerParamLevel,      // dB
    kEnhancerParamCount
};

} // namespace lunarrig
