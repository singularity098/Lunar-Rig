// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <vector>

namespace lunarrig {

// Knobs drawn on a block's built-in image, each turning one of the block's parameters: the same host parameter as its
// knob among the panel's controls, so turning either turns both (on a rendered pedal `param` is empty: it turns what
// faceParams() gives). Positions are fractions of the image (x and the radius of its width, y of its height). Plain
// data, no DPF, so the tests can check it.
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

// A slider on a block's image (owner, 2026-12-11: the EQ pedals, every band on the face): its cap slides between
// `top` (the control at its top) and `bottom` (at its bottom), fractions of the image's height, at `x` (of its width);
// `width` is the cap's (of the image's width). Like a rendered pedal's knobs, `param` is empty: a face's sliders turn
// the block's knobs in the panel's order (genericFaceParams() in the UI). The cap is the image's "pointer" part.
struct FaceSlider {
    const char* param;
    float x, top, bottom, width;
};

struct PedalFace {
    const char* typeId;
    std::vector<FaceKnob> knobs;
    std::vector<FaceLed> leds;
    FaceSwitch footswitch;
    FaceRim rim;
    std::vector<FaceSlider> sliders = {}; // a slider pedal's (its knobs are none)
};

// The name a face engraves under a knob turning `param`: at most five letters, so neighbouring knobs' names don't run
// into each other ("Damping" is "Damp"); the panel's knobs keep the full names
const char* faceKnobLabel(const char* param);

// The controls a pedal type's face knobs turn, the most important first (2-3; they were placed on its photo until the
// photos were redone in Blender, owner 2026-12-10): a rendered pedal's knobs, which have no names, turn these, then
// the type's first other knobs. nullptr for a type without its own.
struct FaceParams {
    const char* typeId;
    std::vector<const char*> params;
};
const FaceParams* faceParams(const char* typeId);
const std::vector<FaceParams>& allFaceParams();

// The rendered pedals' faces (resources/pedals/; owner, 2026-12-10), by image id: ("apedal-<n>" for the
// block types, "pedal-<n>" the generic ones; tools/blender/decal_pedals.py). Their knobs have no names, so they
// turn whatever the block's face knobs are (faceParams()), and they have AmpSprites (their pointer, the LED lit, where
// the block's name is printed). nullptr for an unknown id.
const PedalFace* genericPedalFace(const char* id);
const std::vector<PedalFace>& renderedPedalFaces();

// The amps' faces (resources/amps/, tools/blender/gear_space.py; owner, 2026-12-23), by image id ("lhead-<n>",
// "lcombo-<n>", "lstack-<n>"): five knobs turning the NAM block's Input, Bass, Middle, Treble and Output, and the power
// switch, which turns the block on or off. No LEDs: what lights is the render's (AmpSprites). nullptr for an unknown id.
const PedalFace* ampHeadFace(const char* id);
const std::vector<PedalFace>& renderedAmpFaces();

// What moves and lights on a rendered amp or pedal, rendered with it (resources/amps/parts/):
// - "<id>-pointer", its knobs' pointer, drawn turned over each knob (the image has the knobs without them): a square
//   `pointerHalf` (a fraction of the image's width) each side of the first knob's centre (others by their radius to its); 0 on
//   the combos with their controls on top, facing up, where which way they point can't be seen;
// - "<id>-glow", the light its LED gives, in white, added over (onX, onY, onW, onH) (fractions of the image) while the
//   block is on, tinted: a pedal's in `led`, an amp's in the colour of the channel its file names (ampChannelColour());
// - "<id>-lights", what else lights with it, added over the whole image: a pedal's (its glyph and its pointers' glow; a
//   treadle without knobs has none) in white, tinted with `led`, an amp's in its own colours.
// A pedal also has where the UI prints the block's name (nameX, nameY, nameW, nameH, fractions of the image; nameH is
// the text's height) and the colour it, and its knobs' names, are printed in (0xRRGGBB); an amp's names are on it, and
// its nameH is 0.
struct AmpSprites {
    const char* id;
    float pointerHalf;
    float onX, onY, onW, onH;
    float nameX = 0.0f, nameY = 0.0f, nameW = 0.0f, nameH = 0.0f;
    unsigned ink = 0;
    unsigned led = 0; // the LED's colour (0xRRGGBB); an amp's, for a file that names no channel
    // Dots round each knob, lit up to its value (owner, 2026-12-22: every knob's) in the LED's colour, an amp's in
    // `accent`: the radius they sit at round the first knob (others by their radius to its), a fraction of the image's
    // width; 0 for none.
    float dots = 0.0f;
    unsigned accent = 0; // an amp: the colour it lights in; 0 on a pedal. kChannelLit: all of it in its channel LED's
};

// An `accent`: an amp whose whole face glows in the channel's colour, not just its LED (owner, 2026-12-23: the built-in models'
// Honeycomb, "red highlight color for red channel and green for green"); its "-lights" are white
inline constexpr unsigned kChannelLit = 0xffffff;

// A rendered head's (or combo's, half stack's, pedal's) sprites, or nullptr for an image without them
const AmpSprites* ampSprites(const char* id);
const std::vector<AmpSprites>& allAmpSprites();

// Whether an image is a block type's own pedal (the rest are spares, which NAM pedal captures pick among)
bool isTypePedalImage(const char* id);

// The pedal (resources/pedals/, "apedal-<n>"; tools/blender/decal_pedals.py; owner, 2026-12-22) a block type
// shows, or nullptr for a type without one
const char* alienTypePedal(const char* typeId);

} // namespace lunarrig
