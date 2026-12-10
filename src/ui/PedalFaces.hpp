// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <vector>

namespace xythos {

// Knobs drawn on a block's built-in image (resources/blocks/), each turning one of the block's parameters: the same
// host parameter as its knob among the panel's controls, so turning either turns both. Positions are fractions of the
// image (x and the radius of its width, y of its height). Three knobs sit in a shallow triangle, the middle one higher,
// so its name gets a row of its own. Plain data, no DPF, so the tests can check it.
struct FaceKnob {
    const char* param; // the ParamSpec name
    float x, y, radius;
};

// An LED on a block's image: drawn lit while the block is on and dark while it's bypassed, over the image's own
// (x and the radius are fractions of the image's width, y of its height; the colour is the lit one)
struct FaceLed {
    float x, y, radius;
    unsigned char r, g, b;
};

// The image's latching footswitch (for a treadle, its toe): clicking it turns the block on or off
struct FaceSwitch {
    float x, y, radius;
};

// The colour of the face knobs' glowing rim, tinted from the blue-rim knob (resources/knobs/rim.png); all zero:
// plain black knobs (knob.png)
struct FaceRim {
    unsigned char r, g, b;
    bool lit() const { return r != 0 || g != 0 || b != 0; }
};

struct PedalFace {
    const char* typeId;
    std::vector<FaceKnob> knobs;
    std::vector<FaceLed> leds;
    FaceSwitch footswitch;
    FaceRim rim;
};

// The name a face engraves under a knob turning `param`: at most five letters, so neighbouring knobs' names don't run
// into each other ("Damping" is "Damp"); the panel's knobs keep the full names
const char* faceKnobLabel(const char* param);

// A block type's face knobs and LEDs, or nullptr if its image has none
const PedalFace* pedalFace(const char* typeId);

const std::vector<PedalFace>& pedalFaces();

// The generic pedal photos' faces (resources/pedals/, by image id "pedal-<n>"): a working footswitch and a power LED,
// and no knobs (owner, 2026-10-30): their painted knobs aren't any particular controls. nullptr for an unknown id.
// Also the rendered pedals' (resources/pedals/, "dspedal-<n>"; tools/blender/render_gear.py; owner, 2026-12-09): their
// knobs have no names, so they turn whatever the block's face knobs are, and have AmpSprites (their pointer, the LED lit,
// where the block's name is printed).
const PedalFace* genericPedalFace(const char* id);
const std::vector<PedalFace>& genericPedalFaces();
const std::vector<PedalFace>& renderedPedalFaces();

// The amp head photos' faces (resources/amps/, by image id "amp-<n>"; owner, 2026-10-31): five knobs on the head's blank
// panel turning the NAM block's Input, Bass, Middle, Treble and Output, a power LED beside the power switch, and the
// switch, which turns the block on or off. Coloured knobs only on heads that have that colour. nullptr for an unknown id.
// Also the half stacks' (resources/amps/, "stack-<n>"; owner, 2026-11-01), whose heads have the same.
const PedalFace* ampHeadFace(const char* id);
const std::vector<PedalFace>& ampHeadFaces();

// The half stack photos' faces (by image id "stack-<n>"): the head's five knobs, power LED and switch, as on the heads
const std::vector<PedalFace>& halfStackFaces();

// The rendered amp heads (Blender, tools/blender/render_amp.py; owner, 2026-12-08: real gear, no more alien look), by
// image id ("darksun-<n>"): five knobs turning the NAM block's Input, Bass, Middle, Treble and Output, and the power
// switch, which turns the block on or off. No LEDs: their knobs and lamp are part of the render (AmpSprites).
// ampHeadFace() finds these too. Also the rendered combos and half stacks ("dscombo-<n>", "dsstack-<n>";
// tools/blender/render_gear.py; owner, 2026-12-09), alike.
const std::vector<PedalFace>& renderedAmpFaces();

// What moves on a rendered head, rendered with it (resources/amps/parts/): its knobs' pointer, "<id>-pointer", drawn
// turned over each knob (the head image has the knobs without their pointers), a square `pointerHalf` (a fraction of
// the image's width) each side of the knob's centre; and "<id>-on", the lamp lit and the switches on, laid over
// (onX, onY, onW, onH) of the image (fractions of its width and height) while the block is on. The rendered combos and
// half stacks ("dscombo-<n>", "dsstack-<n>") have the same. A rendered pedal ("dspedal-<n>") also has where the UI
// prints the block's name (nameX, nameY, nameW, nameH, fractions of the image; nameH is the text's height) and the
// colour it, and its knobs' names, are printed in (0xRRGGBB); nameH is 0 on the rest, which have their names printed.
struct AmpSprites {
    const char* id;
    float pointerHalf;
    float onX, onY, onW, onH;
    float nameX = 0.0f, nameY = 0.0f, nameW = 0.0f, nameH = 0.0f;
    unsigned ink = 0;
    // A rendered pedal with recolourable layers (resources/pedals/layers/; the pedal colour schemes, owner, 2026-12-10):
    // its power LED's colour in its original look (0xRRGGBB; 0 on the rest). Its "<id>-glow" part, the light its LED
    // gives when lit, in white, is added over (onX, onY, onW, onH) tinted with the LED's colour (the scheme's, or this).
    unsigned led = 0;
};

// A rendered head's (or combo's, half stack's, pedal's) sprites, or nullptr for an image without them
const AmpSprites* ampSprites(const char* id);
const std::vector<AmpSprites>& allAmpSprites();

// The rendered pedal (resources/pedals/, "rpedal-<n>"; tools/blender/render_lineup.py; owner, 2026-12-09: every pedal
// its own) a block type shows in the Real look, or nullptr for a type without one; and whether an image is one of
// those (the rest are spares, which NAM pedal captures pick among)
const char* renderedTypePedal(const char* typeId);
bool isTypePedalImage(const char* id);

// The maker of a rendered head, combo, cabinet or half stack ("Monarch", "Darksun"), or nullptr for an image without
// one (the photos, the pedals); the Amp and Cab Image dialogs group by it
const char* gearMaker(const char* id);

} // namespace xythos
