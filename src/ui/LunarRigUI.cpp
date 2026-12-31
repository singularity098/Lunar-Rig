// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#include "DistrhoUI.hpp"
#include <memory>
#include "src/nanovg/nanovg.h" // DPF's NanoVG class has no fallback-font call

#include "BlockGlyphs.hpp"
#include "BackgroundImage.hpp"
#include "LogoImage.hpp"
#include "LunarMagma.hpp"
#include "BlockImages.hpp"
#include "RasterImage.hpp"
#include "WebpImage.hpp"
#include "FileLooks.hpp"
#include "FontData.hpp"
#include "FolderPicker.hpp"
#include "HttpGet.hpp"
#include "BeatRing.hpp"
#include "LampMeter.hpp"
#include "PedalPaint.hpp"
#include "ItemGrid.hpp"
#include "OpenUrl.hpp"
#include "ParamHelp.hpp"
#include "LedFlare.hpp"
#include "AmpLight.hpp"
#include "PedalFaces.hpp"
#include "TextEdit.hpp"
#include "Tone3000Logos.hpp"
#include "Tone3000Platform.hpp"
#include "Vsync.hpp"
#include "engine/BlockRegistry.hpp"
#include "engine/blocks/RetuneBlock.hpp"
#include "engine/Params.hpp"
#include "engine/PhaseCheck.hpp"
#include "engine/TapTempo.hpp"
#include "engine/blocks/VolumeBlocks.hpp"
#include "engine/blocks/ChipSynthBlock.hpp"
#include "engine/blocks/CompressorBlock.hpp"
#include "engine/blocks/DelayBlock.hpp"
#include "engine/blocks/IrBlock.hpp"
#include "engine/blocks/LaserWhammyBlock.hpp"
#include "engine/blocks/NoteThreshold.hpp"
#include "engine/blocks/SamplerBlock.hpp"
#include "engine/blocks/HumEliminatorBlock.hpp"
#include "state/HumProfiles.hpp"
#include "state/SampleBrowser.hpp"
#include "engine/blocks/LooperBlock.hpp"
#include "engine/blocks/MoreSynthBlocks.hpp"
#include "engine/blocks/NamBlock.hpp"
#include "engine/blocks/InstrumentBlocks.hpp"
#include "engine/blocks/OrganBlock.hpp"
#include "engine/tuner/TunerDisplay.hpp"
#include "state/ChainExchange.hpp"
#include "state/ChainMigration.hpp"
#include "state/ChainState.hpp"
#include "state/Ink.hpp"
#include "state/Library.hpp"
#include "state/LibraryScanner.hpp"
#include "state/AudioFile.hpp"
#include "state/Paths.hpp"
#include "state/Preset.hpp"
#include "state/Settings.hpp"
#include "state/Tone3000.hpp"
#include "state/UndoStack.hpp"
#include "state/UpdateCheck.hpp"
#include "state/UserImages.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <utility>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstring>
#include <filesystem>
#include <map>
#include <mutex>
#include <set>
#include <optional>
#include <thread>
#include <tuple>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

START_NAMESPACE_DISTRHO

using namespace lunarrig;

namespace {

// Theme tokens. Very dark: the owner's dark background image, and every box translucent black over it with a hairline
// grey outline (surface()).
namespace theme {
// How dark the window is (Settings::themeBase, ink::Base; owner, 2026-12-28). What's below is Darker, as the window always
// was; for the others applyLook() sets it from the theme's ink::Look: tinted charcoal, and pale.
ink::Base base = ink::Base::Darker;
// the pale bases, with dark text: Light and Lighter
bool isLight(ink::Base of) { return of == ink::Base::Light || of == ink::Base::Lighter; }
bool isLight() { return isLight(base); }
// the bases whose amps and cabinets have their covering repainted, and whose gear throws a shadow: from Normal up
bool isPainted(ink::Base of) { return of == ink::Base::Normal || isLight(of); }
const Color background(0x00, 0x00, 0x00);
// Everything in the window is translucent black over the background image (the owner's choice, 2026-10-29: 50%, after
// 90% let next to nothing of the dark background through)
Color panelFill(0x00, 0x00, 0x00, 0.5f);  // bars, panels, tiles, the tuner and the metronome
Color buttonFill = panelFill;
Color itemFill(0x00, 0x00, 0x00, 0.55f);  // items listed in dialogs, a little darker
Color wellFill(0x00, 0x00, 0x00, 0.35f);  // the looper's timeline
// Popups over the chain stay nearly opaque so they read clearly (owner, 2026-10-29: 95%, no blur; a blur of what's
// behind them was tried and dropped): tooltips, dropdown and right-click menus, Add Block and Settings, the other
// dialogs (Save Preset, Manage Presets, Images, Cab Image) and the toast. The rule: what the window shows in its base
// state is 50%; everything that appears over it is popupFill.
Color popupFill(0x00, 0x00, 0x00, 0.95f);
Color popupItemFill(0x00, 0x00, 0x00, 0.97f); // the blocks in Add Block
Color tile(0x16, 0x16, 0x1a);       // small grey fills (hover in lists, meter boxes)
Color tileHover(0x1d, 0x1d, 0x22);
Color inset(0x05, 0x05, 0x06);
Color overlay(0, 0, 0, 0.7f);
Color border(255, 255, 255, 0.10f);
Color text(0xe6, 0xe6, 0xea);
Color textDim(0x8a, 0x8a, 0x94);
Color textFaint(0x5c, 0x5c, 0x64); // the category under each tile
Color good(0x4c, 0xc9, 0x7a);
Color warn(0xf0, 0xc0, 0x40);
Color bad(0xe5, 0x48, 0x4d);
// the meters' lamps from -12 dB up, in every theme (owner, 2026-12-28); the clip light is `bad`
Color meterHot(0xff, 0x94, 0x40);
Color meterHotter(0xff, 0x6a, 0x2c);
// The theme's colours (Settings::theme, ink::themes(); set by applySettings()): the plain highlight, and the text
Color accent(0xff, 0xff, 0xff);
// The knobs' caps, top to bottom
Color capTop(0x12, 0x12, 0x14), capBottom(0x05, 0x05, 0x06);
// Hairlines, unlit lamps and dividers: white at `alpha` in Darker, the look's line colour in Dark and Light, where it
// takes more of it to show
Color lineColor(1.0f, 1.0f, 1.0f);
float lineGain = 1.0f;
Color hair(float alpha) { return lineColor.withAlpha(std::min(1.0f, alpha * lineGain)); }
// What's printed on the pedals' faces where they're repainted light (PedalPaint.hpp)
const Color whiteInk(0x22, 0x23, 0x28);
const Color faceLabel(255, 255, 255, 0.55f); // knob names on pedal images
const Color led(0xff, 0x2a, 0x1c);            // the drawn pedals' and amps' LEDs, lit
const Color neonBody(0x0a, 0x0a, 0x0d);
const Color amp(0xd8, 0x30, 0x24);
const Color cab(0x7e, 0x86, 0x96);
const Color pedalDelay(0x2f, 0x9e, 0x91);
const Color pedalReverb(0x4c, 0x7c, 0xe0);
const Color pedalDynamics(0xd0, 0x82, 0x2e);
const Color pedalDrive(0xc8, 0x44, 0x3c);
const Color pedalModulation(0x8e, 0x5c, 0xd0);
const Color pedalEq(0x9a, 0xa0, 0xa8);
const Color pedalPitch(0xd0, 0xb0, 0x40);
const Color pedalSynth(0xd0, 0x4c, 0x9c);
const Color pedalFilter(0x5c, 0xa0, 0x3a);
const Color pedalDi(0x40, 0xb4, 0xc8);
const Color pedalOther(0x70, 0x70, 0x7a);
} // namespace theme

// A pedal's LED: lit while the block is on, dark while it's bypassed; None where there's no block (Add Block)
enum class Led { None, Off, On };

// Kinds of box, for surface(): each has its own outline brightness
enum class Surface { Bar, Panel, Tile, Button, Dialog, Inset, Item, Popup, PopupItem };

constexpr float kTopBarHeight = 72.0f; // room for the big logo (owner, 2026-10-29; was 60 with the text logo, then 80
                                       // until the logo shrank 10%, 2026-10-31)
constexpr float kFontScale = 1.69f; // text is drawn this much larger than layout sizes (see fontSize())
constexpr float kBottomBarHeight = 60.0f; // one row, names beside the knobs (owner, 2026-10-31: idea A; was 132)
constexpr float kTileSize = 120.0f;
constexpr float kSplitTileSize = 88.0f; // tiles are smaller with a split, to fit two rows (was 100 until the owner
                                        // asked for more room for the block panel, 2026-12-11)
constexpr float kShortSplitTileSize = 78.0f; // and smaller still in a window under kShortWindow high
constexpr float kShortWindow = 680.0f;
constexpr float kTileGap = 16.0f;
constexpr float kSplitRowGap = 10.0f;
constexpr float kForkWidth = 28.0f;
constexpr float kMergeWidth = 64.0f;
constexpr float kChainTop = kTopBarHeight + 24.0f;
constexpr float kKnobRadius = 22.0f;
// Block panel: one cell per control, right-justified next to the block image
constexpr float kCellWidth = 96.0f;
constexpr float kCellHeight = 128.0f;
constexpr float kCompactCellHeight = 104.0f; // rows this tight when that makes room for two
constexpr float kMinControlScale = 0.8f;     // and the controls this much smaller at most, for two rows and the image
constexpr float kPanelMargin = 16.0f;
constexpr float kListBarWidth = 14.0f; // a dialog list's scroll bar, at its right edge
constexpr uint kDoubleClickMs = 350;
// Touch mode (Settings::touchMode): a press held this long without moving acts as a right-click; a finger that moves
// further than kTouchMoveSlop starts a drag; taps reach a control up to kTouchHitSlop outside it
constexpr auto kLongPress = std::chrono::milliseconds(550);
constexpr auto kLongPressRing = std::chrono::milliseconds(150); // the ring under the finger shows from here
constexpr float kTouchMoveSlop = 10.0f;
constexpr float kTouchHitSlop = 10.0f;

// The Lookahead button of the pitch-following blocks opens a menu of these (ms; 0 = off)
constexpr double kLookaheads[] = { 0.0, 5.0, 10.0, 15.0, 20.0, 30.0 };

std::string lookaheadText(double ms)
{
    return ms > 0.0 ? std::to_string(static_cast<int>(std::lround(ms))) + " ms" : std::string("Off");
}

// Which of kLookaheads a lookahead in ms is (the nearest)
int lookaheadIndex(double ms)
{
    int best = 0;
    for (size_t i = 1; i < std::size(kLookaheads); ++i)
        if (std::fabs(kLookaheads[i] - ms) < std::fabs(kLookaheads[best] - ms))
            best = static_cast<int>(i);
    return best;
}

constexpr const char* kLookaheadHelp =
    "Lets the pedal hear your notes a few milliseconds before it plays them, so it can find each note's pitch "
    "before the note starts: notes start on time, without wrong notes from the pick's attack. The whole plugin's "
    "sound is delayed by that much; your DAW makes up for it on playback and recording, but you hear the delay "
    "while you play (10 ms is like standing 3.4 m from your amp). Click to pick Off, 5, 10, 15, 20 or "
    "30 ms. Off adds no delay.";
constexpr const char* kA2SizeHelp =
    "For A2 models, which come in two sizes in one file. Full is the whole model: the most accurate sound, and "
    "the most CPU. Lite is a slimmed-down version of it that sounds nearly the same for a fraction of the CPU; use "
    "it when you run several amps, a split or a slow computer. Click to switch. Other models ignore it. The size "
    "new blocks start with is in Settings.";
constexpr const char* kTrackingHelp =
    "How this pedal hears your notes. Poly (the default) hears single notes and every note of a chord: the synths give "
    "each note its own voice (up to six), and the other pedals follow a chord's root (Hard Tune tunes the whole chord at "
    "once). A chord's notes can take a moment longer to be found than a single note. Mono plays one note at a time, "
    "and chords confuse it: try it for a lead line while other strings ring, or to save some CPU. "
    "Click to switch.";
constexpr float kTunerInTuneCents = 2.0f;

// How long the audio engine gets to start a changed chain before the UI reports blocks that aren't running
constexpr auto kStatusGrace = std::chrono::milliseconds(2500);
constexpr auto kHeartbeatTimeout = std::chrono::seconds(3); // the heartbeat steps every half second

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

enum class Hit {
    Knob,         // index = host parameter
    Toggle,       // index = host parameter (0/1 parameters)
    Momentary,    // index = host parameter: 1 while the mouse is held, then 0
    Tile,         // index = position in the chain
    TileBypass,
    TileRemove,
    CabWarning,   // index = position in the chain (a NAM block with no cab after it, or with two)
    Latency,      // the top bar's latency readout (only its hover help)
    NoLoudness,   // index = position in the chain (a NAM model Normalize can't level: its file gives no loudness)
    PhaseFix,     // the merge panel's out-of-phase warning: click to flip the Invert switch it names
    AddBlock,     // index = Section
    Split,        // add an empty split; index = position in the chain
    Insert,       // add a block at a gap; index = drop point in the layout
    ChainScroll,  // the chain's scroll bar
    ListScroll,   // a dialog list's scroll bar
    Merge,        // select the merge
    MergeRemove,  // remove the split
    SetValue,     // index = host parameter, set to `value` (real units)
    Step,         // index = host parameter, add `value` (real units), clamped
    Slider,       // index = host parameter; horizontal drag over the rect
    MetroPanel,   // open/close the metronome panel
    PedalPopup,   // index = global pedal (GlobalPedal): open its popup
    PedalPower,   // index = global pedal: turn it on or off
    LooperPanel,  // open/close the looper page
    LooperSave,   // a menu of the formats to save the loop in
    LooperNumber, // index = host parameter: one of the looper page's numbers; drag it, or click it to type
    LooperOptions, // the popup with the looper's Click, Latency and Tap
    LooperSeek,   // the looper's timeline: a click sets where Play starts the loop; a right-click puts it back
    LooperDeletePass, // index = the pass's lane: delete it (a second click confirms)
    MetroAccent,  // index = beat: cycle accent / normal / soft / mute
    MetroNoteValue, // the menu of note values a beat can be
    MetroGrouping, // the menu of beat groupings
    MetroSubdivision, // the menu of subdivisions
    MetroResetAccents,
    Tap,          // tap tempo
    FaceSwitch,   // a pedal image's footswitch; index = position in the chain: turn the block on or off
    FaceSlider,   // a slider on a pedal's image: index = host parameter; the rect is its track and `value` how far the
                  // cap's centre stops short of the rect's top and bottom; drag up or down
    A2Size,       // index = position in the chain
    Lookahead,    // index = position in the chain: a menu of the lookaheads
    Tracking,     // index = position in the chain: toggles the "poly" config (Mono or Poly)
    Choice,       // index = host parameter; click opens a menu of the choices
    // the up/down arrows beside a dropdown (owner, 2026-12-11): `value` -1 for the item above in its menu, +1 below
    ChoiceStep,   // index = host parameter (a Choice)
    LookaheadStep, // index = position in the chain (the Lookahead button's menu)
    InClip,
    OutClip,
    DialogBackdrop,
    DialogPanel,
    DialogClose,
    DialogOk,       // Add Block's OK: keeps the block being previewed
    DialogCategory, // index = Category
    DialogItem,     // index = position in the current category's item list
    ListRow,        // index = row in fRows (the library list or the search results)
    ListStar,       // index = row in fRows
    LibraryFavorites,
    LibraryBrowse,
    LibraryUp,      // the library list: up a folder
    LibraryHome,    // the library list: straight back to the library folder (the NAM or IR root)
    LibraryRescan,  // the library list: look for new, changed and removed files (Settings' Rescan too)
    LibraryCrumb,   // the library list's path: index = how many folders below the library root to go to
    TextField,      // index = Field
    FieldClear,     // index = Field: empty it
    OpenSettings,
    SettingsChoose, // index = Field (the folder field it fills)
    SettingsA2,     // index = 1 for Lite
    SettingsNormalize,
    SettingsLevel,  // index: 0/1 the NAM level down/up, 2/3 the IR level down/up
    SettingsParallel,
    SettingsTheme,  // index = position in ink::themes()
    SettingsBase,   // index = ink::Base
    SettingsInstrument, // index = position in instruments()
    SettingsTuning, // opens the menu of the instrument's tunings
    SettingsString, // index = 2 x string (0 the lowest), + 1 to tune it up
    SettingsUpdates, // the update check on/off
    SettingsCheckNow, // checks for a newer build at once (owner, 2026-12-24)
    SettingsChannel, // the update check's channel: index 0 releases, 1 dev builds
    SettingsTouch,  // touch mode on/off
    OpenAbout,      // the About dialog, from Settings
    SettingsEmbed,  // exported presets embed their files on/off (owner, 2026-12-11: was in the preset menu)
    UpdateOpen,     // the update banner: open the release page
    UpdateDismiss,  // the update banner's ×: hide it for this version
    PresetMenu,
    PresetStep,     // the arrows beside the preset's name: value = -1 (the one before in its folder) or 1 (after)
    PresetAction,   // the preset menu's row of icons: index = position in kPresetActions
    Undo,
    Redo,
    MenuItem,       // index = position in fMenu
    MenuFolder,     // index = position in fMenu: a preset folder (hovering opens its submenu; a click does too)
    Locate,         // index = position in the chain
    UseLibraryMatch, // index = position in the chain
    SaveFolder,     // Save Preset dialog: index = folder in fPresetFolders, -1 for the top level
    SaveConfirm,
    PresetPlace,    // Presets dialog: index = folder in fPresetPlaces: show it, or move the preset there (fPresetMoving)
    PresetRow,      // index = row in fPresetRows: pick it (twice: load it), or drag it to a folder
    PresetLoad,     // these act on the picked preset (fPresetPick)
    PresetMove,     // the next folder clicked is where it goes
    PresetDefault,  // make it the default (again: no default)
    PresetDelete,   // the first click asks, the second deletes
    PresetRename,   // edit its name in place
    PresetProgram,  // learn the Program Change that loads it (again: none)
    PresetNewFolder, // type a new folder's name
    PresetDeleteFolder, // remove the folder shown, which is empty
    BlockImage,     // the block panel's Image button: index = position in the chain
    SetDefaults,    // the block panel's Set as Default: index = position in the chain
    SamplerFile,    // the Sampler's Sample… button: index = position in the chain; opens the sample browser
    SamplerStep,    // the arrows beside it: index = position in the chain, `value` -1 the sample before, +1 after
    SampleRow,      // sample browser: index = item in fSampleItems (a folder or archive opens, a sample is picked)
    SampleUp,       // sample browser: up a level
    SampleBuiltin,  // sample browser: the sounds that come with the plugin
    SampleOpenFile, // sample browser: a sample file, zip or .xpn anywhere (system dialog)
    SampleOpenFolder, // sample browser: a folder anywhere (system folder picker)
    HumProfile,     // the Hum Eliminator's Profile… button: index = position in the chain; opens Hum Profiles
    HumProfileStep, // the arrows beside it: index = position in the chain, `value` -1 the profile before, +1 after
    HumProfileRow,  // Hum Profiles: index = profile in fHumProfiles, loaded into the block
    HumProfileDelete, // index = profile in fHumProfiles: the first click asks, the second deletes
    HumProfileStack,  // index = profile in fHumProfiles: what the block has learned stacked onto it (another hum)
    HumProfileDefault, // index = profile in fHumProfiles: taken whenever the pedal is switched on (again: none is)
    HumProfileSave, // Hum Profiles: saves what the block has learnt under the typed name
    ClearDefaults,  // ... and Clear Default: index = position in the chain
    ImageChoose,    // Images dialog: index = image in fImageList, -1 for the stock image
    ImageDelete,    // index = image in fImageList: the first click asks, the second deletes
    ImageAdd,       // add an image file to the library and use it
    SidecarChoose,  // Images / Cab Image dialog: show the sidecar image next to the block's file
    SidecarAdd,     // write an image file next to the block's NAM model or IR as its sidecar, and show it
    // TONE3000 (src/state/Tone3000.hpp; owner, 2026-12-07)
    T3kOpen,        // Add Block: the TONE3000 entry under the categories
    T3kContinue,    // the page before signing in: Continue (signs in through the Select flow)
    T3kCancel,      // waiting for the browser: stop waiting
    T3kOpenPage,    // waiting for the browser: open its page again
    T3kTab,         // index = t3k::List
    T3kBrowse,      // Browse TONE3000: the Select flow, for fT3kFormat
    T3kFormat,      // index 0: NAM, 1: IR (what Browse TONE3000 looks for)
    T3kTone,        // index = the tone in the shown list
    T3kMore,        // the list's next page
    T3kRetry,       // the list or tone again, after it failed
    T3kBack,        // a tone's details: back to the list
    T3kArch,        // a tone's details: index = its architecture (architecturesOf())
    T3kModel,       // a tone's details: index = the model, to download and hear
    T3kLink,        // index = fT3kLinks: a TONE3000 page, opened in the browser
    T3kBlock,       // index = position in the chain: the tone a block came from, in Add Block (to replace it)
    T3kGet,         // index = position in the chain: get a TONE3000 block's missing model again
    T3kSignIn,      // Settings: sign in to TONE3000
    T3kSignOut,     // Settings: sign out
    SettingsTone3000, // Settings: TONE3000 on or off
    CabImage,       // an IR block's cab image (block panel): index = position in the chain; opens the Cab Image dialog
    Treadle,        // a treadle's board (block panel): index = position in the chain, value = the host parameter it
                    // moves; drag up or down to rock it, click a rocker's toe to turn it on or off
    CabSection,     // Cab Image dialog: index = section (a size in cabSizes()): show or hide its images
    CabChoose,      // Cab Image dialog: index = image in builtinCabIds(), -1 for the default
    OpenTour,       // Settings: the tour again
    TourStep,       // the tour: index = the step to show (kTourSteps: done)
    AmpColourPick,  // Amp Image dialog: the colour its face lights in: -2 automatic, -1 its own, else one of kAmpColours
};

// Whether a hit area's index is a position in the chain (or a gap in it)
constexpr bool pointsAtChain(Hit kind)
{
    switch (kind)
    {
    case Hit::Tile: case Hit::TileBypass: case Hit::TileRemove: case Hit::CabWarning: case Hit::NoLoudness:
    case Hit::Split: case Hit::Insert: case Hit::FaceSwitch: case Hit::Treadle:
    case Hit::A2Size: case Hit::Lookahead: case Hit::LookaheadStep: case Hit::Tracking:
    case Hit::Locate: case Hit::UseLibraryMatch: case Hit::BlockImage: case Hit::CabImage:
    case Hit::SetDefaults: case Hit::ClearDefaults: case Hit::SamplerFile: case Hit::SamplerStep:
    case Hit::HumProfile: case Hit::HumProfileStep: case Hit::T3kBlock: case Hit::T3kGet:
        return true;
    default:
        return false;
    }
}

// What a context or preset menu item does
enum class MenuAction {
    None, // separator / label
    MidiLearn,
    MidiClear,
    ResetParam,
    ToggleBypass,
    RemoveBlock,
    ReplaceBlock,
    CopyBlock,
    PasteBlock,   // after fMenuTile, or at the end of fAddSection if it's -1
    PresetNew,
    PresetBrowse, // the preset folder's list
    PresetOpen,   // a preset file anywhere (system dialog)
    PresetSave,
    PresetSaveAs,
    PresetExport, // a copy anywhere, with its files (system dialog)
    PresetLoad,   // arg = index in fMenuPresets (the preset folder's presets)
    SetChoice,    // arg = the choice (steps from the spec's min) for fMenuParam
    SetLook,      // arg = the base the block fMenuTile's picture is shown in, -1 to follow the window's
    SetLookahead, // arg = index in kLookaheads, for the block fMenuTile
    SetNoteValue, // arg = index in kNoteValues
    SetGrouping,  // arg = index in allGroupings()
    SetSubdivision, // arg = MetroSubdivision
    CabImage,     // the Cab Image dialog for the IR block fMenuTile
    SaveLoop,     // arg 0 WAV, 1 FLAC
    SetTuning,    // arg = index in the instrument's tunings
};

// The block copied with the right-click menu's Copy: its type, settings, values, bypass and image (not its MIDI
// mappings). Shared by the instances in the host's process, so a block can be pasted into another one.
std::optional<BlockState> gBlockClipboard;

// The preset menu's row of icons (owner, 2026-12-25), left to right, and their help (shown in touch mode)
struct PresetActionInfo {
    MenuAction action;
    const char* name;
    const char* help;
};
constexpr PresetActionInfo kPresetActions[] = {
    { MenuAction::PresetNew, "New", "Starts an empty chain." },
    { MenuAction::PresetSave, "Save", "Saves your changes to this preset. One of the Defaults is saved as a new preset." },
    { MenuAction::PresetSaveAs, "Save As…", "Saves the sound as a new preset, under a name and in a folder you pick." },
    { MenuAction::PresetOpen, "Open File…", "Opens a preset file from anywhere on your computer." },
    { MenuAction::PresetExport, "Export…", "Saves a copy of the preset anywhere on your computer, to share or keep." },
    { MenuAction::PresetBrowse, "Manage Presets…",
      "Rename or delete presets, pick the one new instances start with, or give one a footswitch." },
};

struct MenuEntry {
    std::string label;
    MenuAction action;
    int arg = 0;
    bool current = false; // the open preset
    bool divider = false; // a line above it
    // Submenus (the preset folders): the folder an entry is listed in ("" for the menu itself), and for a folder the
    // path its own entries name as their parent. A folder opens its submenu when hovered.
    std::string parent;
    std::string submenu;
    int notes = -1; // a subdivision (MetroSubdivision) drawn before the label, as it's written
};

// Editable text fields
// What Manage Presets calls the preset folder itself
constexpr const char* kPresetTopLevel = "Top level";

// A folder in the Presets dialog's left pane: one of the built-in presets' or one in the preset folder ("" the top)
struct PresetPlace {
    bool builtin = false;
    std::string folder;
    bool operator==(const PresetPlace&) const = default;
};

enum Field {
    kFieldSearch,
    kFieldNamDir,
    kFieldIrDir,
    kFieldPresetName,   // Save Preset dialog
    kFieldPresetFolder,
    kFieldPresetRename, // Manage Presets: the name of the preset being renamed
    kFieldPresetSearch, // Manage Presets
    kFieldPresetNewFolder, // Manage Presets: the folder being made
    kFieldHumProfileName, // Hum Profiles: the name to save the block's profile under
    // the looper page's numbers (owner, 2026-11-01: typed as well as stepped)
    kFieldLooperBpm,
    kFieldLooperBeats,
    kFieldLooperBars,
    kFieldLooperCountIn,
    kFieldLooperPasses,
    kFieldCount
};

// How far a looper number is dragged for one step, in pixels: its tempo has far more of them
constexpr float looperNumberTravel(uint32_t index)
{
    return index == looperParam(kLooperParamBpm) ? 3.0f : 12.0f;
}

// The looper control a looper number field edits (a LooperParam), or -1
constexpr int looperFieldParam(int field)
{
    switch (field)
    {
    case kFieldLooperBpm:     return kLooperParamBpm;
    case kFieldLooperBeats:   return kLooperParamBeats;
    case kFieldLooperBars:    return kLooperParamMeasures;
    case kFieldLooperCountIn: return kLooperParamCountIn;
    case kFieldLooperPasses:  return kLooperParamLoops;
    default:                  return -1;
    }
}

// Which built-in photos the Cab Image dialog picks from: cabs (IR blocks), generic pedals (NAM pedal captures), amp
// heads (NAM amps)
enum class PhotoKind { Cab, Pedal, Amp };

enum class Dialog { None, AddBlock, Settings, Menu, SavePreset, Presets, Images, CabImages, Samples, HumProfiles, Pedal, Looper, About, Tour };

// What a file picked in the file browser is for
enum class BrowseTarget { AddBlock, NamDir, IrDir, OpenPreset, ExportPreset, Locate, AddImage, AddSidecar, SaveLoop,
                          SampleSource, SampleFolder };

// The tour (owner, 2026-12-26): its steps. The folders come first, so nobody skips past them unseen.
enum TourStep { kTourFolders, kTourPresets, kTourChain, kTourTools, kTourPedals, kTourSteps };

// The folders a library list showed before and after the current one (back and forward)
struct LibraryHistory {
    std::vector<std::string> back, forward;
};
constexpr size_t kMaxLibraryHistory = 100;

struct HitArea {
    Rect rect;
    Hit kind;
    int index;
    float value = 0.0f;
};

// Where a dragged block can land: position `position` of `section`; `x` is where the block's tile would start
struct DropPoint {
    Section section;
    int position;
    float x;
    int row;
};

// Positions of everything in the chain view, worked out before drawing and kept for drag and drop.
// With a split, branch A and everything outside the split are on row 0, branch B on row 1.
struct ChainLayout {
    float tile = kTileSize;
    float rowY[2] {};
    float height = kTileSize;
    std::vector<Rect> tiles;          // per block index
    Rect add[4];                      // "+" per Section; w == 0 if there's none
    Rect merge;                       // merge tile (split)
    float forkX = 0.0f;               // where the chain splits
    std::vector<Rect> wires[2];       // items on each row in order, joined by signal-flow lines
    std::vector<DropPoint> drops;
};

constexpr int kNoteValues[4] = { 2, 4, 8, 16 };
constexpr int kSubdivisions = static_cast<int>(MetroSubdivision::Count);
constexpr const char* kSubdivisionNames[kSubdivisions] = { "Quarter", "Eighths", "Triplets", "16ths", "Quintuplets",
    "Sextuplets", "Swing", "Dotted", "8 + 16 16", "16 16 + 8", "16 8 16" };

// Beat groupings, as in Fretbored. A grouping is stored as a bit mask of the beats that start a group.
std::vector<int> groupsFromMask(int beats, uint32_t mask)
{
    std::vector<int> groups;
    for (int i = 0; i < beats; ++i)
    {
        if (i == 0 || (mask >> i) & 1u)
            groups.push_back(0);
        ++groups.back();
    }
    return groups;
}

uint32_t maskFromGroups(const std::vector<int>& groups)
{
    uint32_t mask = 0;
    int beat = 0;
    for (const int g : groups)
    {
        mask |= 1u << beat;
        beat += g;
    }
    return mask;
}

// Fretbored's default: groups of 3, ending in 2+2 or 2 (7/8 is 2+2+3, 5/8 is 3+2); none below 5 beats or for
// quarter and half notes
std::vector<int> defaultGroups(int beats, int noteValue)
{
    if (noteValue < 8 || beats < 5)
        return {};
    if (beats % 3 == 0)
        return std::vector<int>(beats / 3, 3);
    if (beats == 5)
        return { 3, 2 };
    if (beats == 7)
        return { 2, 2, 3 };
    std::vector<int> groups;
    int left = beats;
    while (left > 4)
    {
        groups.push_back(3);
        left -= 3;
    }
    if (left == 4)
    {
        groups.push_back(2);
        groups.push_back(2);
    }
    else if (left > 0)
    {
        groups.push_back(left);
    }
    return groups;
}

// Every way to split `beats` into groups of 2 and 3, for the Grouping button to cycle through
void groupings(int beats, std::vector<int>& current, std::vector<std::vector<int>>& out)
{
    if (beats == 0)
    {
        out.push_back(current);
        return;
    }
    for (const int g : { 2, 3 })
    {
        if (g <= beats)
        {
            current.push_back(g);
            groupings(beats - g, current, out);
            current.pop_back();
        }
    }
}

std::string groupingText(const std::vector<int>& groups)
{
    std::string text;
    for (const int g : groups)
        text += (text.empty() ? "" : "+") + std::to_string(g);
    return text.empty() ? "None" : text;
}

const char* tempoMarking(double bpm)
{
    static const std::pair<double, const char*> marks[] = { { 40, "Grave" }, { 60, "Largo" }, { 66, "Larghetto" },
        { 76, "Adagio" }, { 108, "Andante" }, { 120, "Moderato" }, { 156, "Allegro" }, { 176, "Vivace" },
        { 200, "Presto" } };
    for (const auto& [limit, name] : marks)
    {
        if (bpm < limit)
            return name;
    }
    return "Prestissimo";
}

const char* const kNoteNames[12] = { "C", "C♯", "D", "D♯", "E", "F", "F♯", "G", "G♯", "A", "A♯", "B" };

std::string fileStem(const std::string& path)
{
    return pathToUtf8(pathFromUtf8(path).stem());
}

std::string lowerCase(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
    return text;
}

// Whether every space-separated word of `query` appears in `text` (case-insensitive)
bool matchesWords(const std::string& text, const std::string& query)
{
    const std::string haystack = lowerCase(text);
    size_t pos = 0;
    const std::string q = lowerCase(query);
    while (pos < q.size())
    {
        const size_t end = q.find(' ', pos);
        const std::string word = q.substr(pos, end == std::string::npos ? std::string::npos : end - pos);
        if (!word.empty() && haystack.find(word) == std::string::npos)
            return false;
        if (end == std::string::npos)
            break;
        pos = end + 1;
    }
    return true;
}

// A library folder (its path below the library's) as it's shown: "Defaults" for the built-in models' one
std::string libraryFolderName(const std::string& folder)
{
    return folder == kBuiltinFolder ? std::string(kDefaultsTitle) : folder;
}

bool matchesSearch(const LibraryEntry& entry, const std::string& query)
{
    return matchesWords(entry.name + " " + libraryFolderName(entry.folder) + " " + entry.info + " " +
                            namGearName(namGear(entry.gearType, entry.path)) + " " + entry.arch,
                        query);
}

bool matchesSearch(const BlockDescriptor& type, const std::string& query)
{
    return matchesWords(std::string(type.displayName) + " " + categoryName(type.category)
                            + (type.alsoFoundBy != nullptr ? std::string(" ") + type.alsoFoundBy : ""),
                        query);
}

// Appends a Unicode code point as UTF-8
void appendUtf8(std::string& text, uint32_t c)
{
    if (c < 0x80)
    {
        text += static_cast<char>(c);
    }
    else if (c < 0x800)
    {
        text += static_cast<char>(0xc0 | (c >> 6));
        text += static_cast<char>(0x80 | (c & 0x3f));
    }
    else if (c < 0x10000)
    {
        text += static_cast<char>(0xe0 | (c >> 12));
        text += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        text += static_cast<char>(0x80 | (c & 0x3f));
    }
    else if (c < 0x110000)
    {
        text += static_cast<char>(0xf0 | (c >> 18));
        text += static_cast<char>(0x80 | ((c >> 12) & 0x3f));
        text += static_cast<char>(0x80 | ((c >> 6) & 0x3f));
        text += static_cast<char>(0x80 | (c & 0x3f));
    }
}

// Removes the last UTF-8 character
void popUtf8(std::string& text)
{
    while (!text.empty())
    {
        const auto c = static_cast<unsigned char>(text.back());
        text.pop_back();
        if ((c & 0xc0) != 0x80)
            break;
    }
}

int64_t fileTime(const std::filesystem::path& path)
{
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    return ec ? 0 : static_cast<int64_t>(time.time_since_epoch().count());
}

// The block type for a file the user picked, by extension: .nam -> NAM model, .wav -> IR
const BlockDescriptor* blockTypeForFile(const char* filename)
{
    const size_t len = std::strlen(filename);
    if (len < 4)
        return nullptr;
    std::string ext(filename + len - 4);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return std::tolower(c); });
    if (ext == ".nam")
        return &kNamBlockDescriptor;
    if (ext == ".wav")
        return &kIrBlockDescriptor;
    return nullptr;
}

// One row of the Add Block dialog's list (a library folder, or the search results): a category heading, a built-in
// block type, or a library file (`type` is then the NAM or IR block)
struct AddRow {
    const char* heading = nullptr;
    const BlockDescriptor* type = nullptr;
    const LibraryEntry* entry = nullptr;
    std::string folder;      // a subfolder to open (its path relative to the library root), when not empty
    size_t files = 0;        // a subfolder: how many files it holds, all the way down
    bool showFolder = true;  // a file: show the folder it's in (not while browsing that folder)
    bool divider = false;    // a line below it: the pinned Defaults folder, apart from the user's own
};

// One built-in block type in the Add Block dialog. (NAM and IR show the library instead.)
struct AddItem {
    std::string label;
    const BlockDescriptor* type;
};

bool isLibraryCategory(Category category)
{
    return category == Category::Nam || category == Category::Ir;
}

std::vector<AddItem> addItems(Category category)
{
    std::vector<AddItem> items;
    if (isLibraryCategory(category))
        return items;
    for (const BlockDescriptor* type : BlockRegistry::builtin().types())
    {
        // the Looper block is retired (owner, 2026-11-01: the looper is global, in the top bar); the type stays only
        // so chains saved with one still build; the Hum Eliminator and Retune are global pedals in the bottom bar
        // (owner, 2026-12-21), never in the chain
        if (type->category == category && type != &kLooperBlockDescriptor && globalPedalOf(type) < 0)
            items.push_back({ type->displayName, type });
    }
    std::stable_partition(items.begin(), items.end(), [](const AddItem& item) { return !item.type->sampled; });
    return items;
}

// ... in two sections, where there are both kinds: synths, then instruments made from recordings (owner, 2026-12-25)
std::vector<std::pair<const char*, int>> addSections(const std::vector<AddItem>& items)
{
    const auto sampled = static_cast<int>(std::count_if(items.begin(), items.end(), [](const AddItem& item) { return item.type->sampled; }));
    const int count = static_cast<int>(items.size());
    if (sampled == 0 || sampled == count)
        return { { nullptr, count } };
    return { { "Synthetic", count - sampled }, { "Sampled", sampled } };
}

} // namespace

// The split branches' phase check (engine/PhaseCheck.hpp), on a thread of its own so the UI never waits for it: one
// check at a time, started again later if one is running; joined when the UI goes away
class PhaseWorker {
public:
    ~PhaseWorker()
    {
        fCancel.store(true);
        if (fThread.joinable())
            fThread.join();
    }

    // Checks these branches, unless a check is still running (try again later: false)
    bool start(std::vector<PhaseBlock> a, std::vector<PhaseBlock> b, double alignMs, std::string key)
    {
        if (fBusy.load())
            return false;
        if (fThread.joinable())
            fThread.join();
        fBusy.store(true);
        fCancel.store(false);
        fThread = std::thread([this, a = std::move(a), b = std::move(b), alignMs, key = std::move(key)] {
            const PhaseResult result = compareBranchPolarity(a, b, alignMs, &fCancel);
            {
                const std::lock_guard<std::mutex> lock(fMutex);
                fResult = result;
                fResultKey = key;
                fFresh = true;
            }
            fBusy.store(false);
        });
        return true;
    }

    void cancel() { fCancel.store(true); }

    // A finished check's result and what it was for, once
    bool take(PhaseResult& result, std::string& key)
    {
        const std::lock_guard<std::mutex> lock(fMutex);
        if (!fFresh)
            return false;
        fFresh = false;
        result = fResult;
        key = fResultKey;
        return true;
    }

private:
    std::thread fThread;
    std::atomic<bool> fBusy { false }, fCancel { false };
    std::mutex fMutex;
    PhaseResult fResult;
    std::string fResultKey;
    bool fFresh = false;
};

class LunarRigUI : public UI
{
public:
    LunarRigUI()
        : UI(DISTRHO_UI_DEFAULT_WIDTH, DISTRHO_UI_DEFAULT_HEIGHT)
    {
        loadSharedResources();
        fUiFont = createFontFromMemory("jost", kUiFontLight, kUiFontLightSize, false);
        fUiFontSmall = createFontFromMemory("jost-regular", kUiFontRegular, kUiFontRegularSize, false);
        const FontId dejavu = nvgFindFont(getContext(), NANOVG_DEJAVU_SANS_TTF);
        for (FontId font : { fUiFont, fUiFontSmall })
        {
            if (font >= 0)
                nvgAddFallbackFontId(getContext(), font, dejavu); // ★, ▾
        }

        for (uint32_t i = 0; i < kParamCount; ++i)
        {
            if (!isSlotParam(i))
                fParams[i] = globalParamSpec(i).def;
        }

        fSettings = Settings::load();
        if (!fSettings.tourSeen)
            startTour(true);
        fDefaultPending = true;
        fSettingsTime = fileTime(Settings::defaultPath());
        applySettings();
        checkHumDefault();
        rescan();
        loadUpdateCache();

        const double scaleFactor = getScaleFactor();
        // below the layout's smallest size the whole UI shrinks to fit (uiScale()), down to kMinZoom
        setGeometryConstraints(static_cast<uint>(LUNAR_RIG_UI_MIN_WIDTH * kMinZoom * scaleFactor),
                               static_cast<uint>(LUNAR_RIG_UI_MIN_HEIGHT * kMinZoom * scaleFactor), false);
        if (d_isNotEqual(scaleFactor, 1.0))
            setSize(DISTRHO_UI_DEFAULT_WIDTH * scaleFactor, DISTRHO_UI_DEFAULT_HEIGHT * scaleFactor);
    }

    ~LunarRigUI() override
    {
        fFolderPicker.close(); // while the window can still answer the dialog's messages
    }

protected:
    // How small the UI may get: a fraction of its smallest layout (LUNAR_RIG_UI_MIN_WIDTH x LUNAR_RIG_UI_MIN_HEIGHT)
    static constexpr double kMinZoom = 0.4;

    // Logical pixels to window pixels: the host's scale factor, times a zoom below 1 while the window is smaller
    // than the smallest layout, so a small window (a small screen; owner, 2026-11-07) shows the whole UI shrunk
    // evenly instead of a cramped, clipped layout. fWidth and fHeight never go below the smallest layout.
    double uiScale() const
    {
        const double scaleFactor = getScaleFactor();
        const double fit = std::min({ 1.0, getWidth() / (LUNAR_RIG_UI_MIN_WIDTH * scaleFactor),
                                      getHeight() / (LUNAR_RIG_UI_MIN_HEIGHT * scaleFactor) });
        return scaleFactor * std::max(fit, kMinZoom);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // DSP -> UI

    void parameterChanged(const uint32_t index, const float value) override
    {
        if (index >= kParamCount)
            return;
        const float before = std::exchange(fParams[index], value);
        fHostTold[index] = true;
        if (index == kParamHumDefault && value != before)
            fHumDefaultTaken = value >= 1.0f;
        if (index == kParamLooperState || (index >= kParamLooperCellBase && index < kParamLooperCellEnd))
            looperOutput(index, value);
        if (index == kParamLooperExported)
            finishLoopSave(static_cast<uint32_t>(value + 0.5f));
        if (index == kParamLearntExported)
            finishHumProfileSave(static_cast<uint32_t>(value + 0.5f));
        // automation and MIDI change values in the host; presets and undo need them too
        if (isSlotParam(index))
            syncChainValue(index, value);
        if (index == kParamInstanceId && value >= 1.0f && static_cast<uint32_t>(value) != fInstanceId)
        {
            fInstanceId = static_cast<uint32_t>(value);
            // The host may not have sent us the chain (Reaper's LV2 doesn't): read the DSP's copy. Only when the
            // instance becomes known: some hosts (jalv) report output parameters over and over, and reloading would
            // throw away the undo history each time.
            // What was edited before the instance was known (the host wasn't processing audio yet) is newer than that
            // copy: it stays, with its undo history, and goes to the DSP again
            if (!fGotChainState)
            {
                if (fUndo.canUndo())
                    sendChain();
                else
                    loadExchangeChain();
            }
        }
        if (index == kParamMidiCcCount && fLearnParam >= 0 && value != fLearnCcCount)
            finishMidiLearn();
        else if (index == kParamMidiCcCount && fLearnParam < 0)
            forwardMidiCc();
        if (index == kParamMidiProgramCount)
            midiProgramReported(value);
        if (index == kParamPresetProgram)
            presetProgramReported(value);
        if (index == kParamTunerFrequency && value > 0.0f)
            fTunerDisplay.reading(value, tunerClock());
        if (index == kParamMetroBeatCount)
            fBeatAt = std::chrono::steady_clock::now();
        if (index == kParamInPeakL || index == kParamInPeakR || index == kParamOutPeakL || index == kParamOutPeakR)
            heldPeak(index).level(value, HeldPeak::Clock::now());
        if (index == kParamInClip && value >= 0.5f)
            fInClipLatched = true;
        if (index == kParamOutClip && value >= 0.5f)
            fOutClipLatched = true;
        if (index == kParamAudioHeartbeat)
        {
            if (value != before)
                fHeartbeatAt = std::chrono::steady_clock::now();
            return; // nothing to draw: uiIdle() redraws when it stops or starts again
        }
        // hosts repeat values that haven't changed, and the looper's waveform shows on its page only
        const bool looperCell = index >= kParamLooperCellBase && index < kParamLooperCellEnd;
        if (value != before && (!looperCell || fLooperPanel))
            repaint();
    }

#ifdef _WIN32
    // At most a frame every kMinFrameGap: nothing else holds them back without vsync (disableVsync()), and a fast mouse
    // asks for a thousand a second. One asked for sooner is drawn by the next uiIdle(), at most 16 ms later.
    void repaint() noexcept override
    {
        if (std::chrono::steady_clock::now() - fLastDrawn < kMinFrameGap)
            fRepaintLater = true;
        else
            UI::repaint();
    }
#endif

    void stateChanged(const char* const key, const char* const value) override
    {
        if (std::strcmp(key, "chain") != 0)
            return;
        if (std::optional<ChainState> chain = ChainState::fromJson(value))
        {
            // an empty state is a new instance's (it may still get the default preset); a saved chain is never empty
            fGotChainState = value[0] != '\0';
            fChain = std::move(*chain);
            takePedals();
            retireLoopersFromHost();
            retirePolyChipsFromHost();
            retireCaposFromHost();
            fMigratedSlots = migrateBlocks(fChain);
            fSavedChain = fChain; // the host's state: nothing to mark as modified, nothing to undo
            fUndo.clear();
            chainChanged();
            if (fSelected >= static_cast<int>(fChain.blocks.size()))
                fSelected = fChain.blocks.empty() ? -1 : 0;
            repaint();
        }
    }

    void uiFileBrowserSelected(const char* const filename) override
    {
        if (filename == nullptr)
            return;
        switch (fBrowseTarget)
        {
        case BrowseTarget::OpenPreset:
            openPreset(filename);
            return;
        case BrowseTarget::ExportPreset: {
            std::string path = filename;
            // the old extension stays if that's what was picked: the dialog asked about that very file
            if (!lowerCase(path).ends_with(Preset::kExtension) && !lowerCase(path).ends_with(Preset::kOldExtension))
                path += Preset::kExtension;
            exportPreset(path);
            return;
        }
        case BrowseTarget::Locate:
            locateFile(indexOf(fLocateBlock), filename);
            return;
        case BrowseTarget::SaveLoop:
            requestLoopSave(filename);
            return;
        case BrowseTarget::SampleSource:
            openSampleSource(filename);
            return;
        case BrowseTarget::SampleFolder:
            // without a system folder picker: the folder the file picked is in
            setSampleLocation(pathToUtf8(pathFromUtf8(filename).parent_path()));
            return;
        case BrowseTarget::AddImage:
            addImageFile(filename);
            return;
        case BrowseTarget::AddSidecar:
            addSidecarFile(filename);
            return;
        default:
            break;
        }
        if (fBrowseTarget == BrowseTarget::NamDir || fBrowseTarget == BrowseTarget::IrDir)
        {
            // without a system folder picker, DPF's browser picks a file and the folder is the one it's in
            const Field field = fBrowseTarget == BrowseTarget::NamDir ? kFieldNamDir : kFieldIrDir;
            fFields[field] = pathToUtf8(pathFromUtf8(filename).parent_path());
            commitField(field);
            return;
        }
        const BlockDescriptor* type = blockTypeForFile(filename);
        if (type == nullptr)
            return;
        nlohmann::json config = { { "path", filename } };
        if (const std::optional<std::string> hash = hashLibraryFile(filename))
            config["hash"] = *hash;
        addBlock(type, std::move(config));
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Drawing

    void onNanoDisplay() override
    {
        const auto drawStart = std::chrono::steady_clock::now();
#ifdef _WIN32
        fLastDrawn = drawStart;
        fRepaintLater = false;
#endif
        disableVsync(fVsyncDrawable);
        defineArrowCursor(fCursorDrawable);
        const float scale = static_cast<float>(uiScale());
        fWidth = getWidth() / scale;
        fHeight = getHeight() / scale;
        fHits.clear();
        fDrawnSlots.clear();
        for (const BlockState& block : fChain.blocks)
            fDrawnSlots.push_back(block.slot);
        fT3kLinks.clear();
        fDrawnFields.clear();
        ++fFrame;

        save();
        this->scale(scale, scale);
        currentTransform(fFrameXform);
        updateInkImage();
        fontSize(14.0f);

        drawBackground();
        drawTopBar();
        if (fDialog == Dialog::Tour)
        {
            // the tour points at the chain, whichever page is open
            drawChain();
            drawSelectedPanel();
        }
        else if (fMetroPanel)
        {
            drawMetronome();
        }
        else if (fParams[kParamTuner] >= 0.5f)
        {
            drawTuner();
        }
        else if (fLooperPanel)
        {
            drawLooper();
        }
        else
        {
            drawChain();
            drawSelectedPanel();
        }
        drawBottomBar();
        drawToast();
        if (fDialog == Dialog::AddBlock)
            drawAddDialog();
        else if (fDialog == Dialog::Settings)
            drawSettingsDialog();
        else if (fDialog == Dialog::Menu)
        {
            if (fMenuReturn == Dialog::Settings)
                drawSettingsDialog(); // the menu is one of its dropdowns
            drawMenu();
        }
        else if (fDialog == Dialog::SavePreset)
            drawSavePresetDialog();
        else if (fDialog == Dialog::Presets)
            drawPresetsDialog();
        else if (fDialog == Dialog::Images)
            drawImagesDialog();
        else if (fDialog == Dialog::CabImages)
            drawCabDialog();
        else if (fDialog == Dialog::Samples)
            drawSamplesDialog();
        else if (fDialog == Dialog::HumProfiles)
            drawHumProfilesDialog();
        else if (fDialog == Dialog::Pedal)
            drawPedalPopup();
        else if (fDialog == Dialog::Looper)
            drawLooperOptions();
        else if (fDialog == Dialog::About)
            drawAboutDialog();
        else if (fDialog == Dialog::Tour)
            drawTour();
        placeFretboard();
        drawHelp();
        drawFretboard();
        if (fDialog != Dialog::Tour)
            drawHumLearning(); // over the tooltip its button shows (owner, 2026-12-21)
        drawTouchRing();
        if (fShowFps)
            drawFps(drawStart);

        restore();
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Input

    bool onMouse(const MouseEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX() / uiScale());
        const float y = static_cast<float>(ev.pos.getY() / uiScale());

        if (!ev.press)
        {
            if (ev.button == kMouseButtonLeft && fTouchSwallow)
            {
                // the long press already acted (a right-click or the help)
                fTouchSwallow = false;
                return true;
            }
            if (ev.button == kMouseButtonLeft && fTouchPending)
            {
                // a tap: the press it held back, then its release
                fTouchPending = false;
                onLeftPress(fTouchX, fTouchY, fTouchTime, fTouchMod);
                return onRelease(x, y);
            }
            if (ev.button == kMouseButtonLeft)
                return onRelease(x, y);
            if (ev.button == kMouseButtonMiddle && fPanning)
            {
                fPanning = false;
                return true;
            }
            return false;
        }
        if (ev.button == kMouseButtonRight)
            return onRightClick(x, y);
        if (ev.button == kMouseButtonMiddle)
        {
            // a middle click on a block turns it on or off (owner, 2026-10-30; it removed it); middle-drag anywhere
            // else over the chain scrolls it
            const bool chainShown = !fMetroPanel && !fLooperPanel && fParams[kParamTuner] < 0.5f;
            if (!chainShown || fDialog != Dialog::None || y < kChainTop - 12.0f
                || y > kChainTop + fLayout.height + 20.0f)
                return false;
            if (const HitArea* hit = hitAt(x, y);
                hit && (hit->kind == Hit::Tile || hit->kind == Hit::TileBypass || hit->kind == Hit::TileRemove))
            {
                toggleBlockBypass(hit->index);
                return true;
            }
            fPanning = true;
            fScrollGrabX = x;
            fScrollGrabValue = fScrollX;
            return true;
        }
        // a mouse's back and forward buttons (DPF numbers them 4 and 5 everywhere)
        if (ev.button == 4 || ev.button == 5)
            return stepLibraryHistory(ev.button == 5);
        if (ev.button != kMouseButtonLeft)
            return false;

        if (fSettings.touchMode)
        {
            // a new touch puts away the help the last long press showed
            if (fTouchHelp)
            {
                fTouchHelp = false;
                repaint();
            }
            // Hold the press back until the finger lifts (a tap), moves (a drag) or stays (a long press: a
            // right-click). Footswitch actions can't wait: the looper's Rec has to start on the press.
            const HitArea* hit = hitAt(x, y);
            if (!(hit && hit->kind == Hit::Momentary))
            {
                fTouchPending = true;
                fTouchSwallow = false;
                fTouchX = x;
                fTouchY = y;
                fTouchTime = ev.time;
                fTouchMod = ev.mod;
                fTouchAt = std::chrono::steady_clock::now();
                fTouchRingShown = false;
                return true;
            }
        }
        return onLeftPress(x, y, ev.time, ev.mod);
    }

    // A left-button press (in touch mode, once onMouse() knows it's a tap or the start of a drag)
    bool onLeftPress(float x, float y, uint time, uint mod)
    {
        const bool doubleClick = time - fLastClickTime < kDoubleClickMs;
        fLastClickTime = time;

        const HitArea* hit = hitAt(x, y);

        // clicking anywhere but the focused field ends editing it
        if (fFocusedField >= 0
            && !(hit && (hit->kind == Hit::TextField || hit->kind == Hit::FieldClear) && hit->index == fFocusedField)
            && !(hit && hit->kind == Hit::PresetRename && fFocusedField == kFieldPresetRename))
            blurField(true);

        // a Delete waiting for its second click is called off by any other click
        if (!(hit && hit->kind == Hit::PresetDelete))
            fPresetDeleteArmed.clear();
        // so is Move, by anything but a folder
        if (!(hit && (hit->kind == Hit::PresetPlace || hit->kind == Hit::PresetMove)))
            fPresetMoving = false;
        const std::string clickedPreset = std::exchange(fPresetClicked, std::string());
        if (!(hit && hit->kind == Hit::LooperDeletePass))
            fLooperDeleteArmed = -1;

        if (hit == nullptr)
        {
            // touch mode: a finger on the chain's empty space drags it sideways, as middle-dragging does
            const bool chainShown = !fMetroPanel && !fLooperPanel && fParams[kParamTuner] < 0.5f;
            if (fSettings.touchMode && chainShown && fDialog == Dialog::None && y >= kChainTop - 12.0f
                && y <= kChainTop + fLayout.height + 20.0f)
            {
                fPanning = true;
                fScrollGrabX = x;
                fScrollGrabValue = fScrollX;
                return true;
            }
            return false;
        }

        switch (hit->kind)
        {
        case Hit::Knob:
            showFretboard(static_cast<uint32_t>(hit->index), hit->rect);
            if (isSlotParam(hit->index))
                beginEdit(); // one undo step per gesture
            if (doubleClick)
            {
                setNormalized(hit->index, defaultNormalized(hit->index), true);
                return true;
            }
            fDragParam = hit->index;
            fDragStartX = x;
            fDragStartY = y;
            fDragStartValue = normalized(hit->index);
            editParameter(hit->index, true);
            return true;

        case Hit::FaceSlider: {
            if (isSlotParam(hit->index))
                beginEdit(); // one undo step per gesture
            if (doubleClick)
            {
                setNormalized(hit->index, defaultNormalized(hit->index), true);
                return true;
            }
            // a press on the cap moves it from where it is; elsewhere on the track it jumps there first
            const float top = hit->rect.y + hit->value, bottom = hit->rect.y + hit->rect.h - hit->value;
            const float travel = std::max(1.0f, bottom - top);
            float value = normalized(hit->index);
            const float capY = bottom - travel * value;
            if (std::fabs(y - capY) > hit->value)
            {
                value = std::clamp((bottom - y) / travel, 0.0f, 1.0f);
                setNormalized(hit->index, value, false);
            }
            fDragParam = hit->index;
            fFaceSliderTravel = travel;
            fDragStartX = x;
            fDragStartY = y;
            fDragStartValue = value;
            editParameter(hit->index, true);
            return true;
        }

        case Hit::Momentary:
            // a footswitch press: no undo step, and back to 0 on release
            if (fMomentaryReleasePending)
                releaseMomentary();
            fMomentaryParam = hit->index;
            fMomentaryPressedAt = std::chrono::steady_clock::now();
            fMomentaryReleasePending = false;
            setNormalized(static_cast<uint32_t>(hit->index), 1.0f, true);
            return true;

        case Hit::Toggle:
            if (hit->index == static_cast<int>(kParamTuner))
            {
                // the tuner takes the chain's place, as the metronome and the looper do: one of them at a time
                const bool covered = fMetroPanel || fLooperPanel;
                fMetroPanel = false;
                fLooperPanel = false;
                if (covered && fParams[kParamTuner] >= 0.5f)
                {
                    // on already, behind the page (a footswitch turned it on): show it
                    repaint();
                    return true;
                }
            }
            if (isSlotParam(hit->index))
                beginEdit();
            setNormalized(hit->index, normalized(hit->index) >= 0.5f ? 0.0f : 1.0f, true);
            syncBypassToChain(hit->index);
            return true;

        case Hit::Tile:
            if (doubleClick && fSelected == hit->index)
            {
                // double-click a block to replace it
                fPressTile = -1;
                openReplaceDialog(hit->index);
                return true;
            }
            fSelected = hit->index;
            fMergeSelected = false;
            fPressTile = hit->index;
            fPressSlot = fChain.blocks[hit->index].slot;
            fPressX = x;
            fPressY = y;
            fDraggingTile = false;
            repaint();
            return true;

        case Hit::TileBypass:
        case Hit::FaceSwitch:
            toggleBlockBypass(hit->index);
            return true;

        case Hit::Treadle: {
            // rocked by dragging up (toe down) or down (heel down); double-click: back to its default
            const uint32_t param = static_cast<uint32_t>(hit->value);
            if (isSlotParam(param))
                beginEdit();
            if (doubleClick)
            {
                setNormalized(param, defaultNormalized(param), true);
                return true;
            }
            fTreadleParam = static_cast<int>(param);
            fTreadleBlock = hit->index;
            fTreadleLastY = y;
            fTreadleTravel = 0.0f;
            fTreadleRange = std::max(40.0f, hit->rect.h * 0.75f);
            fTreadlePressX = x;
            fTreadlePressY = y;
            editParameter(param, true);
            return true;
        }

        case Hit::TileRemove:
            removeBlock(hit->index);
            return true;

        case Hit::PhaseFix:
            setNormalized(static_cast<uint32_t>(hit->index), fParams[hit->index] >= 0.5f ? 0.0f : 1.0f, true);
            return true;

        case Hit::CabWarning:
        case Hit::NoLoudness:
            fSelected = hit->index;
            fMergeSelected = false;
            repaint();
            return true;

        case Hit::Split: {
            beginEdit();
            // an empty split at the gap that was clicked: both branches start empty
            fChain.addSplit(hit->index, hit->index);
            for (uint32_t index = kParamMergeBalance; index <= kParamMergeInvertB; ++index)
                setHostParameter(index, globalParamSpec(index).def);
            setHostParameter(kParamMergeAlign, globalParamSpec(kParamMergeAlign).def);
            fMergeSelected = true;
            sendChain();
            return true;
        }

        case Hit::Insert: {
            if (hit->index >= static_cast<int>(fLayout.drops.size()))
                return true;
            const DropPoint& drop = fLayout.drops[hit->index];
            fAddSection = drop.section;
            fAddPosition = drop.position;
            fReplaceSlot = -1;
            openDialog(Dialog::AddBlock);
            return true;
        }

        case Hit::ChainScroll: {
            // a click beside the thumb moves it there; then it follows the mouse
            const float thumbX = scrollThumbX();
            if (x < thumbX || x > thumbX + fScrollThumbW)
                setScrollX((x - fScrollThumbW / 2 - fScrollTrack.x) / (fScrollTrack.w - fScrollThumbW) * fMaxScrollX);
            fScrollDragging = true;
            fScrollGrabX = x;
            fScrollGrabValue = fScrollX;
            return true;
        }

        case Hit::ListScroll: {
            const float thumbY = listThumbY();
            if (y < thumbY || y > thumbY + fListThumbH)
                fListScroll = std::clamp((y - fListThumbH / 2 - fListTrack.y) / (fListTrack.h - fListThumbH)
                                             * fListMaxScroll, 0.0f, fListMaxScroll);
            fListScrollDragging = true;
            fListGrabY = y;
            fListGrabValue = fListScroll;
            repaint();
            return true;
        }

        case Hit::Merge:
            fMergeSelected = true;
            repaint();
            return true;

        case Hit::MergeRemove:
            beginEdit();
            fChain.removeSplit();
            fMergeSelected = false;
            sendChain();
            return true;

        case Hit::AddBlock:
            fAddSection = static_cast<Section>(hit->index);
            fAddPosition = kMaxBlocks;
            fReplaceSlot = -1;
            openDialog(Dialog::AddBlock);
            return true;

        case Hit::Choice: {
            const ParamSpec* spec = slotSpec(hit->index);
            if (!spec)
                return true;
            openChoiceMenu(static_cast<uint32_t>(hit->index), *spec, hit->rect);
            return true;
        }

        case Hit::SettingsBase:
            if (hit->index >= 0 && hit->index < static_cast<int>(ink::kBaseNames.size()))
                updateSettings([name = std::string(ink::kBaseNames[hit->index])](Settings& settings) {
                    settings.themeBase = name;
                });
            return true;

        case Hit::SettingsTheme:
            if (hit->index >= 0 && hit->index < static_cast<int>(ink::themes().size()))
                updateSettings([name = std::string(ink::themes()[hit->index].name)](Settings& settings) {
                    settings.theme = name;
                });
            return true;

        case Hit::DialogBackdrop:
            if (fDialog == Dialog::Tour)
                return true; // a click beside the card doesn't end the tour
            closeDialog();
            return true;

        case Hit::DialogClose:
            closeDialog();
            return true;

        case Hit::DialogPanel:
            return true;

        case Hit::DialogCategory:
            fDialogCategory = static_cast<Category>(hit->index);
            fT3kPane = false;
            fFields[kFieldSearch].clear(); // leave the search results for the category
            fListScroll = 0.0f;
            repaint();
            return true;

        // TONE3000 (Add Block's pane, the chain's marks, Settings)
        case Hit::T3kOpen:
            openT3kPane();
            return true;

        case Hit::T3kContinue:
        case Hit::T3kSignIn:
            t3kService().startFlow(t3k::Prompt::SelectTone, fT3kFormat);
            if (hit->kind == Hit::T3kSignIn)
                fT3kView = T3kView::List;
            repaint();
            return true;

        case Hit::T3kCancel:
            t3kService().cancelFlow();
            fT3kRedownload.reset();
            repaint();
            return true;

        case Hit::T3kOpenPage:
            if (const std::string& url = t3kService().flowUrl(); !url.empty())
                openUrl(url.c_str());
            return true;

        case Hit::T3kTab:
            if (hit->index >= 0 && hit->index < t3k::kListCount)
            {
                fT3kList = static_cast<t3k::List>(hit->index);
                fListScroll = 0.0f;
                t3k::Service& service = t3kService();
                if (service.list(fT3kList).page == 0 || !service.list(fT3kList).error.empty())
                    service.loadList(fT3kList);
                repaint();
            }
            return true;

        case Hit::T3kBrowse:
            t3kService().startFlow(t3k::Prompt::SelectTone, fT3kFormat);
            repaint();
            return true;

        case Hit::T3kFormat:
            fT3kFormat = hit->index == 1 ? "ir" : "nam";
            repaint();
            return true;

        case Hit::T3kTone: {
            const std::vector<t3k::Tone>& tones = t3kService().list(fT3kList).tones;
            if (hit->index >= 0 && hit->index < static_cast<int>(tones.size()))
            {
                t3kService().rememberTone(tones[static_cast<size_t>(hit->index)]);
                openT3kTone(tones[static_cast<size_t>(hit->index)].id);
            }
            return true;
        }

        case Hit::T3kMore:
            t3kService().loadList(fT3kList, true);
            repaint();
            return true;

        case Hit::T3kRetry:
            if (fT3kView == T3kView::Details)
                t3kService().tone(fT3kTone, true);
            else
                t3kService().loadList(fT3kList);
            repaint();
            return true;

        case Hit::T3kBack:
            fT3kView = T3kView::List;
            fListScroll = 0.0f;
            repaint();
            return true;

        case Hit::T3kArch: {
            const t3k::Service::ToneState& state = t3kService().tone(fT3kTone);
            if (state.tone)
            {
                const std::vector<std::string> architectures = t3k::architecturesOf(*state.tone);
                if (hit->index >= 0 && hit->index < static_cast<int>(architectures.size()))
                    t3kService().setArchitecture(fT3kTone, architectures[static_cast<size_t>(hit->index)]);
            }
            fListScroll = 0.0f;
            repaint();
            return true;
        }

        case Hit::T3kModel: {
            const t3k::Service::ToneState& state = t3kService().tone(fT3kTone);
            if (state.tone && hit->index >= 0 && hit->index < static_cast<int>(state.models.size()))
            {
                const t3k::Tone tone = *state.tone;
                const t3k::Model model = state.models[static_cast<size_t>(hit->index)];
                pickT3kModel(tone, model, doubleClick);
            }
            return true;
        }

        case Hit::T3kLink:
            if (hit->index >= 0 && hit->index < static_cast<int>(fT3kLinks.size()))
                openUrl(fT3kLinks[static_cast<size_t>(hit->index)].c_str());
            return true;

        case Hit::T3kBlock:
            openBlockTone(hit->index);
            return true;

        case Hit::T3kGet:
            getT3kModel(hit->index);
            return true;

        case Hit::T3kSignOut:
            t3kService().signOut();
            repaint();
            return true;

        case Hit::SettingsTone3000:
            updateSettings([](Settings& settings) { settings.tone3000 = !settings.tone3000; });
            return true;

        // Add Block: a click picks a block and puts it in the chain to hear it (a live preview); OK, Enter or a
        // double-click keeps it, Cancel or Esc takes it out again
        case Hit::DialogItem: {
            const std::vector<AddItem> items = addItems(fDialogCategory);
            if (hit->index >= static_cast<int>(items.size()))
                return true;
            pickAddItem(items[hit->index]);
            if (doubleClick)
                commitPreview();
            return true;
        }

        case Hit::ListRow: {
            if (hit->index < static_cast<int>(fRows.size()) && !fRows[hit->index].folder.empty())
            {
                openLibraryDir(fRows[hit->index].folder);
                return true;
            }
            if (hit->index >= static_cast<int>(fRows.size()) || fRows[hit->index].type == nullptr)
                return true;
            pickAddRow(fRows[hit->index]);
            if (doubleClick)
                commitPreview();
            return true;
        }

        case Hit::DialogOk:
            commitPreview();
            return true;

        case Hit::ListStar: {
            if (hit->index >= static_cast<int>(fRows.size()) || fRows[hit->index].entry == nullptr)
                return true;
            const std::string hash = fRows[hit->index].entry->hash;
            updateSettings([&hash](Settings& settings) {
                if (!settings.favorites.erase(hash))
                    settings.favorites.insert(hash);
            });
            return true;
        }

        case Hit::LibraryUp: {
            const std::string& dir = libraryDir();
            const size_t slash = dir.rfind('/');
            openLibraryDir(slash == std::string::npos ? std::string() : dir.substr(0, slash));
            return true;
        }

        case Hit::LibraryHome:
            openLibraryDir(std::string());
            return true;

        case Hit::LibraryCrumb: {
            // the first `index` folders of where we are
            const std::string& dir = libraryDir();
            size_t end = 0;
            for (int level = 0; level < hit->index && end != std::string::npos; ++level)
                end = dir.find('/', end == 0 ? 0 : end + 1);
            openLibraryDir(hit->index == 0 ? std::string() : dir.substr(0, end));
            return true;
        }

        case Hit::LibraryFavorites:
            fFavoritesOnly = !fFavoritesOnly;
            fListScroll = 0.0f;
            repaint();
            return true;

        case Hit::LibraryBrowse: {
            const bool ir = fDialogCategory == Category::Ir;
            closeDialog();
            browse(BrowseTarget::AddBlock, ir ? "Add a cab IR (.wav)" : "Add a NAM model (.nam)",
                   ir ? fSettings.irDir : fSettings.namDir);
            return true;
        }

        case Hit::TextField: {
            if (fFocusedField != hit->index)
                focusField(static_cast<Field>(hit->index));
            TextEdit& edit = focusedEdit();
            const size_t pos = fieldPosAt(hit->index, x);
            if (doubleClick)
                edit.selectWordAt(pos);
            else
                edit.setCursor(pos, (mod & kModifierShift) != 0);
            fSelectingText = !doubleClick;
            repaint();
            return true;
        }

        case Hit::FieldClear:
            fFields[hit->index].clear();
            focusField(static_cast<Field>(hit->index));
            if (hit->index == kFieldSearch || hit->index == kFieldPresetSearch)
                fListScroll = 0.0f;
            repaint();
            return true;

        case Hit::OpenSettings:
            fUpdateAnswer = UpdateAnswer::None;
            openDialog(Dialog::Settings);
            return true;

        case Hit::OpenAbout:
            openDialog(Dialog::About);
            return true;

        case Hit::OpenTour:
            startTour(false);
            return true;

        case Hit::TourStep:
            goToTourStep(hit->index);
            return true;

        case Hit::SettingsChoose: {
            const bool nam = hit->index == kFieldNamDir;
            fFolderForSamples = false;
            fFolderField = static_cast<Field>(hit->index);
            fFolderPicker.open(nam ? "Choose your NAM folder" : "Choose your IR folder",
                               nam ? fSettings.namDir : fSettings.irDir, getWindow().getNativeWindowHandle());
            return true;
        }

        case Hit::LibraryRescan:
            rescan();
            fRescanAsked = true;
            repaint();
            return true;

        case Hit::SettingsA2:
            updateSettings([lite = hit->index == 1](Settings& settings) { settings.a2Lite = lite; });
            return true;

        case Hit::SettingsNormalize:
            updateSettings([](Settings& settings) { settings.normalize = !settings.normalize; });
            return true;

        case Hit::SettingsLevel:
            updateSettings([index = hit->index](Settings& settings) {
                const float step = index % 2 == 0 ? -1.0f : 1.0f;
                if (index < 2)
                    settings.namLevel = std::clamp(std::round(settings.namLevel) + step, Settings::kNamLevelMin,
                                                   Settings::kNamLevelMax);
                else
                    settings.irLevel = std::clamp(std::round(settings.irLevel) + step, Settings::kIrLevelMin,
                                                  Settings::kIrLevelMax);
            });
            return true; // the DSP follows the settings file itself

        case Hit::SettingsParallel:
            updateSettings([](Settings& settings) { settings.parallel = !settings.parallel; });
            sendChain(); // the DSP reads the setting when it builds the chain
            return true;

        case Hit::SettingsInstrument:
            if (hit->index >= 0 && hit->index < static_cast<int>(instruments().size()))
                updateSettings([id = instruments()[static_cast<size_t>(hit->index)].id](Settings& settings) {
                    settings.instrument = id;
                });
            return true;

        case Hit::SettingsTuning: {
            const std::vector<Tuning>& tunings = instrumentNamed(fSettings.instrument).tunings;
            std::vector<MenuEntry> entries;
            for (size_t i = 0; i < tunings.size(); ++i)
                entries.push_back({ tunings[i].name, MenuAction::SetTuning, static_cast<int>(i),
                                    tunings[i].strings == fSettings.openStrings() });
            fMenuParam = kNoParam;
            openMenu(hit->rect.x, hit->rect.y + hit->rect.h + 4.0f, std::move(entries), 160.0f);
            fMenuReturn = Dialog::Settings;
            return true;
        }

        case Hit::SettingsString:
            updateSettings([index = hit->index](Settings& settings) {
                OpenStrings strings = settings.openStrings();
                if (const size_t s = static_cast<size_t>(index / 2); s < strings.size())
                    strings[s] += index % 2 == 0 ? -1 : 1;
                settings.setOpenStrings(strings); // (past the end of the range: ignored)
            });
            return true;

        case Hit::SettingsUpdates:
            updateSettings([](Settings& settings) {
                settings.updateCheck = !updateCheckOn(settings.updateCheck, kAppChannel);
            });
            return true;

        case Hit::SettingsChannel:
            updateSettings([index = hit->index](Settings& settings) {
                settings.updateChannel = channelName(index == 1 ? Channel::Dev : Channel::Release);
            });
            fUpdateAnswer = UpdateAnswer::None;
            loadUpdateCache();
            return true;

        case Hit::SettingsCheckNow:
            fUpdateAsked = true;
            pollUpdateCheck();
            repaint();
            return true;

        case Hit::SettingsEmbed:
            updateSettings([](Settings& settings) { settings.embedFiles = !settings.embedFiles; });
            return true;

        case Hit::SettingsTouch:
            updateSettings([](Settings& settings) { settings.touchMode = !settings.touchMode; });
            fTouchHelp = false;
            return true;

        case Hit::UpdateOpen:
            openUrl(releasePageUrl(updateChannel()));
            return true;

        case Hit::UpdateDismiss:
            updateSettings([build = fUpdateCache.latest.build](Settings& settings) {
                settings.dismissedBuild = build;
            });
            return true;

        case Hit::SaveFolder:
            fFields[kFieldPresetFolder] = hit->index >= 0 && hit->index < static_cast<int>(fPresetFolders.size())
                                            ? fPresetFolders[hit->index] : std::string();
            focusField(kFieldPresetName);
            repaint();
            return true;

        case Hit::SaveConfirm:
            confirmSavePreset();
            return true;

        case Hit::PresetPlace:
            if (hit->index < static_cast<int>(fPresetPlaces.size()))
            {
                const PresetPlace place = fPresetPlaces[hit->index];
                if (fPresetMoving && !place.builtin)
                {
                    fPresetMoving = false;
                    movePickedPreset(fPresetPick, place.folder);
                }
                else if (!fPresetMoving)
                {
                    showPresetPlace(place);
                }
                repaint();
            }
            return true;

        case Hit::PresetRow:
            if (hit->index < static_cast<int>(fPresetRows.size()))
            {
                const std::string path = fPresetRows[hit->index].path;
                pickPreset(path);
                if (doubleClick && clickedPreset == path)
                {
                    loadPickedPreset();
                    return true;
                }
                fPresetClicked = path;
                if (!isBuiltinPreset(path))
                {
                    fPressPreset = path; // it may be dragged to a folder
                    fPressX = x;
                    fPressY = y;
                }
            }
            return true;

        case Hit::PresetLoad:
            loadPickedPreset();
            return true;

        case Hit::PresetMove:
            fPresetMoving = !fPresetMoving && !fPresetPick.empty() && !isBuiltinPreset(fPresetPick);
            repaint();
            return true;

        case Hit::PresetNewFolder: {
            // inside the user's folder that's shown, which the field says so it can be taken out
            const std::string inside = fPresetPlace.builtin ? std::string() : fPresetPlace.folder;
            fPresetNewFolder = true;
            fFields[kFieldPresetNewFolder] = inside.empty() ? inside : inside + "/";
            focusField(kFieldPresetNewFolder);
            repaint();
            return true;
        }

        case Hit::PresetDeleteFolder: {
            const std::string folder = fPresetPlace.folder;
            if (!deletePresetFolder(presetsDir(), folder))
                showToast("Couldn't delete the folder " + folder + ": there are other files in it");
            else // on to the folder it was in
                fPresetPlace.folder = folder.substr(0, folder.rfind('/') == std::string::npos ? 0 : folder.rfind('/'));
            refreshPresetList();
            repaint();
            return true;
        }

        case Hit::PresetDefault:
            if (const std::string path = fPresetPick; !path.empty())
            {
                updateSettings([&path](Settings& settings) {
                    // (the first built-in one is what none means: startupPreset())
                    settings.defaultPreset = settings.defaultPreset == path || path == kFirstPreset ? std::string() : path;
                });
                repaint();
            }
            return true;

        case Hit::PresetProgram:
            if (const std::string path = fPresetPick; !path.empty())
            {
                if (fLearnPreset == path)
                {
                    // a second click: no Program Change for it
                    cancelPresetLearn();
                    if (fSettings.programFor(path) >= 0)
                        updateSettings([&path](Settings& settings) { settings.assignProgram(path, -1); });
                }
                else
                {
                    startPresetLearn(path);
                }
            }
            return true;

        case Hit::PresetRename:
            if (fFocusedField == kFieldPresetRename)
                blurField(true); // the button again: done, as Enter
            else if (!fPresetPick.empty() && !isBuiltinPreset(fPresetPick))
                startPresetRename(fPresetPick, fileStem(fPresetPick));
            return true;

        case Hit::PresetDelete:
            if (const std::string path = fPresetPick; !path.empty() && !isBuiltinPreset(path))
            {
                if (fPresetDeleteArmed != path)
                {
                    fPresetDeleteArmed = path;
                    repaint();
                    return true;
                }
                fPresetDeleteArmed.clear();
                if (deletePreset(presetsDir(), path))
                {
                    if (fLearnPreset == path)
                        cancelPresetLearn();
                    fPresetPick = presetBeside(path);
                    updateSettings([&path](Settings& settings) {
                        if (settings.defaultPreset == path)
                            settings.defaultPreset.clear();
                        settings.assignProgram(path, -1);
                    });
                }
                else
                {
                    showToast("Couldn't delete the preset " + fileStem(path));
                }
                refreshPresetList();
                repaint();
            }
            return true;

        case Hit::BlockImage:
            openImagesDialog(hit->index);
            return true;

        case Hit::SetDefaults:
            setBlockDefaults(hit->index);
            return true;

        case Hit::ClearDefaults:
            if (hit->index >= 0 && hit->index < static_cast<int>(fChain.blocks.size()))
                clearBlockDefaults(fChain.blocks[hit->index].typeId);
            return true;

        case Hit::CabImage:
            return false; // the panel's image picks another on a right-click only (owner, 2026-10-31)

        case Hit::CabSection:
            if (hit->index >= 0 && hit->index < static_cast<int>(fCabOpen.size()))
                fCabOpen[hit->index] = !fCabOpen[hit->index];
            repaint();
            return true;

        case Hit::AmpColourPick: {
            // for every channel and setting of the amp, whichever image it shows (owner, 2026-12-24)
            const std::string pick = hit->index >= 0 && hit->index < static_cast<int>(kAmpColours.size()) ? kAmpColours[hit->index].name
                                   : hit->index == -1 ? kAmpColourOwn : "";
            updateSettings([amp = ampKey(fCabHash, fCabPath), &pick](Settings& settings) {
                if (pick.empty())
                    settings.ampColours.erase(amp);
                else
                    settings.ampColours[amp] = pick;
            });
            repaint();
            return true;
        }

        case Hit::CabChoose: {
            // kept in the settings by the IR's (or NAM pedal's) content, so it follows the file into every chain and
            // preset
            const PhotoKind kind = fCabKind;
            const std::vector<std::string>& ids = photoIds(kind);
            const std::string id = hit->index >= 0 && hit->index < static_cast<int>(ids.size()) ? ids[hit->index]
                                                                                                 : std::string();
            const std::string key = cabKey(fCabHash, fCabPath);
            const std::string amp = ampKey(fCabHash, fCabPath);
            updateSettings([&key, &id, &amp, kind, stack = fCabStack](Settings& settings) {
                if (kind == PhotoKind::Amp) // for every channel and setting of the amp (owner, 2026-12-23)
                    return pickAmpImage(settings.ampImages, amp, key, stack, id);
                std::map<std::string, std::string>& picks = kind == PhotoKind::Pedal ? settings.pedalImages
                                                                                     : settings.cabImages;
                if (id.empty())
                    picks.erase(key);
                else
                    picks[key] = id;
            });
            // opened for a block that shows one of the user's images (or the sidecar next to its file): the built-in
            // photo picked replaces it; Reset to Default goes back to what shows with nothing picked, the sidecar if
            // there's one
            if (const BlockState* block = imagesBlock())
            {
                const std::string image = !id.empty() && !sidecarPath(*block).empty() ? kStockImageId : std::string();
                if (block->image != image)
                    setBlockImage(indexOf(fImagesBlock), image);
            }
            closeDialog();
            return true;
        }

        case Hit::SidecarChoose:
            if (const BlockState* block = imagesBlock(); block && !block->image.empty())
                setBlockImage(indexOf(fImagesBlock), std::string());
            closeDialog();
            return true;

        case Hit::SidecarAdd:
            browse(BrowseTarget::AddSidecar, "Put an image next to the file (PNG, JPEG or WebP)", fImageBrowseDir);
            return true;

        case Hit::ImageChoose:
            if (const BlockState* block = imagesBlock())
            {
                // the stock image over a sidecar next to the file is kept as kStockImageId
                const std::string id = hit->index >= 0 && hit->index < static_cast<int>(fImageList.size())
                                           ? fImageList[hit->index].id
                                       : sidecarPath(*block).empty() ? std::string()
                                                                     : std::string(kStockImageId);
                if (id != block->image)
                    setBlockImage(indexOf(fImagesBlock), id);
            }
            closeDialog();
            return true;

        case Hit::ImageDelete:
            if (hit->index >= 0 && hit->index < static_cast<int>(fImageList.size()))
            {
                const UserImage image = fImageList[hit->index];
                if (fImageDeleteArmed != image.id)
                {
                    fImageDeleteArmed = image.id;
                    repaint();
                    return true;
                }
                fImageDeleteArmed.clear();
                // blocks that use it show their stock image again
                if (!deleteUserImage(fImageKind, image.id))
                    showToast("Couldn't delete the image " + image.name);
                fImages.erase(image.path);
                fImageList = listUserImages(fImageKind);
                repaint();
            }
            return true;

        case Hit::ImageAdd:
            browse(BrowseTarget::AddImage, "Add an image (PNG, JPEG or WebP)", fImageBrowseDir);
            return true;


        case Hit::PresetMenu:
            openPresetMenu();
            return true;

        case Hit::PresetStep:
            stepPreset(static_cast<int>(hit->value));
            return true;

        case Hit::PresetAction: {
            const MenuAction action = kPresetActions[hit->index].action;
            closeDialog();
            runMenuAction(action, 0);
            return true;
        }

        case Hit::Undo:
            undo();
            return true;

        case Hit::Redo:
            redo();
            return true;

        case Hit::MenuItem:
            runMenu(hit->index);
            return true;

        case Hit::MenuFolder:
            return true; // its submenu opens on hover, so a click (or a tap) has nothing left to do

        case Hit::SamplerFile:
            openSampleBrowser(hit->index);
            return true;

        case Hit::HumProfile:
            openHumProfiles();
            return true;

        case Hit::HumProfileStep:
            stepHumProfile(static_cast<int>(hit->value));
            return true;

        case Hit::HumProfileRow:
            if (hit->index >= 0 && hit->index < static_cast<int>(fHumProfiles.size()))
            {
                const HumProfileEntry entry = fHumProfiles[static_cast<size_t>(hit->index)];
                loadHumProfile(entry);
            }
            return true;

        case Hit::HumProfileDelete:
            if (hit->index >= 0 && hit->index < static_cast<int>(fHumProfiles.size()))
            {
                const HumProfileEntry entry = fHumProfiles[static_cast<size_t>(hit->index)];
                if (fHumDeleteArmed != entry.path)
                    fHumDeleteArmed = entry.path;
                else
                {
                    fHumDeleteArmed.clear();
                    if (!deleteHumProfile(humProfilesDir(), entry.path))
                        showToast("Couldn't delete the hum profile " + entry.name);
                    else if (fSettings.defaultHumProfile == entry.name)
                        setHumDefault({});
                    refreshHumProfiles();
                }
                repaint();
            }
            return true;

        case Hit::HumProfileDefault:
            if (hit->index >= 0 && hit->index < static_cast<int>(fHumProfiles.size()))
            {
                const std::string name = fHumProfiles[static_cast<size_t>(hit->index)].name;
                setHumDefault(fSettings.defaultHumProfile == name ? std::string() : name);
            }
            return true;

        case Hit::HumProfileSave:
            requestHumProfileSave();
            return true;

        case Hit::HumProfileStack:
            if (hit->index >= 0 && hit->index < static_cast<int>(fHumProfiles.size()))
            {
                const HumProfileEntry entry = fHumProfiles[static_cast<size_t>(hit->index)];
                requestHumProfileStack(entry);
            }
            return true;

        case Hit::SamplerStep:
            stepSamplerSample(hit->index, static_cast<int>(hit->value));
            return true;

        case Hit::SampleRow:
            if (hit->index >= 0 && hit->index < static_cast<int>(fSampleItems.size()))
                activateSampleItem(hit->index);
            return true;

        case Hit::SampleUp:
            setSampleLocation(parentSampleLocation(fSampleLocation));
            return true;

        case Hit::SampleBuiltin:
            setSampleLocation(std::string(kBuiltinSounds));
            return true;

        case Hit::SampleOpenFile:
            browse(BrowseTarget::SampleSource, "Open a sample, a zip or an MPC expansion (.xpn)", sampleStartDir());
            return true;

        case Hit::SampleOpenFolder:
            fFolderForSamples = true;
            fFolderPicker.open("Open a folder of samples", sampleStartDir(), getWindow().getNativeWindowHandle());
            return true;

        case Hit::Locate:
            fLocateBlock = blockRef(hit->index);
            browse(BrowseTarget::Locate, "Locate the missing file",
                   fChain.blocks[hit->index].typeId == kIrBlockDescriptor.typeId ? fSettings.irDir : fSettings.namDir);
            return true;

        case Hit::UseLibraryMatch: {
            const LibraryEntry* match = libraryMatch(fChain.blocks[hit->index]);
            if (match)
                locateFile(hit->index, match->path);
            return true;
        }

        case Hit::A2Size: {
            beginEdit();
            nlohmann::json& config = fChain.blocks[hit->index].config;
            config["a2Size"] = config.value("a2Size", 1.0) >= 0.5 ? 0.0 : 1.0;
            sendChain();
            return true;
        }

        case Hit::ChoiceStep:
            if (const ParamSpec* spec = slotSpec(hit->index))
            {
                const int last = static_cast<int>(spec->max - spec->min);
                const int current = static_cast<int>(std::lround(spec->toValue(normalized(hit->index)) - spec->min));
                const int next = std::clamp(current + static_cast<int>(hit->value), 0, last);
                if (next != current)
                    pickChoice(static_cast<uint32_t>(hit->index), *spec, next);
            }
            return true;

        case Hit::LookaheadStep: {
            nlohmann::json& config = fChain.blocks[hit->index].config;
            const int current = lookaheadIndex(config.value("lookahead", 0.0));
            const int next = std::clamp(current + static_cast<int>(hit->value), 0,
                                        static_cast<int>(std::size(kLookaheads)) - 1);
            if (next == current)
                return true;
            beginEdit();
            config["lookahead"] = kLookaheads[next];
            sendChain();
            return true;
        }

        case Hit::Tracking: {
            beginEdit();
            nlohmann::json& config = fChain.blocks[hit->index].config;
            config["poly"] = !polyFromConfig(config);
            sendChain();
            return true;
        }

        case Hit::Lookahead: {
            fMenuTile = hit->index;
            fMenuParam = kNoParam;
            const double current = fChain.blocks[hit->index].config.value("lookahead", 0.0);
            std::vector<MenuEntry> entries;
            for (size_t i = 0; i < std::size(kLookaheads); ++i)
            {
                MenuEntry item { lookaheadText(kLookaheads[i]), MenuAction::SetLookahead, static_cast<int>(i) };
                item.current = std::fabs(kLookaheads[i] - current) < 0.5;
                entries.push_back(std::move(item));
            }
            openMenu(hit->rect.x, hit->rect.y + hit->rect.h + 4.0f, std::move(entries), 160.0f);
            return true;
        }

        case Hit::SetValue:
            setValue(static_cast<uint32_t>(hit->index), hit->value);
            return true;

        case Hit::Slider:
            fDragParam = hit->index;
            fSliderRect = hit->rect;
            editParameter(static_cast<uint32_t>(hit->index), true);
            setNormalized(static_cast<uint32_t>(hit->index), std::clamp((x - hit->rect.x) / hit->rect.w, 0.0f, 1.0f),
                          false);
            return true;

        case Hit::PedalPopup:
            fPedalPopup = std::clamp(hit->index, 0, kPedalCount - 1);
            openDialog(Dialog::Pedal);
            return true;

        case Hit::PedalPower:
            toggleBlockBypass(kPedalIndexBase + std::clamp(hit->index, 0, kPedalCount - 1));
            return true;

        case Hit::MetroPanel:
            fMetroPanel = !fMetroPanel;
            fLooperPanel = false;
            if (fMetroPanel && fParams[kParamTuner] >= 0.5f)
                setValue(kParamTuner, 0.0f);
            repaint();
            return true;

        case Hit::LooperSave:
            openMenu(hit->rect.x, hit->rect.y - 72.0f,
                     { { "WAV, 24-bit", MenuAction::SaveLoop, 0 }, { "FLAC, 24-bit", MenuAction::SaveLoop, 1 } },
                     hit->rect.w);
            return true;

        case Hit::LooperOptions:
            openDialog(Dialog::Looper);
            return true;

        case Hit::LooperNumber:
            // a drag changes it; a click that doesn't move opens it for typing (onRelease())
            fNumberParam = hit->index;
            fNumberMoved = false;
            fDragStartX = x;
            fDragStartY = y;
            fDragStartValue = fParams[hit->index];
            return true;

        case Hit::LooperSeek:
            setLooperStart(std::clamp((x - hit->rect.x) / hit->rect.w, 0.0f, 1.0f));
            return true;

        case Hit::LooperDeletePass:
            // the first click asks, the second (within a few seconds) deletes
            if (fLooperDeleteArmed != hit->index
                || std::chrono::steady_clock::now() - fLooperDeleteArmedAt > std::chrono::seconds(4))
            {
                fLooperDeleteArmed = hit->index;
                fLooperDeleteArmedAt = std::chrono::steady_clock::now();
                repaint();
                return true;
            }
            deleteLooperPass(hit->index);
            return true;

        case Hit::LooperPanel:
            // the looper page takes the chain's place, as the tuner and the metronome do: one of them at a time
            fLooperPanel = !fLooperPanel;
            if (fLooperPanel)
            {
                // the DSP reserves the loop's memory now (only for this run: the pulse ends in 250 ms, so a saved
                // project holds 0)
                setValue(kParamLooperWake, 1.0f);
                fLooperWakeAt = std::chrono::steady_clock::now();
                fMetroPanel = false;
                if (fParams[kParamTuner] >= 0.5f)
                    setValue(kParamTuner, 0.0f);
            }
            repaint();
            return true;

        case Hit::MetroAccent: {
            const uint32_t index = kParamMetroAccent1 + static_cast<uint32_t>(hit->index);
            setValue(index, static_cast<float>((static_cast<int>(fParams[index]) + 3) % 4)); // 3 > 2 > 1 > 0 > 3
            return true;
        }

        case Hit::MetroNoteValue:
            openNoteValueMenu(hit->rect);
            return true;

        case Hit::MetroGrouping:
            openGroupingMenu(hit->rect);
            return true;

        case Hit::MetroSubdivision:
            openSubdivisionMenu(hit->rect);
            return true;

        case Hit::MetroResetAccents:
            applyDefaultAccents();
            return true;

        case Hit::Tap:
            tap();
            return true;

        case Hit::Step:
            setValue(static_cast<uint32_t>(hit->index), fParams[hit->index] + hit->value);
            return true;

        case Hit::InClip:
            fInClipLatched = false;
            repaint();
            return true;

        case Hit::OutClip:
            fOutClipLatched = false;
            repaint();
            return true;
        }
        return false;
    }

    bool onMotion(const MotionEvent& ev) override
    {
        const float x = static_cast<float>(ev.pos.getX() / uiScale());
        const float y = static_cast<float>(ev.pos.getY() / uiScale());
        fMouseX = x;
        fMouseY = y;
        ++fMotionCount;

        if (fTouchSwallow)
            return true;
        if (fTouchPending)
        {
            const float dx = x - fTouchX, dy = y - fTouchY;
            if (std::fabs(dx) <= kTouchMoveSlop && std::fabs(dy) <= kTouchMoveSlop)
                return true;
            fTouchPending = false;
            repaint(); // the long-press ring goes
            // (Manage Presets' folders scroll on their own)
            if (fDialog == Dialog::Presets && fPresetFolderPane.contains(fTouchX, fTouchY))
            {
                if (fPresetFolderMaxScroll > 0.0f && std::fabs(dy) > std::fabs(dx))
                {
                    fTouchFolderScroll = true;
                    fListGrabY = fTouchY;
                    fListGrabValue = fPresetFolderScroll;
                }
            }
            // a vertical drag over a dialog's scrolling list scrolls it, wherever it starts in the list
            else if (fDialog != Dialog::None && fListMaxScroll > 0.0f && std::fabs(dy) > std::fabs(dx)
                && fTouchY >= fListTrack.y && fTouchY <= fListTrack.y + fListTrack.h && fTouchX < fListTrack.x)
            {
                fTouchListScroll = true;
                fListGrabY = fTouchY;
                fListGrabValue = fListScroll;
            }
            else
            {
                onLeftPress(fTouchX, fTouchY, fTouchTime, fTouchMod);
                // a knob turns from here, not by the slop the finger already moved
                fDragStartX = x;
                fDragStartY = y;
                fTreadleLastY = y;
            }
        }
        if (fTouchFolderScroll)
        {
            fPresetFolderScroll = std::clamp(fListGrabValue - (y - fListGrabY), 0.0f, fPresetFolderMaxScroll);
            repaint();
            return true;
        }
        if (fTouchListScroll)
        {
            fListScroll = std::clamp(fListGrabValue - (y - fListGrabY), 0.0f, fListMaxScroll);
            repaint();
            return true;
        }

        if (fPanning)
        {
            setScrollX(fScrollGrabValue - (x - fScrollGrabX));
            return true;
        }
        if (fSelectingText && fFocusedField >= 0)
        {
            focusedEdit().setCursor(fieldPosAt(fFocusedField, x), true);
            repaint();
            return true;
        }
        if (fListScrollDragging)
        {
            if (fListTrack.h > fListThumbH)
                fListScroll = std::clamp(fListGrabValue + (y - fListGrabY) * fListMaxScroll / (fListTrack.h - fListThumbH),
                                         0.0f, fListMaxScroll);
            repaint();
            return true;
        }
        if (fScrollDragging)
        {
            if (fScrollTrack.w > fScrollThumbW)
                setScrollX(fScrollGrabValue + (x - fScrollGrabX) * fMaxScrollX / (fScrollTrack.w - fScrollThumbW));
            return true;
        }

        if (fTreadleParam >= 0)
        {
            const float dy = fTreadleLastY - y;
            fTreadleLastY = y;
            fTreadleTravel += std::fabs(dy);
            const float range = fTreadleRange * ((ev.mod & kModifierShift) ? 10.0f : 1.0f);
            const uint32_t param = static_cast<uint32_t>(fTreadleParam);
            setNormalized(param, std::clamp(normalized(param) + dy / range, 0.0f, 1.0f), false);
            return true;
        }
        if (fNumberParam >= 0)
        {
            // a looper number: up or right for more (Shift for fine control)
            if (!fNumberMoved && std::hypot(x - fDragStartX, y - fDragStartY) < 3.0f)
                return true;
            const uint32_t param = static_cast<uint32_t>(fNumberParam);
            if (!std::exchange(fNumberMoved, true))
                editParameter(param, true);
            const GlobalParamSpec& spec = globalParamSpec(param);
            const float travel = looperNumberTravel(param) * ((ev.mod & kModifierShift) ? 4.0f : 1.0f);
            // (the position between two steps is kept, so slow drags add up)
            fDragStartValue = std::clamp(fDragStartValue + ((fDragStartY - y) + (x - fDragStartX)) / travel, spec.min, spec.max);
            fDragStartX = x;
            fDragStartY = y;
            const float value = std::round(fDragStartValue);
            if (value != fParams[param])
                setNormalized(param, (value - spec.min) / (spec.max - spec.min), false);
            return true;
        }
        if (fDragParam >= 0 && fFaceSliderTravel > 0.0f)
        {
            // a pedal's slider: the cap follows the mouse up and down (Shift for fine control)
            const float range = fFaceSliderTravel * ((ev.mod & kModifierShift) ? 10.0f : 1.0f);
            const float value = std::clamp(fDragStartValue + (fDragStartY - y) / range, 0.0f, 1.0f);
            setNormalized(static_cast<uint32_t>(fDragParam), value, false);
            fDragStartValue = value;
            fDragStartY = y;
            return true;
        }
        if (fDragParam >= 0 && fSliderRect.w > 0.0f)
        {
            setNormalized(static_cast<uint32_t>(fDragParam), std::clamp((x - fSliderRect.x) / fSliderRect.w, 0.0f, 1.0f),
                          false);
            return true;
        }
        if (fDragParam >= 0)
        {
            // 200 px for the full range, up or right; Shift for fine control
            const float range = (ev.mod & kModifierShift) ? 2000.0f : 200.0f;
            const bool tempo = fDragParam == static_cast<int>(kParamMetroTempo); // 2 px a BPM, in whole ones
            const float value = std::clamp(fDragStartValue + ((fDragStartY - y) + (x - fDragStartX))
                                                                 / (tempo ? range * 2.8f : range), 0.0f, 1.0f);
            setNormalized(static_cast<uint32_t>(fDragParam), tempo ? wholeTempo(value) : value, false);
            fDragStartValue = value;
            fDragStartX = x;
            fDragStartY = y;
            return true;
        }

        if (fPressTile >= 0 && (std::fabs(x - fPressX) > 6.0f || std::fabs(y - fPressY) > 6.0f))
            fDraggingTile = true;
        if (!fPressPreset.empty() && (std::fabs(x - fPressX) > 6.0f || std::fabs(y - fPressY) > 6.0f))
            fDraggingPreset = true;

        repaint();
        return fDraggingTile || fDraggingPreset;
    }

    bool onKeyboard(const KeyboardEvent& ev) override
    {
        if (!ev.press)
            return fFocusedField >= 0;

        // back and forward through the library list's folders, as in a file browser or web browser: Alt+Left/Right,
        // and Cmd+[ / Cmd+] on macOS (also with the search field focused, where they mean nothing else)
        const bool alt = (ev.mod & kModifierAlt) != 0, super = (ev.mod & kModifierSuper) != 0;
        if (((alt && (ev.key == kKeyLeft || ev.key == kKeyRight)) || (super && (ev.key == '[' || ev.key == ']')))
            && stepLibraryHistory(ev.key == kKeyRight || ev.key == ']'))
            return true;

        // Tab and Shift+Tab move between the text fields on screen, in the order they're drawn
        if (ev.key == kKeyTab && (fFocusedField >= 0 || fDialog != Dialog::None) && tabToField((ev.mod & kModifierShift) != 0))
            return true;

        if (fFocusedField >= 0)
        {
            TextEdit& edit = focusedEdit();
            const bool ctrl = (ev.mod & kModifierControl) != 0;
            const bool shift = (ev.mod & kModifierShift) != 0;
            if (ev.key == kKeyBackspace)
                edit.backspace(ctrl);
            else if (ev.key == kKeyDelete)
                edit.del(ctrl);
            else if (ev.key == kKeyLeft)
                edit.moveLeft(ctrl, shift);
            else if (ev.key == kKeyRight)
                edit.moveRight(ctrl, shift);
            else if (ev.key == kKeyHome)
                edit.moveHome(shift);
            else if (ev.key == kKeyEnd)
                edit.moveEnd(shift);
            else if (ev.key == kKeyEnter && fDialog == Dialog::SavePreset)
                confirmSavePreset();
            else if (ev.key == kKeyEnter && fDialog == Dialog::HumProfiles)
                requestHumProfileSave();
            else if (fDialog == Dialog::AddBlock && (ev.key == kKeyUp || ev.key == kKeyDown))
                movePick(0, ev.key == kKeyUp ? -1 : 1);
            else if (fDialog == Dialog::AddBlock && ev.key == kKeyEnter)
                commitPreview();
            else if (fFocusedField == kFieldPresetSearch && presetsKey(ev.key))
                return true;
            else if (fFocusedField == kFieldPresetSearch && ev.key == kKeyEscape && !edit.text.empty())
            {
                edit.selectAll(); // Esc empties the search first, then leaves it
                edit.deleteSelection();
            }
            else if (ev.key == kKeyEnter)
                blurField(true);
            else if (ev.key == kKeyEscape
                     && (fFocusedField == kFieldSearch || fDialog == Dialog::SavePreset || fDialog == Dialog::HumProfiles))
                closeDialog();
            else if (ev.key == kKeyEscape)
                blurField(false);
            else if (ctrl && (ev.key == 'a' || ev.key == 'A'))
                edit.selectAll();
            else if (ctrl && (ev.key == 'c' || ev.key == 'C'))
                copyText(edit.selectedText());
            else if (ctrl && (ev.key == 'x' || ev.key == 'X'))
            {
                copyText(edit.selectedText());
                edit.deleteSelection();
            }
            else if ((ctrl && (ev.key == 'v' || ev.key == 'V')) || (shift && ev.key == kKeyInsert))
                pasteInto(edit);
            else if (ctrl && (ev.key == 'u' || ev.key == 'U'))
            {
                edit.selectAll();
                edit.deleteSelection();
            }
            else
                return true; // characters arrive through onCharacterInput
            if (fFocusedField < 0)
                return true; // Enter or Escape left the field: its text is settled
            fFields[fFocusedField] = edit.text;
            if (fFocusedField == kFieldSearch || fFocusedField == kFieldPresetSearch)
                fListScroll = 0.0f;
            repaint();
            return true;
        }

        if (ev.key == kKeyEscape && fLearnParam >= 0)
        {
            cancelMidiLearn();
            return true;
        }
        if (ev.key == kKeyEscape && fDialog == Dialog::Presets && (fPresetMoving || fDraggingPreset))
        {
            fPresetMoving = fDraggingPreset = false;
            fPressPreset.clear();
            repaint();
            return true;
        }
        if (ev.key == kKeyEscape && !fLearnPreset.empty())
        {
            cancelPresetLearn();
            return true;
        }
        if (ev.key == kKeyEscape && fDialog != Dialog::None)
        {
            closeDialog();
            return true;
        }
        if (fDialog == Dialog::Samples && samplesKey(ev.key))
            return true;
        if (fDialog == Dialog::Presets && presetsKey(ev.key))
            return true;
        if (fDialog == Dialog::Tour && (ev.key == kKeyEnter || ev.key == kKeyRight || ev.key == kKeyLeft))
        {
            if (ev.key == kKeyLeft)
                goToTourStep(std::max(0, fTourStep - 1));
            else if (ev.key == kKeyEnter || fTourStep + 1 < kTourSteps)
                goToTourStep(fTourStep + 1);
            return true;
        }
        if (fDialog == Dialog::AddBlock)
        {
            switch (ev.key)
            {
            case kKeyUp:    movePick(0, -1); return true;
            case kKeyDown:  movePick(0, 1); return true;
            case kKeyLeft:  movePick(-1, 0); return true;
            case kKeyRight: movePick(1, 0); return true;
            case kKeyEnter: commitPreview(); return true;
            default:        break;
            }
        }
        // (not while Add Block may be previewing a block: the chain isn't settled)
        if (fDialog == Dialog::AddBlock)
            return false;
        if ((ev.mod & kModifierControl) && (ev.key == 'z' || ev.key == 'Z'))
        {
            if (ev.mod & kModifierShift)
                redo();
            else
                undo();
            return true;
        }
        if ((ev.mod & kModifierControl) && (ev.key == 'y' || ev.key == 'Y'))
        {
            redo();
            return true;
        }
        return fDialog == Dialog::None && metronomeKey(ev);
    }

    bool onCharacterInput(const CharacterInputEvent& ev) override
    {
        if (fFocusedField < 0)
            return false;
        // control characters (and Ctrl+key combinations) are handled in onKeyboard
        if (ev.character >= 32 && ev.character != 127)
        {
            // keys a VST3 host forwards (onKeyDown) come with the character but no string
            std::string str;
            if (ev.string[0] != '\0')
                str = ev.string;
            else
                appendUtf8(str, ev.character);
            TextEdit& edit = focusedEdit();
            edit.insert(str);
            fFields[fFocusedField] = edit.text;
            if (fFocusedField == kFieldSearch || fFocusedField == kFieldPresetSearch)
                fListScroll = 0.0f;
            repaint();
        }
        return true;
    }

    bool onScroll(const ScrollEvent& ev) override
    {
        if (fDialog == Dialog::Menu)
        {
            // the panel under the mouse scrolls: the menu itself or one of its submenus
            const float mx = static_cast<float>(ev.pos.getX() / uiScale());
            const float my = static_cast<float>(ev.pos.getY() / uiScale());
            for (size_t level = fMenuPanels.size(); level-- > 1;)
            {
                if (fMenuPanels[level].contains(mx, my) && level < fMenuScrolls.size())
                {
                    fMenuScrolls[level] = std::max(0.0f, fMenuScrolls[level] - static_cast<float>(ev.delta.getY()) * 40.0f);
                    repaint();
                    return true;
                }
            }
        }
        const float x = static_cast<float>(ev.pos.getX() / uiScale());
        const float y = static_cast<float>(ev.pos.getY() / uiScale());
        if (fDialog == Dialog::Presets && fPresetFolderPane.contains(x, y))
        {
            fPresetFolderScroll = std::max(0.0f, fPresetFolderScroll - static_cast<float>(ev.delta.getY()) * 40.0f);
            repaint();
            return true;
        }
        if (fDialog != Dialog::None && fDialog != Dialog::Pedal && fDialog != Dialog::Looper)
        {
            fListScroll = std::max(0.0f, fListScroll - static_cast<float>(ev.delta.getY()) * 40.0f);
            repaint();
            return true;
        }
        // the wheel turns knobs (the panel's, the image's and a global pedal's popup's), moves sliders (vertical on a
        // pedal's face, horizontal on the pages) and rocks treadles (up: toe down)
        if (const HitArea* hit = hitAt(x, y); hit && ev.delta.getY() != 0.0)
        {
            if (hit->kind == Hit::LooperNumber)
            {
                // a whole step a notch (a touchpad's parts of one add up)
                const auto now = std::chrono::steady_clock::now();
                if (hit->index != fScrollNumber || now - fScrollNumberAt > std::chrono::seconds(1))
                    fScrollNumberPart = 0.0f;
                fScrollNumber = hit->index;
                fScrollNumberAt = now;
                fScrollNumberPart += static_cast<float>(ev.delta.getY());
                const float steps = std::trunc(fScrollNumberPart);
                fScrollNumberPart -= steps;
                if (steps != 0.0f)
                    setValue(static_cast<uint32_t>(hit->index), std::round(fParams[hit->index]) + steps);
                return true;
            }
            int param = -1;
            if (hit->kind == Hit::Knob || hit->kind == Hit::FaceSlider || hit->kind == Hit::Slider)
                param = hit->index;
            else if (hit->kind == Hit::Treadle)
                param = static_cast<int>(hit->value);
            if (param >= 0)
            {
                showFretboard(static_cast<uint32_t>(param), hit->rect);
                scrollKnob(static_cast<uint32_t>(param), static_cast<float>(ev.delta.getY()), ev.mod & kModifierShift);
                return true;
            }
        }
        if (fDialog != Dialog::None) // a global pedal's popup, or the looper's: nothing under it scrolls
            return true;
        if (y < kChainTop || y > kChainTop + fLayout.height)
            return false;
        const float delta = static_cast<float>(ev.delta.getY() != 0.0 ? ev.delta.getY() : ev.delta.getX());
        setScrollX(fScrollX - delta * 40.0f);
        return true;
    }

    // The wheel over a knob turns it: 2% a notch, Shift for fine control. A burst of notches on one knob is one undo step
    void scrollKnob(uint32_t index, float notches, bool fine)
    {
        const auto now = std::chrono::steady_clock::now();
        if (isSlotParam(index) && (static_cast<int>(index) != fScrollKnob || now - fScrollKnobAt > std::chrono::seconds(1)))
            beginEdit();
        fScrollKnob = static_cast<int>(index);
        fScrollKnobAt = now;
        float step = fine ? 0.002f : 0.02f;
        if (isSlot(index))
            if (const ParamSpec* spec = slotSpec(index); spec && spec->scale == ParamScale::Stepped)
                step = 1.0f / (spec->max - spec->min); // a whole step a notch
        const bool tempo = index == kParamMetroTempo; // a BPM a notch
        if (tempo)
            step = 1.0f / tempoRange();
        const float value = std::clamp(normalized(index) + notches * step, 0.0f, 1.0f);
        setNormalized(index, tempo ? wholeTempo(value) : value, true);
    }

    static float tempoRange()
    {
        const GlobalParamSpec& spec = globalParamSpec(kParamMetroTempo);
        return spec.max - spec.min;
    }

    // The metronome's tempo, normalized, at the nearest whole BPM
    static float wholeTempo(float value) { return std::round(value * tempoRange()) / tempoRange(); }

    // Metronome shortcuts, while its panel is open (and so only while this window has the keyboard focus):
    // Space start/stop, Up/Down tempo (Shift: 5 BPM), T tap
    bool metronomeKey(const KeyboardEvent& ev)
    {
        if (!ev.press || !fMetroPanel)
            return false;
        const float step = (ev.mod & kModifierShift) ? 5.0f : 1.0f;
        switch (ev.key)
        {
        case kKeySpace:
            setValue(kParamMetronome, fParams[kParamMetronome] >= 0.5f ? 0.0f : 1.0f);
            return true;
        case kKeyUp:
        case kKeyRight:
            setValue(kParamMetroTempo, std::round(fParams[kParamMetroTempo]) + step);
            return true;
        case kKeyDown:
        case kKeyLeft:
            setValue(kParamMetroTempo, std::round(fParams[kParamMetroTempo]) - step);
            return true;
        case 't':
        case 'T':
            tap();
            return true;
        }
        return false;
    }

    void uiIdle() override
    {
        ++fIdleCount;
#ifdef _WIN32
        if (std::exchange(fRepaintLater, false))
            UI::repaint();
#endif
        if (fTouchPending)
            checkLongPress();
        for (HeldPeak& peak : fHeldPeaks)
            if (peak.expired(HeldPeak::Clock::now()))
                repaint();
        pollPhaseCheck();
        if (fShowFps)
            repaint(); // the readout itself counts frames, so keep drawing
        if (fMomentaryReleasePending && std::chrono::steady_clock::now() - fMomentaryPressedAt >= kMomentaryMinHold)
            releaseMomentary();
        if (fParams[kParamLooperWake] >= 0.5f
            && std::chrono::steady_clock::now() - fLooperWakeAt > std::chrono::milliseconds(250))
            setValue(kParamLooperWake, 0.0f);
        if (fLooperSavePending && std::chrono::steady_clock::now() - fLooperSaveAt > std::chrono::seconds(5))
        {
            fLooperSavePending = false;
            showToast("The loop couldn't be saved: the plugin didn't answer.");
        }
        if (fHumSavePending && std::chrono::steady_clock::now() - fHumSaveAt > std::chrono::seconds(5))
        {
            fHumSavePending = false;
            showToast(fHumSaveStack ? "The hum profile couldn't be stacked: the plugin didn't answer."
                                    : "The hum profile couldn't be saved: the plugin didn't answer.");
        }
        if (std::exchange(fHumDefaultTaken, false))
            showHumDefault();
        if (fRetiredLooper)
        {
            // a project's Looper block: its settings go to the global looper and the chain goes without it
            const LooperSettings settings = *std::exchange(fRetiredLooper, std::nullopt);
            for (int p = 0; p < kLooperParamCount; ++p)
                if (p != kLooperParamRecDub && p != kLooperParamPlayStop && p != kLooperParamClear && p != kLooperParamTap)
                    setValue(looperParam(p), settings[static_cast<size_t>(p)]);
            sendChain();
            showToast("The looper has moved to the top bar (∞); this project's Looper block settings went with it.");
        }
        if (fRetiredCapo)
        {
            // a project's Capo block: Retune takes its shift and the chain goes without it
            const CapoSettings settings = *std::exchange(fRetiredCapo, std::nullopt);
            for (const HostValue& value : retuneValues(settings))
                setHostParameter(value.param, value.value);
            sendChain();
            showToast("The Capo is Retune now, in the bottom bar; this project's Capo block setting went with it.");
        }
        if (fRetiredHum)
        {
            // a project's Hum Eliminator block: the global one takes its settings and hum, and the chain goes without it
            const RetiredPedal hum = *std::exchange(fRetiredHum, std::nullopt);
            for (const HostValue& value : hum.values)
                setHostParameter(value.param, value.value);
            sendChain();
            showToast("The Hum Eliminator is in the bottom bar now, for every preset; this project's went with it.");
        }
        if (fInstanceId != 0 && (fParams[kParamCapo] != 0.0f || fParams[kParamCapoFine] != 0.0f))
        {
            // a project from when the capo was two global knobs (2026-12-20): Retune takes them
            const CapoSettings settings { fParams[kParamCapo], fParams[kParamCapoFine] }; // Timbre at its default
            for (const HostValue& value : retuneValues(settings))
                setHostParameter(value.param, value.value);
            setHostParameter(kParamCapo, 0.0f);
            setHostParameter(kParamCapoFine, 0.0f);
        }
        if (std::exchange(fRetiredDrums, false))
        {
            sendChain();
            showToast("The Drum Trigger is gone: it was taken out of this project's chain.");
        }
        if (!fRetiredPolyChips.empty())
        {
            const std::vector<int> slots = std::exchange(fRetiredPolyChips, {});
            for (const BlockState& block : fChain.blocks)
            {
                if (std::find(slots.begin(), slots.end(), block.slot) == slots.end())
                    continue;
                for (int p = 0; p < kParamsPerSlot; ++p)
                    setHostParameter(slotParam(block.slot, p), block.params[p]);
            }
            sendChain();
            showToast("The Poly Chip is gone: this project's is a Chip Synth with Tracking set to Poly now.");
        }
        if (!fMigratedSlots.empty() && migrationReady())
        {
            // the host has the old blocks' unused values (0; -12 dB for NAM tone): the defaults first, then the chain
            // that turns them on
            const std::vector<MigratedSlot> migrated = std::exchange(fMigratedSlots, {});
            for (BlockState& block : fChain.blocks)
            {
                for (const MigratedSlot& done : migrated)
                {
                    if (done.slot != block.slot || block.typeId != done.migration->type->typeId)
                        continue;
                    // a changed list goes by what the host has (the chain's copy may be older); a host that never said
                    // leaves what migrateBlocks() made of the copy
                    const Migration& migration = *done.migration;
                    const bool told = fHostTold[slotParam(block.slot, 0)];
                    if (migration.remap != nullptr && told)
                        for (int p = 0; p < kParamsPerSlot; ++p)
                            block.params[p] = fParams[slotParam(block.slot, p)];
                    if (migration.remap == nullptr || told)
                        setMigratedDefaults(block, migration);
                    for (int p = 0; p < migration.type->numParams; ++p)
                        if (migration.remap != nullptr || (p >= migration.first && p <= migration.last))
                            setHostParameter(slotParam(block.slot, p), block.params[p]);
                }
            }
            fSavedChain = fChain;
            sendChain();
        }
        if (!fToast.empty() && std::chrono::steady_clock::now() - fToastAt > std::chrono::seconds(5))
            repaint();
        if (!fRescanNote.empty() && !showsRescanNote())
        {
            fRescanNote.clear();
            repaint();
        }
        if (std::optional<LibraryScanner::Result> result = fScanner.poll())
        {
            takeLibraries(std::move(*result));
            repaint();
        }
        if (fScanning != fScanner.busy())
        {
            fScanning = fScanner.busy();
            repaint();
        }
        pollFolderPicker();
        pollT3k();
        // give the host a moment to deliver a saved chain before deciding this is a new instance
        if (fDefaultPending && fInstanceId != 0 && std::chrono::steady_clock::now() - fOpenedAt > std::chrono::seconds(1))
            loadDefaultPreset();

        // Settings are shared by all instances: pick up changes made by another one
        const auto now = std::chrono::steady_clock::now();
        if (now - fSettingsCheckedAt > std::chrono::seconds(1))
        {
            fSettingsCheckedAt = now;
            const int64_t time = fileTime(Settings::defaultPath());
            if (time != fSettingsTime)
            {
                fSettingsTime = time;
                const Settings settings = Settings::load();
                const bool foldersChanged = settings.namDir != fSettings.namDir || settings.irDir != fSettings.irDir;
                fSettings = settings;
                applySettings();
                if (foldersChanged)
                    rescan();
                // seen and closed in another instance's window: it goes here too
                if (fDialog == Dialog::Tour && fTourByItself && fSettings.tourSeen)
                    closeDialog();
                repaint();
            }
            checkHumDefault();
            pollUpdateCheck();
        }

        // the metronome's beat pulse
        if (fParams[kParamMetronome] >= 0.5f || fMetroPanel)
            repaint();
        // the looper's page moves with the loop, and the top bar's dot shows its state
        if (fLooperPanel || looperReport().state != LooperState::Empty)
            repaint();

        // the tuner animates (needle easing)
        if (fParams[kParamTuner] >= 0.5f)
        {
            fTunerDisplay.tick(tunerClock());
            repaint();
        }

        // the fretboard goes a moment after its knob was let go, unless the mouse rests on it
        if (fFretboardParam >= 0 && !fFretboardHover && fDragParam != fFretboardParam && now >= fFretboardUntil)
        {
            fFretboardParam = -1;
            repaint();
        }
        // the hover help appears once the mouse has rested on a control
        if (fHelpKind >= 0 && !fHelpShown && now - fHelpSince >= kHelpDelay)
            repaint();

        if (audioRunning() != fAudioShownRunning)
        {
            fAudioShownRunning = !fAudioShownRunning;
            repaint();
        }

        // redraw once the grace period ends, so blocks that didn't start get marked
        if (fStatusPending && statusSettled())
        {
            fStatusPending = false;
            repaint();
        }
    }

private:
    // ---------------------------------------------------------------------------------------------------------------
    // Parameters

    // A block's parameter, normalized: a chain slot's or a global pedal's (isSlotParam() alone is the chain's)
    bool isSlot(uint32_t index) const { return isSlotParam(index) || isPedalParam(index); }

    // The block in a slot: the chain's, or for a global pedal's slot the pedal (fPedalBlocks)
    const BlockState* blockInSlot(int slot) const
    {
        if (isPedalSlot(slot))
            return &fPedalBlocks[static_cast<size_t>(slot - kMaxBlocks)];
        for (const BlockState& block : fChain.blocks)
        {
            if (block.slot == slot)
                return &block;
        }
        return nullptr;
    }

    const ParamSpec* slotSpec(uint32_t index) const
    {
        int param = -1;
        const int slot = slotOfParam(index, param);
        if (param < 0)
            return nullptr;
        if (const BlockState* block = blockInSlot(slot))
        {
            const BlockDescriptor* type = BlockRegistry::builtin().find(block->typeId);
            if (type == &kLaserWhammyBlockDescriptor && param < type->numParams)
                return &laserSpec(param, laserChoice(slot, kLaserWhammyParamSource)); // Sensitivity, or Threshold
            return type && param < type->numParams ? &type->params[param] : nullptr;
        }
        return nullptr;
    }

    float normalized(uint32_t index) const
    {
        if (isSlot(index))
            return fParams[index];
        const GlobalParamSpec& spec = globalParamSpec(index);
        return (fParams[index] - spec.min) / (spec.max - spec.min);
    }

    float defaultNormalized(uint32_t index) const
    {
        if (isPedalParam(index))
            return globalParamSpec(index).def; // a global pedal's: its type's
        if (isSlot(index))
        {
            // the user's own default for the block's type (Set as Default), else the type's
            int param = -1;
            const int block = indexOfSlot(slotOfParam(index, param));
            if (param >= 0 && block >= 0)
                if (const BlockDescriptor* type = BlockRegistry::builtin().find(fChain.blocks[block].typeId);
                    type && param < type->numParams)
                {
                    // an Auto Whammy's: the ones its mode comes with
                    const int slot = fChain.blocks[block].slot;
                    if (type == &kLaserWhammyBlockDescriptor)
                    {
                        const int source = laserChoice(slot, kLaserWhammyParamSource);
                        const std::optional<float> own = userDefault(*type, laserSpec(param, source));
                        return own ? *own : laserDefault(param, laserChoice(slot, kLaserWhammyParamMode), source);
                    }
                    return blockDefault(*type, param);
                }
            const ParamSpec* spec = slotSpec(index);
            return spec ? spec->toNormalized(spec->def) : 0.0f;
        }
        const GlobalParamSpec& spec = globalParamSpec(index);
        return (spec.def - spec.min) / (spec.max - spec.min);
    }

    // The user's own default for a control of a block type (Settings::blockDefaults), normalized
    std::optional<float> userDefault(const BlockDescriptor& type, const ParamSpec& spec) const
    {
        if (const auto defaults = fSettings.blockDefaults.find(type.typeId); defaults != fSettings.blockDefaults.end())
            if (const auto value = defaults->second.find(spec.name); value != defaults->second.end())
                return std::clamp(spec.toNormalized(value->second), 0.0f, 1.0f);
        return std::nullopt;
    }

    // Control `param` of a new block of `type`, normalized: the user's default (Settings::blockDefaults) or the type's
    float blockDefault(const BlockDescriptor& type, int param) const
    {
        if (&type == &kLaserWhammyBlockDescriptor)
        {
            // an Auto Whammy's Sensitivity is its Threshold with some Sources: by the Source and Mode it'll have
            const auto choice = [&](int p) {
                const ParamSpec& own = type.params[p];
                return static_cast<int>(own.toValue(userDefault(type, own).value_or(own.toNormalized(own.def))));
            };
            const int source = choice(kLaserWhammyParamSource);
            return userDefault(type, laserSpec(param, source)).value_or(laserDefault(param, choice(kLaserWhammyParamMode), source));
        }
        const ParamSpec& spec = type.params[param];
        return userDefault(type, spec).value_or(spec.toNormalized(spec.def));
    }

    bool hasBlockDefaults(const std::string& typeId) const { return fSettings.blockDefaults.count(typeId) != 0; }

    // Set as Default: block `index`'s values become what new blocks of its type start with (not the footswitch
    // actions, which are only ever pressed)
    void setBlockDefaults(int index)
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return;
        const BlockState& block = fChain.blocks[index];
        const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
        if (type == nullptr)
            return;
        std::map<std::string, float> values;
        for (int p = 0; p < type->numParams; ++p)
        {
            const ParamSpec& spec = *slotSpec(slotParam(block.slot, p));
            if (spec.scale != ParamScale::Momentary)
                values[spec.name] = spec.toValue(fParams[slotParam(block.slot, p)]);
        }
        updateSettings([&](Settings& settings) { settings.blockDefaults[type->typeId] = values; });
        showToast(std::string("New ") + type->displayName + " blocks start with these settings");
    }

    void clearBlockDefaults(const std::string& typeId)
    {
        updateSettings([&](Settings& settings) { settings.blockDefaults.erase(typeId); });
        if (const BlockDescriptor* type = BlockRegistry::builtin().find(typeId))
            showToast(std::string("New ") + type->displayName + " blocks start with the stock settings again");
    }

    void setNormalized(uint32_t index, float n, bool gesture)
    {
        if (isSlot(index))
            if (const ParamSpec* spec = slotSpec(index); spec && spec->scale == ParamScale::Stepped)
                n = spec->toNormalized(spec->toValue(n)); // whole steps (a drag keeps its own unsnapped position)
        float value = n;
        if (!isSlot(index))
        {
            const GlobalParamSpec& spec = globalParamSpec(index);
            value = spec.min + n * (spec.max - spec.min);
            if (index == looperParam(kLooperParamBpm))
                value = std::round(value); // the looper's tempo is whole BPM (its slider too)
        }
        watchLooperTap(index, value);
        if (gesture)
            editParameter(index, true);
        setHostParameter(index, value);
        if (gesture)
            editParameter(index, false);

        if (isSlotParam(index))
            syncChainValue(index, n);
        repaint();
    }

    // Whether the migrated blocks' values can go to the host: where a list changed (Migration::remap) the old values must
    // have come from it first. Hosts send them all as the window opens; one that hasn't in 3 seconds won't.
    bool migrationReady()
    {
        const auto now = std::chrono::steady_clock::now();
        if (!fMigrationSince)
            fMigrationSince = now;
        for (const MigratedSlot& done : fMigratedSlots)
            if (done.migration->remap != nullptr && !fHostTold[slotParam(done.slot, 0)]
                && now - *fMigrationSince < std::chrono::seconds(3))
                return false;
        fMigrationSince.reset();
        return true;
    }

    // A choice picked in its dropdown or with its arrows: one undo step
    void pickChoice(uint32_t index, const ParamSpec& spec, int choice)
    {
        beginEdit();
        int param = -1;
        const int slot = slotOfParam(index, param);
        const BlockState* const block = blockInSlot(slot);
        const bool laser = block && block->typeId == kLaserWhammyBlockDescriptor.typeId;
        const bool fromPick = laser && laserChoice(slot, kLaserWhammyParamSource) == kLaserSourcePick;
        setNormalized(index, spec.toNormalized(spec.min + static_cast<float>(choice)), true);
        if (!laser || (param != kLaserWhammyParamMode && param != kLaserWhammyParamSource))
            return;
        const bool toPick = laserChoice(slot, kLaserWhammyParamSource) == kLaserSourcePick;
        // the slot that's Pick's Threshold and the others' Sensitivity: what it held means nothing to the other
        if (toPick != fromPick)
        {
            const uint32_t shared = slotParam(slot, kLaserWhammyParamSensitivity);
            setNormalized(shared, defaultNormalized(shared), true);
        }
        if (!toPick)
            return;
        // an Auto Whammy's mode comes with the settings it's made for, where your picks play it: with the mode, or with
        // Source if they've never been set (a block from before them)
        if (param == kLaserWhammyParamSource)
            for (const int p : { kLaserWhammyParamWait, kLaserWhammyParamTime, kLaserWhammyParamDepth, kLaserWhammyParamRandom })
                if (const ParamSpec& own = kLaserWhammyBlockDescriptor.params[p];
                    std::fabs(fParams[slotParam(slot, p)] - own.toNormalized(own.def)) > 1e-4f)
                    return;
        for (const auto& [p, value] : laserModeSettings(laserChoice(slot, kLaserWhammyParamMode)))
            setNormalized(slotParam(slot, p), kLaserWhammyBlockDescriptor.params[p].toNormalized(value), true);
    }

    // An Auto Whammy's Mode or Source
    int laserChoice(int slot, int param) const
    {
        return static_cast<int>(kLaserWhammyBlockDescriptor.params[param].toValue(fParams[slotParam(slot, param)]));
    }

    // Keeps the chain's copy of a slot parameter (for presets and undo) in step with the host's value
    void syncChainValue(uint32_t index, float value)
    {
        const uint32_t offset = index - kSlotParamBase;
        const int slot = static_cast<int>(offset / kSlotParamCount);
        const int param = static_cast<int>(offset % kSlotParamCount) - 1;
        for (BlockState& block : fChain.blocks)
        {
            if (block.slot != slot)
                continue;
            if (param < 0)
                block.bypass = value >= 0.5f;
            else
                block.params[param] = value;
        }
    }

    // Sets a global parameter in its real units, as one gesture
    void setValue(uint32_t index, float value)
    {
        const GlobalParamSpec& spec = globalParamSpec(index);
        if (spec.flags & (kParamFlagInteger | kParamFlagToggle))
            value = std::round(value);
        setNormalized(index, (std::clamp(value, spec.min, spec.max) - spec.min) / (spec.max - spec.min), true);
        if (index == kParamMetroBeats || index == kParamMetroNoteValue)
            applyDefaultAccents();
    }

    int metroBeats() const { return std::clamp(static_cast<int>(fParams[kParamMetroBeats]), 1, 16); }
    int metroNoteValue() const { return kNoteValues[std::clamp(static_cast<int>(fParams[kParamMetroNoteValue]), 0, 3)]; }

    // Accents follow the grouping: the first beat accented, the first of every other group normal, the rest soft.
    // Without a grouping: the first beat accented, the rest normal.
    void applyGrouping(const std::vector<int>& groups)
    {
        const int beats = metroBeats();
        std::vector<int> levels(16, 2);
        levels[0] = 3;
        int sum = 0;
        for (const int g : groups)
            sum += g;
        if (!groups.empty() && sum == beats)
        {
            int beat = 0;
            for (size_t gi = 0; gi < groups.size(); ++gi)
            {
                for (int k = 0; k < groups[gi]; ++k)
                    levels[beat + k] = k == 0 ? (gi == 0 ? 3 : 2) : 1;
                beat += groups[gi];
            }
        }
        setValue(kParamMetroGrouping, static_cast<float>(groups.empty() || sum != beats ? 0 : maskFromGroups(groups)));
        for (int i = 0; i < 16; ++i)
            setValue(kParamMetroAccent1 + static_cast<uint32_t>(i), static_cast<float>(levels[i]));
    }

    void applyDefaultAccents() { applyGrouping(defaultGroups(metroBeats(), metroNoteValue())); }

    std::vector<int> currentGroups() const
    {
        const auto mask = static_cast<uint32_t>(fParams[kParamMetroGrouping]);
        return mask == 0 ? std::vector<int> {} : groupsFromMask(metroBeats(), mask);
    }

    // No grouping, and every split of the bar into 2s and 3s
    std::vector<std::vector<int>> allGroupings() const
    {
        std::vector<std::vector<int>> all { {} };
        std::vector<int> current;
        groupings(metroBeats(), current, all);
        return all;
    }

    void tap()
    {
        const auto now = std::chrono::steady_clock::now();
        fTapAt = now;
        if (const double bpm = fTapTempo.tap(std::chrono::duration<double>(now.time_since_epoch()).count()); bpm > 0.0)
            setValue(kParamMetroTempo, static_cast<float>(std::round(bpm)));
        repaint();
    }

    // The looper's Tap pressed (from its page or a MIDI footswitch: about to be written to the host as `value`): the
    // UI times the taps as the looper does, and sets the BPM control to the tempo tapped, so it shows it
    void watchLooperTap(uint32_t index, float value)
    {
        if (index != looperParam(kLooperParamTap) || value < 0.5f || fParams[index] >= 0.5f)
            return;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (const double bpm = fLooperTap.tap(seconds); bpm > 0.0)
        {
            const uint32_t bpmIndex = looperParam(kLooperParamBpm);
            const GlobalParamSpec& spec = globalParamSpec(bpmIndex);
            const float v = std::clamp(static_cast<float>(std::round(bpm)), spec.min, spec.max);
            editParameter(bpmIndex, true);
            setHostParameter(bpmIndex, v);
            editParameter(bpmIndex, false);
            fParams[bpmIndex] = v;
        }
    }

    static double tunerClock()
    {
        return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    bool tunerActive() const { return fTunerDisplay.active(tunerClock()); }

    void setHostParameter(uint32_t index, float value)
    {
        fParams[index] = value;
        setParameterValue(index, value);
    }

    void syncBypassToChain(uint32_t index)
    {
        for (BlockState& block : fChain.blocks)
        {
            if (slotBypassParam(block.slot) == index)
                block.bypass = fParams[index] >= 0.5f;
        }
    }

    std::string valueText(uint32_t index) const
    {
        char buf[32];
        if (index >= kParamLooperBase && index < kParamLooperEnd)
        {
            // the looper's: whole numbers, percent and ms without the global knobs' sign
            const int param = static_cast<int>(index - kParamLooperBase);
            const float v = fParams[index];
            if (param == kLooperParamLevel || param == kLooperParamFeedback || param == kLooperParamClick)
                std::snprintf(buf, sizeof(buf), "%.0f%%", v);
            else if (param == kLooperParamLatency)
                std::snprintf(buf, sizeof(buf), "%.0f ms", v);
            else if (param == kLooperParamReverse || param == kLooperParamHalf)
                return v >= 0.5f ? "On" : "Off";
            else
                std::snprintf(buf, sizeof(buf), "%.0f", v);
            return buf;
        }
        if (isSlot(index))
        {
            const ParamSpec* spec = slotSpec(index);
            if (!spec)
                return "";
            const float v = spec->toValue(fParams[index]);
            if (spec->scale == ParamScale::Toggle)
                return v >= 0.5f ? "On" : "Off";
            if (spec->scale == ParamScale::Choice && spec->choices)
                return spec->choices[static_cast<int>(v - spec->min)];
            int param = -1;
            const int slot = slotOfParam(index, param);
            if (slot == pedalSlot(kRetunePedal) && param == kRetuneParamShift)
            {
                // Retune: off at 0
                const int semitones = static_cast<int>(std::lround(v));
                if (semitones == 0)
                    return "Off";
                std::snprintf(buf, sizeof(buf), "%+d st", semitones);
                return buf;
            }
            const BlockState* block = blockInSlot(slot);
            const BlockDescriptor* type = block ? BlockRegistry::builtin().find(block->typeId) : nullptr;
            if (type && type->syncedParam == param && fParams[slotParam(slot, type->syncParam)] >= 0.5f)
                return type->syncedIsRate ? rateNoteName(rateNoteIndex(fParams[index])) : noteName(timeNoteIndex(fParams[index]));
            if (isNoteThreshold(*spec))
                return thresholdText(static_cast<int>(v));
            if (type == &kLaserWhammyBlockDescriptor && param == kLaserWhammyParamTime && v >= 1000.0f)
            {
                std::snprintf(buf, sizeof(buf), "%.2f s", v / 1000.0f);
                return buf;
            }
            if (type == &kLaserWhammyBlockDescriptor && param == kLaserWhammyParamRate
                && laserChoice(slot, kLaserWhammyParamSource) == kLaserSourcePick
                && laserMode(laserChoice(slot, kLaserWhammyParamMode)).move == LaserMove::Dips)
            {
                std::snprintf(buf, sizeof(buf), v > 2.0f ? "every %.2f s" : "every %.1f s", 1.0f / v); // the time between dips says more than Hz
                return buf;
            }
            if (std::strcmp(spec->name, "Dry Lows") == 0 && v <= spec->min * 1.01f)
                return "Off";
            if (spec->scale == ParamScale::Stepped)
            {
                std::snprintf(buf, sizeof(buf), "%.0f %s", v, spec->unit);
                return buf;
            }
            if (spec->unit[0] == ':')
            {
                std::snprintf(buf, sizeof(buf), "%.1f%s", v, spec->unit);
                return buf;
            }
            if (std::strcmp(spec->unit, "ms") == 0 && v > 0.0f && v < 10.0f)
            {
                std::snprintf(buf, sizeof(buf), "%.2f ms", v);
                return buf;
            }
            if (std::strcmp(spec->unit, "BPM") == 0)
                std::snprintf(buf, sizeof(buf), "%.0f BPM", v);
            else if (std::strcmp(spec->unit, "Hz") == 0 && v >= 1000.0f)
                std::snprintf(buf, sizeof(buf), "%.1f kHz", v / 1000.0f);
            else if (std::strcmp(spec->unit, "Hz") == 0 && v < 10.0f)
                std::snprintf(buf, sizeof(buf), "%.2f Hz", v); // LFO rates
            else
                std::snprintf(buf, sizeof(buf), "%.1f %s", v, spec->unit);
            return buf;
        }
        const float v = fParams[index];
        if (index == kParamMergeBalance)
        {
            // how far the other branch is turned down
            if (std::fabs(v) < 0.5f)
                return "A = B";
            std::snprintf(buf, sizeof(buf), v < 0 ? "B -%.0f%%" : "A -%.0f%%", std::fabs(v));
            return buf;
        }
        if (index == kParamMergePanA || index == kParamMergePanB)
        {
            if (std::fabs(v) < 0.5f)
                return "Center";
            std::snprintf(buf, sizeof(buf), v < 0 ? "L %.0f" : "R %.0f", std::fabs(v));
            return buf;
        }
        if (index == kParamMergeAlign)
        {
            // which branch is delayed
            if (std::fabs(v) < 0.005f)
                return "In time";
            std::snprintf(buf, sizeof(buf), v < 0 ? "A +%.2f ms" : "B +%.2f ms", std::fabs(v));
            return buf;
        }
        const GlobalParamSpec& spec = globalParamSpec(index);
        std::snprintf(buf, sizeof(buf), "%+.1f %s", v, spec.unit);
        return buf;
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Undo/redo, presets, MIDI learn, menus

    // Call before changing fChain, so the change can be undone
    void beginEdit() { fUndo.push(fChain); }

    void toggleBlockBypass(int block)
    {
        if (block >= kPedalIndexBase)
        {
            // a global pedal's footswitch (not an undo step: the pedals aren't in undo)
            const uint32_t index = slotBypassParam(pedalSlot(block - kPedalIndexBase));
            const bool turningOn = normalized(index) >= 0.5f;
            setNormalized(index, turningOn ? 0.0f : 1.0f, true);
            if (turningOn && block - kPedalIndexBase == kHumPedal && !fSettings.defaultHumProfile.empty() && !fHumDefaultReady)
                showToast("The default hum profile " + fSettings.defaultHumProfile + " is gone from the hum-profiles folder");
            return;
        }
        if (block < 0 || block >= static_cast<int>(fChain.blocks.size()))
            return;
        beginEdit();
        const uint32_t index = slotBypassParam(fChain.blocks[block].slot);
        setNormalized(index, normalized(index) >= 0.5f ? 0.0f : 1.0f, true);
        syncBypassToChain(index);
    }

    // Add Block, opened on the block's own category: the block picked there takes this one's place
    // The Images dialog for the block at `block`: its kind's library (amps, cabs or pedals) and its stock image
    void openImagesDialog(int block)
    {
        if (block < 0 || block >= static_cast<int>(fChain.blocks.size()))
            return;
        const BlockState& state = fChain.blocks[block];
        if (state.typeId == kIrBlockDescriptor.typeId || isNamPedal(state) || isNamAmp(state)
            || showsTypePedal(state))
        {
            // the built-in photos to pick from and the user's own, in one dialog (owner, 2026-10-31)
            openCabDialog(block);
            return;
        }
        fImagesBlock = blockRef(block);
        fImageKind = imageKindFor(state.typeId);
        fImageList = listUserImages(fImageKind);
        fImageDeleteArmed.clear();
        openDialog(Dialog::Images);
    }

    // The image chooser for the IR (or NAM pedal or amp) block at `block`: the built-in photos, and the user's own
    void openCabDialog(int block)
    {
        if (block < 0 || block >= static_cast<int>(fChain.blocks.size()))
            return;
        const BlockState& state = fChain.blocks[block];
        if (showsTypePedal(state))
            // a pedal type's rendered pedal, picked for the type (owner, 2026-12-09: alternates to choose from)
            openCabDialog(typePickKey(state.typeId), std::string(), PhotoKind::Pedal);
        else
            openCabDialog(state.config.value("hash", std::string()), state.config.value("path", std::string()),
                          isNamPedal(state) ? PhotoKind::Pedal : isNamAmp(state) ? PhotoKind::Amp : PhotoKind::Cab,
                          isNamAmp(state) && showsHalfStack(state));
        // for a block, the user's own images too (its kind's library)
        fImagesBlock = blockRef(block);
        fImageKind = imageKindFor(state.typeId);
        fImageList = listUserImages(fImageKind);
        fImageDeleteArmed.clear();
    }

    // The Cab Image dialog for an IR file (its content hash and path), or the Pedal Image dialog for a NAM pedal
    // capture; from Add Block, closing it goes back there
    void openCabDialog(const std::string& hash, const std::string& path, PhotoKind kind = PhotoKind::Cab,
                       bool stack = false)
    {
        fCabStack = stack;
        const bool pedal = kind != PhotoKind::Cab;
        fImagesBlock = {}; // from Add Block: a file, not a block (openCabDialog(int) sets it)
        fCabHash = hash;
        fCabPath = path;
        fCabKind = kind;
        fCabReturn = fDialog == Dialog::AddBlock ? Dialog::AddBlock : Dialog::None;
        fCabReturnScroll = fListScroll;
        // the current image's size starts open
        const std::string_view size = pedal ? std::string_view() : imageKind(cabImageFor(hash, path));
        const std::vector<std::string> sizes = cabSizes();
        for (size_t i = 0; i < fCabOpen.size(); ++i)
            fCabOpen[i] = i < sizes.size() && size == sizes[i];
        blurField(true);
        openDialog(Dialog::CabImages);
    }

    // A pedal block (not NAM or IR) showing a rendered pedal: its image is picked among them
    bool showsTypePedal(const BlockState& block) const
    {
        return block.typeId != kNamBlockDescriptor.typeId && block.typeId != kIrBlockDescriptor.typeId
            && !typePedalImageFor(block.typeId).empty();
    }

    // The cab sizes the Cab Image dialog has sections for, in the gear's look, and how many of them are bass cabs
    std::vector<std::string> cabSizes() const
    {
        std::vector<std::string> sizes;
        for (const char* size : kCabSizes)
            sizes.push_back(std::string("l") + size);
        return sizes;
    }
    static size_t bassCabSizes() { return kBassCabSizes; }

    const BlockState* imagesBlock() const
    {
        const int index = indexOf(fImagesBlock);
        return index >= 0 ? &fChain.blocks[static_cast<size_t>(index)] : nullptr;
    }

    // Shows block `index` with the user's image `id` ("" for its stock image); undoable, and saved with the chain
    void setBlockImage(int index, const std::string& id)
    {
        if (index < 0)
            return; // the dialog's block is gone (indexOf())
        beginEdit();
        fChain.blocks[index].image = id;
        sendChain();
    }

    // The file browser picked an image for the Images dialog's block: copy it into the library and use it
    void addImageFile(const std::string& filename)
    {
        fImageBrowseDir = pathToUtf8(pathFromUtf8(filename).parent_path());
        std::string error;
        const std::optional<std::string> id = importUserImage(fImageKind, filename, &error);
        if (!id)
        {
            showToast("Couldn't add the image: " + error);
            return;
        }
        const std::string path = userImagePath(fImageKind, *id);
        fImages.erase(path); // a deleted image's name may be used again, by other content
        if (image(path) == nullptr)
        {
            deleteUserImage(fImageKind, *id);
            showToast("Couldn't show " + fileStem(filename) + ": use a PNG, JPEG or WebP of up to 50 megapixels");
            return;
        }
        fImageList = listUserImages(fImageKind);
        if (const BlockState* block = imagesBlock(); block && block->image != *id)
            setBlockImage(indexOf(fImagesBlock), *id);
        closeDialog();
    }

    // The file browser picked an image to put next to the dialog's block's file: written there as its sidecar
    // ("My Amp.png" next to "My Amp.nam"; owner, 2026-12-07), so it shows wherever the file is used, and shown on the
    // block
    void addSidecarFile(const std::string& filename)
    {
        fImageBrowseDir = pathToUtf8(pathFromUtf8(filename).parent_path());
        const BlockState* block = imagesBlock();
        if (block == nullptr)
            return;
        const std::string file = block->config.value("path", std::string());
        const std::optional<std::string> bytes = readFile(pathFromUtf8(filename));
        if (!bytes)
        {
            showToast("Couldn't read " + fileStem(filename));
            return;
        }
        // decodes, before anything is written
        {
            RgbaImage decoded;
            const auto* data = reinterpret_cast<const uchar*>(bytes->data());
            const auto size = static_cast<uint>(bytes->size());
            if (!isUsableImage(*bytes) || !(isWebp(data, size) ? decodeWebp(data, size, decoded)
                                                                : decodeRaster(data, size, decoded)))
            {
                showToast("Couldn't show " + fileStem(filename) + ": use a PNG, JPEG or WebP of up to 50 megapixels");
                return;
            }
        }
        std::string error;
        const std::optional<std::string> written = writeSidecarImage(file, *bytes, &error);
        if (!written)
        {
            showToast("Couldn't put the image next to the file: " + error);
            return;
        }
        forgetSidecar(file);
        if (!block->image.empty())
            setBlockImage(indexOf(fImagesBlock), std::string());
        showToast("Saved " + pathToUtf8(pathFromUtf8(*written).filename()) + " next to " + fileStem(file));
        closeDialog();
    }

    void openReplaceDialog(int block)
    {
        fReplaceSlot = fChain.blocks[block].slot;
        const BlockDescriptor* type = BlockRegistry::builtin().find(fChain.blocks[block].typeId);
        if (type)
            fDialogCategory = type->category;
        openDialog(Dialog::AddBlock);
        // a NAM or IR block: its file's folder, with the file picked, so similar files are a click away (owner,
        // 2026-10-31)
        if (type == &kNamBlockDescriptor || type == &kIrBlockDescriptor)
        {
            const std::string path = fChain.blocks[block].config.value("path", std::string());
            const std::string hash = fChain.blocks[block].config.value("hash", std::string());
            const std::vector<LibraryEntry>& library = type == &kIrBlockDescriptor ? fIrLibrary : fNamLibrary;
            const LibraryEntry* found = nullptr;
            for (const LibraryEntry& entry : library)
                if (!path.empty() && entry.path == path)
                {
                    found = &entry;
                    break;
                }
            if (found == nullptr && !hash.empty())
                for (const LibraryEntry& entry : library)
                    if (entry.hash == hash)
                    {
                        found = &entry;
                        break;
                    }
            if (found != nullptr)
            {
                fFavoritesOnly = false;
                openLibraryDir(found->folder);
                fPickKey = "file:" + found->path;
                fScrollToPick = true;
            }
        }
    }

    // A chain from the host (a project) had a Looper block: the global looper takes its settings, and the DSP gets
    // the chain without it (in the idle callback, once the host is connected)
    void retireLoopersFromHost()
    {
        if (std::optional<LooperSettings> settings = retireLoopers(fChain))
        {
            fRetiredLooper = settings;
            fSavedChain = fChain;
        }
    }

    // A chain from the host had Capo blocks (removed): Retune takes the first one's shift, in the idle callback, and
    // the DSP gets the chain without them. The same for Hum Eliminator blocks (the global one takes the first one's
    // settings and hum).
    void retireCaposFromHost()
    {
        if (std::optional<CapoSettings> settings = retireCapos(fChain))
        {
            fRetiredCapo = settings;
            fSavedChain = fChain;
        }
        if (std::optional<RetiredPedal> hum = retireHumEliminators(fChain))
        {
            fPedalBlocks[kHumPedal].config = hum->config;
            fRetiredHum = std::move(hum);
            fSavedChain = fChain;
        }
        if (retireDrumTriggers(fChain))
        {
            fRetiredDrums = true;
            fSavedChain = fChain;
        }
    }

    // A chain from the DSP (the host's, or the exchange file's): the global pedals' configs are kept apart from fChain
    void takePedals()
    {
        for (int pedal = 0; pedal < kPedalCount; ++pedal)
        {
            nlohmann::json& config = fChain.pedals[static_cast<size_t>(pedal)];
            fPedalBlocks[static_cast<size_t>(pedal)].config = config.is_object() ? config : nlohmann::json::object();
            config = nullptr;
        }
        fHumDefaultTaken = fParams[kParamHumDefault] >= 1.0f; // (saved before it took its default)
    }

    // A chain from the host had Poly Chip blocks (removed): they're Chip Synths in Poly now, and the host gets their
    // controls and the DSP the chain in the idle callback
    void retirePolyChipsFromHost()
    {
        std::vector<int> slots = retirePolyChips(fChain);
        if (slots.empty())
            return;
        fRetiredPolyChips.insert(fRetiredPolyChips.end(), slots.begin(), slots.end());
        fSavedChain = fChain;
    }

    // Replaces the chain (undo, redo, presets): the host gets every block's values back. A preset's Looper block
    // is left out; the global looper keeps its own settings.
    void applyChain(ChainState chain, bool restoreLatches = false)
    {
        retireLoopers(chain);
        retirePolyChips(chain);
        retireDrumTriggers(chain);
        retireCapos(chain); // a preset's Capo: openPreset() has given its shift to Retune
        retireHumEliminators(chain); // ... and its Hum Eliminator its settings to the global one
        migrateBlocks(chain);
        fChain = std::move(chain);
        for (nlohmann::json& config : fChain.pedals)
            config = nullptr; // the global pedals stay as they are
        for (const BlockState& block : fChain.blocks)
        {
            setHostParameter(slotBypassParam(block.slot), block.bypass ? 1.0f : 0.0f);
            for (int p = 0; p < kParamsPerSlot; ++p)
                setHostParameter(slotParam(block.slot, p), block.params[p]);
        }
        if (fSelected >= static_cast<int>(fChain.blocks.size()))
            fSelected = static_cast<int>(fChain.blocks.size()) - 1;
        if (fSelected < 0 && !fChain.blocks.empty())
            fSelected = 0;
        sendChain(restoreLatches);
    }

    void undo()
    {
        if (std::optional<ChainState> state = fUndo.undo(fChain))
            applyChain(std::move(*state));
    }

    void redo()
    {
        if (std::optional<ChainState> state = fUndo.redo(fChain))
            applyChain(std::move(*state));
    }

    void removeBlock(int index)
    {
        beginEdit();
        takeOutBlock(index);
        if (fSelected >= static_cast<int>(fChain.blocks.size()))
            fSelected = static_cast<int>(fChain.blocks.size()) - 1;
        sendChain();
    }

    // Takes a block out of the chain with its MIDI mappings (they follow the block); no undo step or send
    void takeOutBlock(int index)
    {
        const int slot = fChain.blocks[index].slot;
        fChain.remove(index);
        fChain.clearMidiMappings(slotBypassParam(slot));
        for (int p = 0; p < kParamsPerSlot; ++p)
            fChain.clearMidiMappings(slotParam(slot, p));
    }

    void showToast(std::string message)
    {
        fToast = std::move(message);
        fToastAt = std::chrono::steady_clock::now();
        repaint();
    }

    std::string presetName() const
    {
        return fChain.preset.empty() ? "Untitled" : fileStem(fChain.preset);
    }

    bool presetModified() const { return fChain != fSavedChain; }

    Preset currentPreset() const
    {
        Preset preset;
        preset.chain = withLiveLatches(fChain);
        for (uint32_t index : presetGlobalParams())
            preset.globals[globalParamSpec(index).symbol] = fParams[index];
        return preset;
    }

    // Saves into the preset folder, without embedding the files (Export makes a copy with them)
    void savePreset(const std::string& path)
    {
        std::string error;
        if (!savePresetFile(path, currentPreset(), false, &error))
        {
            showToast("Couldn't save the preset: " + error);
            return;
        }
        fChain.preset = path;
        fSavedChain = fChain;
        updateSettings([&path](Settings& settings) { settings.addRecentPreset(path); });
        sendChain();
        showToast("Saved " + fileStem(path));
    }

    void exportPreset(const std::string& path)
    {
        std::string error;
        if (!savePresetFile(path, currentPreset(), fSettings.embedFiles, &error))
        {
            showToast("Couldn't export the preset: " + error);
            return;
        }
        showToast("Exported " + fileStem(path) + (fSettings.embedFiles ? " with its files" : ""));
    }

    // Save As: the dialog for a name and a folder in the preset folder
    void openSavePresetDialog()
    {
        const std::filesystem::path dir = presetsDir();
        fPresetFolders = listPresetFolders(dir);
        fFields[kFieldPresetName] = fChain.preset.empty() ? std::string() : fileStem(fChain.preset);
        fFields[kFieldPresetFolder].clear();
        if (!fChain.preset.empty() && !isBuiltinPreset(fChain.preset) && isInsideDir(dir, pathFromUtf8(fChain.preset)))
        {
            std::string folder = pathToUtf8(pathFromUtf8(fChain.preset).parent_path().lexically_relative(dir));
            std::replace(folder.begin(), folder.end(), '\\', '/');
            fFields[kFieldPresetFolder] = folder == "." ? std::string() : folder;
        }
        openDialog(Dialog::SavePreset);
        focusField(kFieldPresetName);
    }

    // Manage Presets' Rename (owner, 2026-11-08): the row's name becomes a text field; Enter or a click elsewhere
    // renames the file, Esc leaves it
    void startPresetRename(const std::string& path, const std::string& name)
    {
        fPresetDeleteArmed.clear();
        fPresetRenaming = path;
        fFields[kFieldPresetRename] = name;
        focusField(kFieldPresetRename);
        fEdit.selectAll();
        repaint();
    }

    // What's wrong with a name for a file or folder that can't be used. `text` may be folders with slashes between them.
    static std::string badNameText(const char* what, const std::string& text, const char* characters)
    {
        for (size_t pos = 0; pos <= text.size();)
        {
            const size_t end = std::min(text.find_first_of("/\\", pos), text.size());
            const size_t first = std::min(text.find_first_not_of(" \t", pos), end);
            const std::string part = text.substr(first, end - first);
            if (isWindowsDeviceName(part))
                return "Windows keeps the name " + part + " for itself: pick another";
            pos = end + 1;
        }
        return std::string(what) + " can't contain " + characters + " or end with a dot";
    }

    void commitPresetRename()
    {
        const std::string path = fPresetRenaming;
        if (path.empty())
            return;
        const std::string name = fFields[kFieldPresetRename];
        std::string renamed;
        switch (renamePreset(presetsDir(), path, name, &renamed))
        {
        case RenameResult::Renamed:
            break;
        case RenameResult::InvalidName:
            showToast(name.find_first_not_of(" \t") == std::string::npos
                          ? std::string("A preset needs a name: kept ") + fileStem(path)
                          : badNameText("Preset names", name, "< > : \" / \\ | ? *"));
            return;
        case RenameResult::Exists:
            showToast("There's already a preset called " + fileStem(name) + " in that folder");
            return;
        case RenameResult::Failed:
            showToast("Couldn't rename the preset " + fileStem(path));
            return;
        }
        if (renamed == path)
            return;
        presetFileMoved(path, renamed);
        showToast("Renamed to " + fileStem(renamed));
    }

    // A preset's file is at another path now (renamed or moved): everything that names it by its path follows it
    void presetFileMoved(const std::string& path, const std::string& now)
    {
        updateSettings([&path, &now](Settings& settings) {
            if (settings.defaultPreset == path)
                settings.defaultPreset = now;
            if (const int program = settings.programFor(path); program >= 0)
                settings.assignProgram(now, program); // takes it from the old path
            std::replace(settings.recentPresets.begin(), settings.recentPresets.end(), path, now);
        });
        if (fLearnPreset == path)
            fLearnPreset = now;
        if (fPresetPick == path)
            fPresetPick = now;
        for (PresetEntry& row : fPresetRows) // this frame's hits still point at them
        {
            if (row.path == path)
            {
                row.path = now;
                row.name = fileStem(now);
            }
        }
        refreshPresetList();
        if (fChain.preset == path)
        {
            fChain.preset = now;
            sendChain();
        }
    }

    // ---- Manage Presets (owner, 2026-12-25: three panes, picked from mockups): the folders, the presets in the one
    // shown, and the picked preset with what can be done to it

    void openPresetsDialog()
    {
        refreshPresetList();
        fPresetDeleteArmed.clear();
        fPresetRenaming.clear();
        fPresetClicked.clear();
        fPressPreset.clear();
        fDraggingPreset = fPresetMoving = fPresetNewFolder = false;
        fFields[kFieldPresetSearch].clear();
        fPresetFolderScroll = 0.0f;
        // on the open preset, in its folder; without one, on the user's own, or the built-in ones while they have none
        fPresetPick = fChain.preset;
        const auto find = [&](const std::vector<PresetEntry>& presets) {
            return std::find_if(presets.begin(), presets.end(), [&](const PresetEntry& p) { return p.path == fPresetPick; });
        };
        if (const auto own = find(fPresetList); own != fPresetList.end())
            fPresetPlace = { false, own->folder };
        else if (const auto builtin = find(builtinPresets()); builtin != builtinPresets().end())
            fPresetPlace = { true, builtin->folder };
        else if (fPresetList.empty())
            fPresetPlace = { true, builtinPresets().front().folder };
        else
            fPresetPlace = { false, fPresetList.front().folder };
        fPresetShowPick = fPresetShowPlace = true;
        openDialog(Dialog::Presets);
    }

    // Reads the preset folder again
    void refreshPresetList()
    {
        fPresetList = listPresets(presetsDir());
        fPresetFolders = listPresetFolders(presetsDir());
        fPresetPreviewPath.clear();
        fPresetPreview.reset();
    }

    void showPresetPlace(const PresetPlace& place)
    {
        cancelPresetLearn();
        fPresetPlace = place;
        fPresetPick.clear(); // drawPresetsDialog() picks the open preset if it's here, else the first
        fFields[kFieldPresetSearch].clear();
        fListScroll = 0.0f;
        fPresetShowPick = true;
        repaint();
    }

    void pickPreset(const std::string& path)
    {
        if (path != fPresetPick)
            cancelPresetLearn();
        fPresetPick = path;
        repaint();
    }

    void loadPickedPreset()
    {
        const std::string path = fPresetPick;
        if (path.empty())
            return;
        closeDialog();
        openPreset(path);
    }

    // The preset listed after this one, or before it if it's the last; "" if it's the only one
    std::string presetBeside(const std::string& path) const
    {
        for (size_t i = 0; i < fPresetRows.size(); ++i)
        {
            if (fPresetRows[i].path == path)
                return i + 1 < fPresetRows.size() ? fPresetRows[i + 1].path : i > 0 ? fPresetRows[i - 1].path : std::string();
        }
        return {};
    }

    void movePickedPreset(const std::string& path, const std::string& folder)
    {
        const std::string name = fileStem(path), where = folder.empty() ? std::string(kPresetTopLevel) : folder;
        std::string moved;
        switch (movePreset(presetsDir(), path, folder, &moved))
        {
        case RenameResult::Renamed:
            break;
        case RenameResult::Exists:
            showToast("There's already a preset called " + name + " in " + where);
            return;
        default:
            showToast("Couldn't move the preset " + name);
            refreshPresetList(); // the folder may be gone
            return;
        }
        if (moved == path)
            return;
        // the next one is picked, so several can be sorted one after another (a search still lists the one moved)
        const std::string next = fFields[kFieldPresetSearch].empty() ? presetBeside(path) : moved;
        presetFileMoved(path, moved);
        fPresetPick = next;
        showToast("Moved " + name + " to " + where);
    }

    void commitPresetNewFolder()
    {
        std::string text = fFields[kFieldPresetNewFolder];
        const std::string inside = fPresetPlace.builtin || fPresetPlace.folder.empty() ? std::string() : fPresetPlace.folder + "/";
        if (text == inside || text.find_first_not_of(" \t/") == std::string::npos)
            return; // nothing typed
        const std::optional<std::string> folder = createPresetFolder(presetsDir(), text);
        if (!folder)
        {
            showToast(presetPath(presetsDir(), text, "preset")
                          ? std::string("Couldn't make the folder ") + text
                          : badNameText("Folder names", text, "< > : \" \\ | ? *"));
            return;
        }
        refreshPresetList();
        showPresetPlace({ false, *folder });
        fPresetShowPlace = true;
    }

    // Up and down pick another preset, Enter loads it (in the search field too)
    bool presetsKey(uint key)
    {
        if (key == kKeyEnter)
        {
            loadPickedPreset();
            return true;
        }
        if (key != kKeyUp && key != kKeyDown)
            return false;
        const auto at = std::find_if(fPresetRows.begin(), fPresetRows.end(),
                                     [&](const PresetEntry& row) { return row.path == fPresetPick; });
        const int n = static_cast<int>(fPresetRows.size());
        if (n > 0)
        {
            const int i = at == fPresetRows.end() ? 0 : static_cast<int>(at - fPresetRows.begin()) + (key == kKeyUp ? -1 : 1);
            fPresetDeleteArmed.clear();
            fPresetMoving = false;
            pickPreset(fPresetRows[static_cast<size_t>(std::clamp(i, 0, n - 1))].path);
            fPresetShowPick = true;
        }
        return true;
    }

    void confirmSavePreset()
    {
        const std::optional<std::filesystem::path> path =
            presetPath(presetsDir(), fFields[kFieldPresetFolder], fFields[kFieldPresetName]);
        if (!path)
            return; // the dialog says what's wrong
        closeDialog();
        savePreset(pathToUtf8(*path));
    }

    // New plugin instances load the default preset (startupPreset(): the user's, else the first built-in one). The UI does it, since presets set host
    // parameters: once it knows the instance, if the host gave it no chain (a new instance rather than a saved one).
    void loadDefaultPreset()
    {
        fDefaultPending = false;
        const std::string path = startupPreset(fSettings.defaultPreset);
        const std::optional<std::string> exchange = readLatestChain(fInstanceId);
        if (fGotChainState || !fChain.blocks.empty() || fChain.split
            || (exchange && !exchange->empty()))
            return;
        openPreset(path, false);
        fUndo.clear(); // the starting point, not an edit
    }

    // (quiet: no "Opened" toast, for the default preset a new instance starts with; owner, 2026-12-21: it hid knobs)
    void openPreset(const std::string& path, bool announce = true)
    {
        std::string error;
        std::optional<LoadedPreset> loaded = loadPresetFile(path, [this](const std::string& hash) {
            for (const auto* library : { &fNamLibrary, &fIrLibrary })
            {
                for (const LibraryEntry& entry : *library)
                {
                    if (entry.hash == hash)
                        return entry.path;
                }
            }
            return std::string();
        }, &error);
        std::optional<CapoSettings> capo;
        std::optional<RetiredPedal> hum;
        if (loaded)
        {
            retirePolyChips(loaded->preset.chain);
            retireDrumTriggers(loaded->preset.chain);
            capo = retireCapos(loaded->preset.chain); // a preset from before the global capo, with a Capo block
            hum = retireHumEliminators(loaded->preset.chain); // ... or before the global Hum Eliminator, with one
        }
        if (!loaded || !loaded->preset.chain.validate(BlockRegistry::builtin(), &error))
        {
            showToast("Couldn't open the preset: " + error);
            return;
        }

        beginEdit();
        if (capo)
            for (const HostValue& value : retuneValues(*capo))
                setHostParameter(value.param, value.value);
        if (hum)
        {
            for (const HostValue& value : hum->values)
                setHostParameter(value.param, value.value);
            fPedalBlocks[kHumPedal].config = hum->config;
        }
        for (uint32_t index : presetGlobalParams())
        {
            // values a preset doesn't have (older presets have no merge settings) go back to their defaults
            const GlobalParamSpec& spec = globalParamSpec(index);
            const auto it = loaded->preset.globals.find(spec.symbol);
            setHostParameter(index, it != loaded->preset.globals.end() ? it->second : spec.def);
        }
        fSelected = loaded->preset.chain.blocks.empty() ? -1 : 0;
        fMergeSelected = false;
        applyChain(loaded->preset.chain, true);
        selectAmp();
        fSavedChain = fChain;
        if (!isBuiltinPreset(path))
            updateSettings([&path](Settings& settings) { settings.addRecentPreset(path); });

        const auto missing = std::count(loaded->sources.begin(), loaded->sources.end(), FileSource::Missing);
        if (missing > 0)
            showToast(std::to_string(missing) + (missing == 1 ? " file is" : " files are")
                      + " missing. Select the grayed-out block to locate it.");
        else if (announce)
            showToast("Opened " + presetName());
    }

    // A preset opened: its amp is selected (owner, 2026-12-21: the most defining part of a preset, so it's in
    // front), the first NAM block that captures an amp (with or without its cab), else the first NAM block, else the
    // first block
    void selectAmp()
    {
        if (const int amp = ampIn(fChain.blocks); amp >= 0)
            fSelected = amp;
    }

    // Where the amp is in a chain: the first NAM block that says it's an amp, else the first NAM block, else -1
    int ampIn(const std::vector<BlockState>& blocks) const
    {
        int firstNam = -1;
        for (int i = 0; i < static_cast<int>(blocks.size()); ++i)
        {
            const BlockState& block = blocks[static_cast<size_t>(i)];
            if (block.typeId != kNamBlockDescriptor.typeId)
                continue;
            const NamGear gear = namGear(namFileInfo(block).gearType, block.config.value("path", std::string()));
            if (gear == NamGear::Amp || gear == NamGear::AmpCab)
                return i;
            if (firstNam < 0)
                firstNam = i;
        }
        return firstNam;
    }

    void newPreset()
    {
        beginEdit();
        for (uint32_t index : presetGlobalParams())
            setHostParameter(index, globalParamSpec(index).def);
        ChainState empty;
        applyChain(empty);
        fSavedChain = fChain;
        fSelected = -1;
        fMergeSelected = false;
    }

    // A library file with the same content as a block's (missing) file
    const LibraryEntry* libraryMatch(const BlockState& block) const
    {
        const std::string hash = block.config.value("hash", std::string());
        if (hash.empty())
            return nullptr;
        const std::vector<LibraryEntry>& library =
            block.typeId == kIrBlockDescriptor.typeId ? fIrLibrary : fNamLibrary;
        for (const LibraryEntry& entry : library)
        {
            if (entry.hash == hash)
                return &entry;
        }
        return nullptr;
    }

    // What a NAM block's file says about itself: from the library scan, else read once and kept
    const NamFileInfo& namFileInfo(const BlockState& block) const
    {
        static const NamFileInfo kNone;
        const std::string path = block.config.value("path", std::string());
        if (block.typeId != kNamBlockDescriptor.typeId || path.empty())
            return kNone;
        if (const auto it = fNamInfo.find(path); it != fNamInfo.end())
            return it->second;
        NamFileInfo info;
        const auto entry = std::find_if(fNamLibrary.begin(), fNamLibrary.end(),
                                        [&](const LibraryEntry& e) { return e.path == path; });
        if (entry != fNamLibrary.end())
            info = { entry->info, entry->gearType, entry->arch, entry->sampleRate, entry->hasLoudness };
        else if (!fileExists(path))
            return kNone; // not kept: it may be located or put back
        else if (const std::optional<std::string> bytes = readLibraryFile(path))
            info = describeNamFile(*bytes);
        return fNamInfo.emplace(path, std::move(info)).first->second;
    }

    // The rate a NAM model was trained at, and whether the block converts to it ("48 kHz (converted from 96 kHz)"):
    // the DSP runs a model at its own rate (NamBlock.cpp, updateRates()), except linear models, which adapt
    // The Sampler's line under its name: the sample, how long it is, and the note it's at (or that it has none)
    std::string samplerText(const std::string& path)
    {
        if (path.empty())
            return "No sample yet: click Sample… and choose a sound file";
        auto it = fSamplerSamples.find(path);
        if (it == fSamplerSamples.end())
            it = fSamplerSamples.emplace(path, loadSamplerSample(path)).first; // once per file (read here)
        const std::shared_ptr<const SamplerSample>& sample = it->second;
        const std::string file = fileStem(path);
        if (!sample)
            return "Can't read " + file + " (missing, or not WAV, AIFF, FLAC or MP3)";
        char text[200];
        if (sample->hz > 0.0)
            std::snprintf(text, sizeof(text), "%s  ·  %.1f s  ·  found %s (%.1f Hz)", file.c_str(), sample->seconds,
                          noteName(sample->hz).c_str(), sample->hz);
        else
            std::snprintf(text, sizeof(text), "%s  ·  %.1f s  ·  no clear pitch: played as C3", file.c_str(),
                          sample->seconds);
        return text;
    }

    std::string namRateText(const NamFileInfo& nam) const
    {
        if (nam.sampleRate <= 0)
            return "";
        auto khz = [](double hz) {
            char text[32];
            if (std::fmod(hz, 1000.0) == 0.0)
                std::snprintf(text, sizeof(text), "%.0f kHz", hz / 1000.0);
            else
                std::snprintf(text, sizeof(text), "%.1f kHz", hz / 1000.0);
            return std::string(text);
        };
        const long host = std::lround(getSampleRate());
        if (host <= 0 || host == nam.sampleRate || nam.arch == "Linear")
            return khz(nam.sampleRate);
        return khz(nam.sampleRate) + " (converted from " + khz(static_cast<double>(host)) + ")";
    }

    // "Amp Head · A1 Standard": a NAM model's gear type and architecture, either of them if only one is known
    static std::string namTypeText(const std::string& gearType, const std::string& path, const std::string& arch,
                                   const char* separator = "  ·  ")
    {
        const std::string gear = namGearName(namGear(gearType, path));
        return gear.empty() || arch.empty() ? gear + arch : gear + separator + arch;
    }

    // A NAM block whose model doesn't fit the cabs after it: an amp without its cab and no cab after it on every
    // path, or an amp with its cab and another cab after it (an IR, or a NAM cabinet). Bypassed blocks don't count.
    enum class CabProblem { None, NoCab, TwoCabs };

    CabProblem cabProblem(int index) const
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return CabProblem::None;
        const BlockState& block = fChain.blocks[index];
        if (fParams[slotBypassParam(block.slot)] >= 0.5f)
            return CabProblem::None;
        const NamGear gear = namGear(namFileInfo(block).gearType, block.config.value("path", std::string()));
        if (gear != NamGear::Amp && gear != NamGear::AmpCab)
            return CabProblem::None;

        // whether any of `indices` after `index` is a cab
        auto cabIn = [&](Section section) {
            for (const int i : fChain.sectionIndices(section))
            {
                const BlockState& other = fChain.blocks[i];
                if (i <= index || fParams[slotBypassParam(other.slot)] >= 0.5f)
                    continue;
                if (other.typeId == kIrBlockDescriptor.typeId ||
                    namGear(namFileInfo(other).gearType, other.config.value("path", std::string())) == NamGear::Cab)
                    return true;
            }
            return false;
        };
        bool any = false, every = false; // a cab after it on some path, on every path
        switch (fChain.sectionOf(index))
        {
        case Section::Pre: {
            const bool pre = cabIn(Section::Pre), post = cabIn(Section::Post);
            const bool a = fChain.split && cabIn(Section::A), b = fChain.split && cabIn(Section::B);
            any = pre || post || a || b;
            every = pre || post || (a && b);
            break;
        }
        case Section::A:
        case Section::B:
            any = every = cabIn(fChain.sectionOf(index)) || cabIn(Section::Post);
            break;
        case Section::Post:
            any = every = cabIn(Section::Post);
            break;
        }
        if (gear == NamGear::AmpCab && any)
            return CabProblem::TwoCabs;
        if (gear == NamGear::Amp && !every)
            return CabProblem::NoCab;
        return CabProblem::None;
    }

    // A small warning sign: a triangle with "!", centred at (cx, cy)
    // A NAM block whose model gives no loudness while Normalize is on: Normalize can't level it (NamBlock.cpp plays
    // such models at their own level), so the tile and panel say so
    bool lacksLoudness(const BlockState& block) const
    {
        if (block.typeId != kNamBlockDescriptor.typeId)
            return false;
        if (fParams[slotParam(block.slot, kNamParamNormalize)] < 0.5f)
            return false;
        const NamFileInfo& nam = namFileInfo(block);
        return !nam.arch.empty() && !nam.hasLoudness; // arch: the file was read
    }

    // "dB" in a small amber outline, centred at (cx, cy)
    void drawNoLoudnessBadge(float cx, float cy)
    {
        beginPath();
        roundedRect(cx - 9.0f, cy - 6.0f, 18.0f, 12.0f, 3.0f);
        fillColor(theme::isLight() ? theme::popupFill : Color(0x00, 0x00, 0x00, 0.6f));
        fill();
        strokeColor(theme::warn);
        strokeWidth(1.2f);
        stroke();
        label(cx, cy + 0.5f, "dB", theme::warn, 7.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    void drawWarningSign(float cx, float cy, float r)
    {
        beginPath();
        moveTo(cx, cy - r);
        lineTo(cx + r * 1.1f, cy + r * 0.8f);
        lineTo(cx - r * 1.1f, cy + r * 0.8f);
        closePath();
        fillColor(theme::isLight() ? theme::popupFill : Color(0x00, 0x00, 0x00, 0.6f));
        fill();
        strokeColor(theme::warn);
        strokeWidth(1.2f);
        lineJoin(ROUND);
        stroke();
        beginPath();
        moveTo(cx, cy - r * 0.4f);
        lineTo(cx, cy + r * 0.2f);
        lineCap(ROUND);
        stroke();
        beginPath();
        circle(cx, cy + r * 0.48f, 0.9f);
        fillColor(theme::warn);
        fill();
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // ---- Hum Eliminator profiles (owner, 2026-12-20: "I save one and call it 'Boden 7 Neck'"; state/HumProfiles.*):
    // what a block has learnt, saved under a name in hum-profiles/ in the config dir and loaded into any Hum
    // Eliminator. Saving asks the DSP for what the block has learnt (Learnt Export), which it writes to
    // learntExportFile(); loading puts the profile's learnt in the block's config with a new kProfileStampKey, so the
    // engine makes the block again and it takes the profile (and Mains is set to the profile's).

    // (owner, 2026-12-21: the Hum Eliminator is a global pedal, so its profiles are the global one's)
    nlohmann::json& humConfig()
    {
        nlohmann::json& config = fPedalBlocks[kHumPedal].config;
        if (!config.is_object())
            config = nlohmann::json::object();
        return config;
    }

    // The profile the global Hum Eliminator's hum came from (its config's kProfileKey), "" if none
    std::string humProfile() const
    {
        const nlohmann::json& config = fPedalBlocks[kHumPedal].config;
        if (!config.is_object())
            return {};
        const auto it = config.find(kProfileKey);
        return it != config.end() && it->is_string() ? it->get<std::string>() : std::string();
    }

    // The saved profiles, and how many hums each holds
    void refreshHumProfiles()
    {
        fHumProfiles = listHumProfiles(humProfilesDir());
        fHumProfileLayers.clear();
        for (const HumProfileEntry& entry : fHumProfiles)
        {
            const std::optional<std::string> text = readFile(pathFromUtf8(entry.path));
            const std::optional<nlohmann::json> learnt = text ? decodeHumProfile(*text) : std::nullopt;
            fHumProfileLayers.push_back(learnt ? humProfileLayers(*learnt) : 0);
        }
    }

    // The default profile (owner, 2026-12-24; Settings::defaultHumProfile): the DSP takes it by itself whenever the
    // pedal is switched on (Engine::setHumDefault()), however that's done, and says so in kParamHumDefault. Here: is
    // its file there?
    void checkHumDefault()
    {
        const std::optional<std::filesystem::path> file = humProfilePath(humProfilesDir(), fSettings.defaultHumProfile);
        const bool ready = file && fileExists(pathToUtf8(*file));
        if (std::exchange(fHumDefaultReady, ready) != ready)
            repaint();
    }

    // Makes the profile called `name` the default, or "" for none: then the pedal learns each time it's switched on
    // again, so Learning goes back to Auto if it's on Hold for the default's sake
    void setHumDefault(const std::string& name)
    {
        if (name.empty() && fParams[kParamHumDefault] >= 1.0f)
            setNormalized(slotParam(pedalSlot(kHumPedal), kHumParamLearning), 0.0f, true);
        updateSettings([&name](Settings& settings) { settings.defaultHumProfile = name; });
        checkHumDefault();
    }

    // The pedal holds its default profile, taken when it was switched on: the pedal shows its name, and Mains and
    // Learning (Hold) follow, as when a profile is loaded by hand. (Nothing's sent to the DSP but those two: it has the
    // profile. In VST3 it has set them already.)
    void showHumDefault()
    {
        const std::string name = humProfileWithId(humProfilesDir(), static_cast<int>(fParams[kParamHumDefault]));
        if (name.empty())
            return;
        const std::optional<nlohmann::json> learnt = readHumProfile(humProfilesDir(), name);
        if (!learnt)
            return;
        nlohmann::json& config = humConfig();
        config[kLearntKey] = *learnt;
        config[kProfileKey] = name;
        fHumRelearned = false;
        const int slot = pedalSlot(kHumPedal);
        const float mains = humProfileMains(*learnt) == 50.0 ? 1.0f : 0.0f;
        if (fParams[slotParam(slot, kHumParamMains)] != mains)
            setNormalized(slotParam(slot, kHumParamMains), mains, true);
        if (fParams[slotParam(slot, kHumParamLearning)] < 0.5f)
            setNormalized(slotParam(slot, kHumParamLearning), 1.0f, true);
        repaint();
    }

    // The pedal will hold its default profile any moment: it's off, or was switched on just now
    bool humDefaultComing()
    {
        const bool on = fParams[slotBypassParam(pedalSlot(kHumPedal))] < 0.5f;
        const auto now = std::chrono::steady_clock::now();
        if (on && !fHumWasOn)
            fHumOnAt = now;
        fHumWasOn = on;
        return fHumDefaultReady && (!on || now - fHumOnAt < kHumDefaultWait);
    }

    // How many hums the global Hum Eliminator's profile holds (1 unless stacked), 0 if it has none
    int humLayers() const
    {
        const nlohmann::json& config = fPedalBlocks[kHumPedal].config;
        if (!config.is_object())
            return 0;
        const auto it = config.find(kLearntKey);
        return it != config.end() ? humProfileLayers(*it) : 0;
    }

    void openHumProfiles()
    {
        refreshHumProfiles();
        fHumDeleteArmed.clear();
        fFields[kFieldHumProfileName] = humProfile();
        openDialog(Dialog::HumProfiles);
        focusField(kFieldHumProfileName);
        fEdit.selectAll();
    }

    // A profile into the global Hum Eliminator (not an undo step: the global pedals aren't in undo)
    void loadHumProfile(const HumProfileEntry& entry)
    {
        const std::optional<std::string> text = readFile(pathFromUtf8(entry.path));
        const std::optional<nlohmann::json> learnt = text ? decodeHumProfile(*text) : std::nullopt;
        if (!learnt)
        {
            showToast("Couldn't read the hum profile " + entry.name + ": it isn't a Lunar Rig hum profile");
            return;
        }
        takeHumLearnt(*learnt, entry.name);
        const int layers = humProfileLayers(*learnt);
        showToast(layers > 1 ? "Loaded the hum profile " + entry.name + " (" + std::to_string(layers) + " hums)"
                             : "Loaded the hum profile " + entry.name);
        repaint();
    }

    // A profile's learnt into the global Hum Eliminator, under its name: a new kProfileStampKey makes the engine make
    // the block again, so it takes it
    void takeHumLearnt(const nlohmann::json& learnt, const std::string& name)
    {
        nlohmann::json& config = humConfig();
        const int stamp = jsonInt<int>(config, kProfileStampKey, 0);
        config[kLearntKey] = learnt;
        config[kProfileKey] = name;
        config[kProfileStampKey] = stamp >= 1000000 ? 1 : stamp + 1;
        // picked by hand, it stays when the pedal is switched off and on, until the plugin is opened again; the default
        // is taken from its file each time
        if (name == fSettings.defaultHumProfile)
            config.erase(kProfileSessionKey);
        else
            config[kProfileSessionKey] = fInstanceId;
        fHumRelearned = false;
        const int slot = pedalSlot(kHumPedal);
        // a profile is for the mains it was learned at: the block ignores one for the other
        if (const double mains = humProfileMains(learnt); mains > 0.0)
            setNormalized(slotParam(slot, kHumParamMains), mains == 50.0 ? 1.0f : 0.0f, true);
        // and kept as saved (owner, 2026-12-20): Hold, so nothing between notes changes it; Learn retrains
        setNormalized(slotParam(slot, kHumParamLearning), 1.0f, true);
        sendChain();
        fFields[kFieldHumProfileName] = name;
        if (fFocusedField == kFieldHumProfileName)
            fEdit.setText(name);
    }

    // The arrows beside Profile…: the profile before or after the current one, by name
    void stepHumProfile(int delta)
    {
        const std::vector<HumProfileEntry> profiles = listHumProfiles(humProfilesDir());
        if (profiles.empty())
        {
            showToast("No hum profiles saved yet: click Profile… to save one");
            return;
        }
        const std::string current = humProfile();
        const auto it = std::find_if(profiles.begin(), profiles.end(),
                                     [&](const HumProfileEntry& e) { return e.name == current; });
        const int n = static_cast<int>(profiles.size());
        int next = delta > 0 ? 0 : n - 1;
        if (it != profiles.end())
            next = (static_cast<int>(it - profiles.begin()) + (delta > 0 ? 1 : -1) + n) % n;
        loadHumProfile(profiles[static_cast<size_t>(next)]);
    }

    // Save: asks the DSP for what the Hum Eliminator has learned; finishHumProfileSave() writes the profile when it
    // answers
    void requestHumProfileSave()
    {
        const std::string name = fFields[kFieldHumProfileName];
        if (!humProfilePath(humProfilesDir(), name))
            return; // the dialog says what's wrong
        if (fInstanceId == 0)
        {
            showToast("The hum profile couldn't be saved: the plugin hasn't reported in yet.");
            return;
        }
        fHumSaveName = name.substr(name.find_first_not_of(" \t"));
        fHumSaveName.erase(fHumSaveName.find_last_not_of(" \t") + 1);
        fHumSaveStack = false;
        requestLearntExport();
    }

    // Stack (owner, 2026-12-21: "train one, and then stack training of another ... then both pickup positions are
    // covered"): asks the DSP for what the Hum Eliminator has learned, and finishHumProfileSave() adds it to the
    // profile (stackHumLearnt(): joined with one like it, else a layer of its own, the block using the one it hears)
    void requestHumProfileStack(const HumProfileEntry& entry)
    {
        if (fInstanceId == 0)
        {
            showToast("The hum profile couldn't be stacked: the plugin hasn't reported in yet.");
            return;
        }
        if (fParams[slotMeterParam(pedalSlot(kHumPedal))] < 99.5f)
        {
            showToast("Nothing learned to stack yet: press Learn, turn the guitar every way with the strings muted "
                      "until the Learned meter is full, then Stack.");
            return;
        }
        fHumSaveName = entry.name;
        fHumStackPath = entry.path;
        fHumSaveStack = true;
        requestLearntExport();
    }

    void requestLearntExport()
    {
        fHumSaveRequest = (static_cast<uint32_t>(fParams[kParamLearntExport] + 0.5f) / kLearntExportSlots + 1) % 131071u;
        if (fHumSaveRequest == 0)
            fHumSaveRequest = 1;
        fHumSavePending = true;
        fHumSaveAt = std::chrono::steady_clock::now();
        setValue(kParamLearntExport, static_cast<float>(fHumSaveRequest * kLearntExportSlots
                                                        + static_cast<uint32_t>(pedalSlot(kHumPedal))));
        closeDialog();
    }

    void finishHumProfileSave(uint32_t answer)
    {
        if (!fHumSavePending || answer / 2 != fHumSaveRequest)
            return;
        fHumSavePending = false;
        const std::filesystem::path temp = learntExportFile(fInstanceId);
        const std::optional<std::string> bytes = answer % 2 == 1 ? readFile(temp) : std::nullopt;
        std::error_code error;
        std::filesystem::remove(temp, error);
        nlohmann::json learnt = bytes ? tryParseJson(*bytes) : nlohmann::json();
        if (!learnt.is_object())
        {
            showToast(fHumSaveStack
                          ? "No hum learned to stack yet: turn the guitar every way, strings muted, until the Learned meter is full, then stack again."
                          : "No hum learned to save yet: turn the guitar every way, strings muted, until the Learned meter is full, then save again.");
            return;
        }
        if (fHumSaveStack)
        {
            finishHumProfileStack(learnt);
            return;
        }
        const std::optional<std::filesystem::path> path = humProfilePath(humProfilesDir(), fHumSaveName);
        if (!path || !saveHumProfile(*path, fHumSaveName, learnt))
        {
            showToast("The hum profile " + fHumSaveName + " couldn't be saved in " + shortenHomePath(pathToUtf8(humProfilesDir())));
            return;
        }
        // the pedal shows the profile's name now (neither key makes the engine make it again)
        nlohmann::json& config = humConfig();
        config[kProfileKey] = fHumSaveName;
        config[kLearntKey] = std::move(learnt);
        fHumRelearned = false;
        sendChain();
        checkHumDefault();
        refreshHumProfiles();
        showToast("Saved the hum profile " + fHumSaveName);
        repaint();
    }

    // What the block has learned, onto the profile fHumStackPath: saved there, and the stacked profile loaded
    void finishHumProfileStack(const nlohmann::json& learnt)
    {
        const std::optional<std::string> text = readFile(pathFromUtf8(fHumStackPath));
        const std::optional<nlohmann::json> base = text ? decodeHumProfile(*text) : std::nullopt;
        if (!base)
        {
            showToast("Couldn't read the hum profile " + fHumSaveName + ": it isn't a Lunar Rig hum profile");
            return;
        }
        const HumStack stack = stackHumLearnt(*base, learnt);
        switch (stack.error)
        {
        case HumStack::Error::None:
            break;
        case HumStack::Error::Invalid:
            showToast("Couldn't stack onto " + fHumSaveName + ": the profile or what was learned doesn't check out");
            return;
        case HumStack::Error::Mains:
            showToast("Couldn't stack onto " + fHumSaveName + ": it was learned at the other mains frequency (Mains)");
            return;
        case HumStack::Error::Full:
            showToast("Couldn't stack onto " + fHumSaveName + ": a profile holds at most "
                      + std::to_string(kHumMaxLayers) + " different hums");
            return;
        }
        const std::optional<std::filesystem::path> path = humProfilePath(humProfilesDir(), fHumSaveName);
        if (!path || !saveHumProfile(*path, fHumSaveName, stack.learnt))
        {
            showToast("The hum profile " + fHumSaveName + " couldn't be saved in " + shortenHomePath(pathToUtf8(humProfilesDir())));
            return;
        }
        takeHumLearnt(stack.learnt, fHumSaveName);
        refreshHumProfiles();
        if (stack.added > 0)
            showToast("Stacked onto " + fHumSaveName + ": it holds " + std::to_string(stack.layers) + " different hums now");
        else
            showToast("Stacked onto " + fHumSaveName + ": much the same hum, so the two were joined into one");
        repaint();
    }

    // ---- The Sampler's sample browser (owner, 2026-12-13): a folder, a zip or an MPC expansion (.xpn) explored a
    // level at a time; a click on a sample picks it and plays it (the config's audition stamp, SamplerBlock.hpp), so
    // samples can be tried one after another. One undo step for all the picks made while it's open.

    bool samplerAt(int index) const
    {
        return index >= 0 && index < static_cast<int>(fChain.blocks.size())
            && fChain.blocks[static_cast<size_t>(index)].typeId == kSamplerBlockDescriptor.typeId;
    }

    // Where the system dialogs start: the location's folder (the folder holding an archive), else the home folder
    std::string sampleStartDir() const
    {
        if (fSampleLocation.empty() || isBuiltinPath(fSampleLocation))
            return {};
        if (const std::optional<ArchivePath> at = splitArchivePath(fSampleLocation))
            return pathToUtf8(pathFromUtf8(at->archive).parent_path());
        return fSampleLocation;
    }

    void openSampleBrowser(int index)
    {
        if (!samplerAt(index))
            return;
        fSampleBlock = index;
        fSampleEditOpen = false;
        const std::string path = fChain.blocks[static_cast<size_t>(index)].config.value("path", std::string());
        openDialog(Dialog::Samples);
        fSampleLocation.clear();
        fSampleItems.clear();
        fSampleCursor = -1;
        if (!path.empty())
            setSampleLocation(sampleLocationOf(path));
        if ((path.empty() || !fSampleListed) && !fSampleLastLocation.empty())
            setSampleLocation(fSampleLastLocation);
        if (!fSampleListed || fSampleLocation.empty())
            setSampleLocation(std::string(kBuiltinSounds));
    }

    // Shows a location in the browser: its folders, archives and samples, the cursor on the block's sample (or on the
    // folder just left, going up)
    void setSampleLocation(const std::string& location)
    {
        const std::string previous = fSampleLocation;
        fSampleLocation = normalizeSampleLocation(location);
        std::optional<std::vector<SampleBrowserItem>> items = listSampleLocation(fSampleLocation);
        fSampleListed = items.has_value();
        fSampleItems = items ? std::move(*items) : std::vector<SampleBrowserItem> {};
        if (fSampleListed)
            fSampleLastLocation = fSampleLocation;
        fListScroll = 0.0f;
        fSampleCursor = -1;
        const std::string current = samplerAt(fSampleBlock)
            ? fChain.blocks[static_cast<size_t>(fSampleBlock)].config.value("path", std::string())
            : std::string();
        for (int i = 0; i < static_cast<int>(fSampleItems.size()); ++i)
        {
            const SampleBrowserItem& item = fSampleItems[static_cast<size_t>(i)];
            if ((item.kind == SampleBrowserItem::Kind::Sample && item.location == current)
                || (item.kind != SampleBrowserItem::Kind::Sample && !previous.empty()
                    && normalizeSampleLocation(item.location) == previous))
                fSampleCursor = i;
        }
        fSampleScrollToCursor = true;
        repaint();
    }

    // The system dialog's file: a zip or expansion opens in the browser, a sample is picked (its folder shown)
    void openSampleSource(const std::string& file)
    {
        if (isSampleArchiveName(file))
        {
            setSampleLocation(file + std::string(kArchiveSeparator));
            if (!fSampleListed)
                showToast("Can't open " + fileStem(file) + ": not a zip file that can be read");
            return;
        }
        setSampleLocation(sampleLocationOf(file));
        pickSample(file);
    }

    // A folder or archive opens; a sample is picked and heard
    void activateSampleItem(int i)
    {
        const SampleBrowserItem item = fSampleItems[static_cast<size_t>(i)];
        fSampleCursor = i;
        if (item.kind == SampleBrowserItem::Kind::Sample)
            pickSample(item.location);
        else
            setSampleLocation(item.location);
    }

    // The browser's pick: the block's sample (one undo step while the browser is open)
    void pickSample(const std::string& path)
    {
        if (!samplerAt(fSampleBlock))
            return;
        if (!fSampleEditOpen)
        {
            beginEdit();
            fSampleEditOpen = true;
        }
        useSample(fSampleBlock, path);
    }

    // The arrows beside Sample…: the sample before or after the block's in its location
    void stepSamplerSample(int index, int delta)
    {
        if (!samplerAt(index))
            return;
        const std::string path = fChain.blocks[static_cast<size_t>(index)].config.value("path", std::string());
        if (path.empty())
            return;
        const std::optional<std::string> next = stepSample(path, delta);
        if (!next)
        {
            showToast(listSampleLocation(sampleLocationOf(path)) ? "No other sample there"
                                                                 : "Can't open the folder this sample is in");
            return;
        }
        beginEdit();
        useSample(index, *next);
    }

    // Sets a Sampler's sample (and its hash, so presets embed it) and has the block play it once
    void useSample(int index, const std::string& path)
    {
        nlohmann::json& config = fChain.blocks[static_cast<size_t>(index)].config;
        config["path"] = path;
        if (const std::optional<std::string> hash = hashLibraryFile(path))
            config["hash"] = *hash;
        else
            config.erase("hash");
        config[kSamplerAuditionKey] = samplerAuditionStamp();
        // the samples the panel described: only the chain's are kept (clicking through hundreds would hold them all)
        for (auto it = fSamplerSamples.begin(); it != fSamplerSamples.end();)
        {
            const bool used = it->first != path
                && std::any_of(fChain.blocks.begin(), fChain.blocks.end(), [&](const BlockState& block) {
                       return block.typeId == kSamplerBlockDescriptor.typeId
                           && block.config.value("path", std::string()) == it->first;
                   });
            it = used ? std::next(it) : fSamplerSamples.erase(it);
        }
        sendChain();
        repaint();
    }

    // The browser's keys: Up/Down move through the list (a sample is picked and heard), Enter or Right opens a folder,
    // Left or Backspace goes up
    bool samplesKey(uint key)
    {
        const int n = static_cast<int>(fSampleItems.size());
        if (key == kKeyUp || key == kKeyDown)
        {
            if (n == 0)
                return true;
            const int next = fSampleCursor < 0 ? (key == kKeyUp ? n - 1 : 0)
                                               : std::clamp(fSampleCursor + (key == kKeyUp ? -1 : 1), 0, n - 1);
            fSampleCursor = next;
            fSampleScrollToCursor = true;
            if (fSampleItems[static_cast<size_t>(next)].kind == SampleBrowserItem::Kind::Sample)
                pickSample(fSampleItems[static_cast<size_t>(next)].location);
            repaint();
            return true;
        }
        if (key == kKeyEnter || key == kKeyRight)
        {
            if (fSampleCursor >= 0 && fSampleCursor < n)
            {
                if (fSampleItems[static_cast<size_t>(fSampleCursor)].kind != SampleBrowserItem::Kind::Sample)
                    activateSampleItem(fSampleCursor);
                else if (key == kKeyEnter)
                    closeDialog();
            }
            return true;
        }
        if (key == kKeyLeft || key == kKeyBackspace)
        {
            if (!fSampleLocation.empty())
                setSampleLocation(parentSampleLocation(fSampleLocation));
            return true;
        }
        return false;
    }

    void locateFile(int index, const std::string& path)
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return;
        beginEdit();
        nlohmann::json& config = fChain.blocks[index].config;
        config["path"] = path;
        if (const std::optional<std::string> hash = hashLibraryFile(path))
            config["hash"] = *hash;
        else
            config.erase("hash");
        fSamplerSamples.erase(path); // picked again: read it again (it may have changed)
        sendChain();
    }

    // MIDI learn: the next CC the DSP reports is mapped to the parameter
    void startMidiLearn(uint32_t param)
    {
        fLearnParam = static_cast<int>(param);
        fLearnCcCount = fParams[kParamMidiCcCount];
        setHostParameter(kParamMidiLearn, 1.0f);
        repaint();
    }

    void finishMidiLearn()
    {
        const int value = static_cast<int>(fParams[kParamMidiLastCc]);
        beginEdit();
        fChain.setMidiMapping({ value / 128, value % 128, static_cast<uint32_t>(fLearnParam) });
        cancelMidiLearn();
        sendChain();
    }

    // The DSP already applied a mapped CC, but not every format lets it tell the host (LV2 mostly doesn't), so the
    // UI sets the host's value too. That also keeps the knob on screen in step.
    void forwardMidiCc()
    {
        const int cc = static_cast<int>(fParams[kParamMidiLastCc]);
        for (const MidiMapping& mapping : fChain.midi)
        {
            if (mapping.channel * 128 + mapping.cc == cc)
            {
                const float value = midiCcToValue(mapping.param, static_cast<int>(fParams[kParamMidiLastValue]));
                watchLooperTap(mapping.param, value);
                setHostParameter(mapping.param, value);
                if (isSlotParam(mapping.param))
                    syncChainValue(mapping.param, value);
                repaint();
                return;
            }
        }
    }

    void cancelMidiLearn()
    {
        fLearnParam = -1;
        setHostParameter(kParamMidiLearn, 0.0f);
        repaint();
    }

    // The DSP reported a Program Change (MIDI Program Count). The first report is only the count so far (the UI
    // just opened), not a new one.
    void midiProgramReported(float count)
    {
        const bool first = fSeenProgramCount < 0.0f;
        if (count == fSeenProgramCount)
            return;
        fSeenProgramCount = count;
        if (first)
            return;
        if (fLearnParam >= 0)
            finishProgramLearn();
        else if (!fLearnPreset.empty())
            finishPresetLearn();
        else
            forwardMidiProgram();
    }

    // MIDI learn took a Program Change: it flips a switch or presses a footswitch control each time it comes
    void finishProgramLearn()
    {
        const int value = static_cast<int>(fParams[kParamMidiLastProgram]);
        const MidiMapping mapping { value / 128, value % 128, static_cast<uint32_t>(fLearnParam), true };
        if (fChain.programAction(mapping.param, BlockRegistry::builtin()) == ProgramAction::None)
        {
            cancelMidiLearn();
            showToast("A Program Change can only switch things on and off. Use a CC (or an expression pedal) "
                      "for knobs.");
            return;
        }
        beginEdit();
        fChain.setMidiMapping(mapping);
        cancelMidiLearn();
        sendChain();
    }

    // The DSP flipped a switch for a learned Program Change: the host gets the value too (LV2 mostly can't take it
    // from the DSP), and the screen and chain follow
    void forwardMidiProgram()
    {
        const int key = static_cast<int>(fParams[kParamMidiLastProgram]);
        for (const MidiMapping& mapping : fChain.midi)
        {
            if (!mapping.program || mapping.channel * 128 + mapping.cc != key)
                continue;
            if (fChain.programAction(mapping.param, BlockRegistry::builtin()) != ProgramAction::Flip)
                return; // a footswitch press: the DSP let it go again by itself
            const float value = fParams[kParamMidiProgramValue];
            setHostParameter(mapping.param, value);
            if (isSlotParam(mapping.param))
                syncChainValue(mapping.param, value);
            repaint();
            return;
        }
    }

    // Manage Presets' Program button: the next Program Change loads this preset from now on
    void startPresetLearn(const std::string& path)
    {
        if (fLearnParam >= 0)
            cancelMidiLearn();
        fLearnPreset = path;
        setHostParameter(kParamMidiLearn, 1.0f); // meanwhile the DSP acts on no Program Change
        repaint();
    }

    void finishPresetLearn()
    {
        const int program = static_cast<int>(fParams[kParamMidiLastProgram]) % 128;
        const std::string path = fLearnPreset;
        cancelPresetLearn();
        updateSettings([&](Settings& settings) { settings.assignProgram(path, program); });
        showToast("Program Change " + std::to_string(program) + " now loads " + fileStem(path));
    }

    void cancelPresetLearn()
    {
        if (fLearnPreset.empty())
            return;
        fLearnPreset.clear();
        setHostParameter(kParamMidiLearn, 0.0f);
        repaint();
    }

    // The DSP loaded a preset for a footswitch's Program Change (Preset Program). It does that itself, so it works
    // with the window closed; an open UI takes the chain from the exchange file as an undoable step, and sets the
    // host's values too, which LV2 mostly can't take from the DSP. The first report is the count so far.
    void presetProgramReported(float value)
    {
        const bool first = fSeenPresetProgram < 0.0f;
        if (value == fSeenPresetProgram)
            return;
        fSeenPresetProgram = value;
        if (first || fInstanceId == 0)
            return;
        const std::optional<std::string> json = readLatestChain(fInstanceId);
        std::optional<ChainState> chain = json ? ChainState::fromJson(*json) : std::nullopt;
        if (!chain)
            return;
        if (fDialog == Dialog::AddBlock)
            closeDialog(); // its preview is of the chain being replaced

        beginEdit();
        const std::optional<Preset> preset = readPresetFile(chain->preset);
        for (uint32_t index : presetGlobalParams())
        {
            const GlobalParamSpec& spec = globalParamSpec(index);
            float v = spec.def;
            if (preset)
                if (const auto it = preset->globals.find(spec.symbol); it != preset->globals.end())
                    v = it->second;
            setHostParameter(index, v);
        }
        chain->restoreLatches = false;
        fChain = std::move(*chain);
        takePedals();
        for (const BlockState& block : fChain.blocks)
        {
            setHostParameter(slotBypassParam(block.slot), block.bypass ? 1.0f : 0.0f);
            for (int p = 0; p < kParamsPerSlot; ++p)
                setHostParameter(slotParam(block.slot, p), block.params[p]);
        }
        fSavedChain = fChain;
        fSelected = fChain.blocks.empty() ? -1 : 0;
        selectAmp();
        fMergeSelected = false;
        chainChanged();
        showToast("Opened " + presetName() + " (Program Change "
                  + std::to_string(static_cast<int>(value) % 128) + ")");
        repaint();
    }

    std::string paramName(uint32_t index) const
    {
        if (!isSlot(index))
            return globalParamSpec(index).name;
        int param = -1;
        const BlockState* block = blockInSlot(slotOfParam(index, param));
        const BlockDescriptor* type = block ? BlockRegistry::builtin().find(block->typeId) : nullptr;
        std::string name = type ? type->displayName : "Slot";
        if (block && !block->config.value("path", std::string()).empty())
            name = blockFileName(*block);
        return name + " " + (param < 0 ? "Bypass" : (type && param < type->numParams ? slotSpec(index)->name : "?"));
    }

    // The name a rendered pedal prints on its face for a block (drawBlockImage()): its file's for a NAM block, else its
    // type's
    static std::string imageTitle(const BlockState& block)
    {
        if (!block.config.value("path", std::string()).empty())
            return blockFileName(block);
        const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
        return type != nullptr ? type->displayName : std::string();
    }

    // The name a NAM or IR block shows: its tone's title for one from TONE3000, else its file's name
    static std::string blockFileName(const BlockState& block)
    {
        if (const std::optional<t3k::BlockOrigin> origin = t3kOrigin(block))
            return origin->title;
        return fileStem(block.config.value("path", std::string()));
    }

    // The parameter a treadle block's pedal moves (the one to map an expression pedal to), if the block at this
    // chain position is one
    std::optional<uint32_t> treadleParam(int index) const
    {
        static constexpr std::pair<const char*, const char*> kTreadles[] = {
            { "wah", "Position" }, { "whammy", "Position" }, { "volume", "Volume" },
            { "autowah", "Position" }, { "laserwhammy", "Position" }, // (owner, 2026-12-10: treadles too)
            { "talkbox", "Position" },                                // (owner, 2026-12-10: like the Auto Wah)
        };
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return std::nullopt;
        const BlockState& block = fChain.blocks[index];
        const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
        if (type == nullptr)
            return std::nullopt;
        for (const auto& [typeId, name] : kTreadles)
        {
            if (block.typeId != typeId)
                continue;
            for (int p = 0; p < type->numParams; ++p)
                if (std::strcmp(type->params[p].name, name) == 0)
                    return slotParam(block.slot, p);
        }
        return std::nullopt;
    }

    static std::string ccText(const MidiMapping& mapping)
    {
        return (mapping.program ? "PC " : "CC ") + std::to_string(mapping.cc) + " (ch "
               + std::to_string(mapping.channel + 1) + ")";
    }

    void openMenu(float x, float y, std::vector<MenuEntry> entries, float width = 300.0f)
    {
        fMenu = std::move(entries);
        fMenuX = x;
        fMenuY = y;
        fMenuW = width;
        fMenuOpen.clear();
        fMenuScrolls.clear();
        fMenuPanels.clear();
        fPresetMenu = false;
        fMenuReturn = Dialog::None;
        openDialog(Dialog::Menu);
    }

    bool onRightClick(float x, float y)
    {
        const HitArea* hit = hitAt(x, y);
        if (hit == nullptr)
            return false;
        // the looper's timeline: Play starts the loop from its start again
        if (hit->kind == Hit::LooperSeek)
        {
            setLooperStart(0.0f);
            return true;
        }
        // an IR in Add Block's list: pick its cab image; a NAM pedal: its pedal image
        if (fDialog == Dialog::AddBlock && hit->kind == Hit::ListRow && hit->index < static_cast<int>(fRows.size())
            && fRows[hit->index].entry != nullptr)
        {
            const AddRow& row = fRows[hit->index];
            if (row.type == &kIrBlockDescriptor)
            {
                openCabDialog(row.entry->hash, row.entry->path);
                return true;
            }
            if (row.type == &kNamBlockDescriptor && namGear(row.entry->gearType, row.entry->path) == NamGear::Pedal)
            {
                openCabDialog(row.entry->hash, row.entry->path, PhotoKind::Pedal);
                return true;
            }
            if (row.type == &kNamBlockDescriptor && isAmpGear(namGear(row.entry->gearType, row.entry->path)))
            {
                openCabDialog(row.entry->hash, row.entry->path, PhotoKind::Amp,
                              showsHalfStack(namGear(row.entry->gearType, row.entry->path)));
                return true;
            }
        }
        if (fDialog != Dialog::None && fDialog != Dialog::Looper) // (the looper's popup: MIDI learn for Click, Latency, Tap)
            return false;
        if (hit->kind == Hit::CabImage || hit->kind == Hit::Treadle)
        {
            // a treadle's photo is the pedal itself, so it offers MIDI learn for what the pedal moves (owner,
            // 2026-11-07: an expression pedal had nowhere obvious to go)
            if (const std::optional<uint32_t> param = treadleParam(hit->index))
            {
                fMenuParam = *param;
                fMenuTile = hit->index;
                std::vector<MenuEntry> entries { { paramName(*param), MenuAction::None } };
                entries.push_back({ "MIDI Learn (expression pedal)", MenuAction::MidiLearn });
                if (const MidiMapping* mapping = fChain.midiMappingFor(*param))
                    entries.push_back({ "Clear MIDI " + ccText(*mapping), MenuAction::MidiClear });
                addLookSubmenu(entries, hit->index);
                entries.push_back({ "Image…", MenuAction::CabImage });
                openMenu(x, y, std::move(entries));
                return true;
            }
            // the built-in picture can be shown in a base of its own (owner, 2026-12-28); a user's own can't
            if (std::vector<MenuEntry> looks = lookEntries(hit->index); !looks.empty())
            {
                fMenuTile = hit->index;
                fMenuParam = kNoParam;
                std::vector<MenuEntry> entries { { "Look", MenuAction::None } };
                entries.insert(entries.end(), looks.begin(), looks.end());
                entries.push_back({ "Image…", MenuAction::CabImage });
                entries.back().divider = true;
                openMenu(x, y, std::move(entries));
                return true;
            }
            openImagesDialog(hit->index);
            return true;
        }

        if (hit->kind == Hit::Knob || hit->kind == Hit::Toggle || hit->kind == Hit::Momentary
            || hit->kind == Hit::Choice || hit->kind == Hit::FaceSlider)
        {
            const auto param = static_cast<uint32_t>(hit->index);
            if (!isMidiMappable(param))
                return false;
            fMenuParam = param;
            std::vector<MenuEntry> entries { { paramName(param), MenuAction::None } };
            entries.push_back({ "MIDI Learn", MenuAction::MidiLearn });
            if (const MidiMapping* mapping = fChain.midiMappingFor(param))
                entries.push_back({ "Clear MIDI " + ccText(*mapping), MenuAction::MidiClear });
            if (hit->kind == Hit::Knob || hit->kind == Hit::FaceSlider)
                entries.push_back({ "Reset to default", MenuAction::ResetParam });
            openMenu(x, y, std::move(entries));
            return true;
        }
        if (hit->kind == Hit::Tile)
        {
            fMenuTile = hit->index;
            fSelected = hit->index;
            const bool bypassed = fParams[slotBypassParam(fChain.blocks[hit->index].slot)] >= 0.5f;
            fMenuParam = slotBypassParam(fChain.blocks[hit->index].slot);
            std::vector<MenuEntry> entries {
                { bypassed ? "Enable" : "Bypass", MenuAction::ToggleBypass },
            };
            entries.push_back({ "Replace", MenuAction::ReplaceBlock });
            entries.push_back({ "Remove", MenuAction::RemoveBlock });
            entries.push_back({ "Image…", MenuAction::CabImage });
            addLookSubmenu(entries, hit->index);
            entries.push_back({ "Copy", MenuAction::CopyBlock });
            if (gBlockClipboard)
                entries.push_back({ "Paste after", MenuAction::PasteBlock });
            entries.push_back({ "MIDI Learn bypass", MenuAction::MidiLearn });
            if (const MidiMapping* mapping = fChain.midiMappingFor(fMenuParam))
                entries.push_back({ "Clear MIDI " + ccText(*mapping), MenuAction::MidiClear });
            openMenu(x, y, std::move(entries));
            return true;
        }
        if (hit->kind == Hit::AddBlock && gBlockClipboard)
        {
            fMenuTile = -1;
            fMenuParam = kNoParam;
            fAddSection = static_cast<Section>(hit->index);
            openMenu(x, y, { { "Paste", MenuAction::PasteBlock } });
            return true;
        }
        return false;
    }

    // The bases a block's built-in picture can be shown in, the one it's in marked: a pedal all of them, an amp or cabinet
    // dark or repainted. None for a user's own picture, or an amp that's white or orange anyway.
    std::vector<MenuEntry> lookEntries(int index)
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return {};
        const BlockState& block = fChain.blocks[index];
        NanoImage* const img = blockImage(block);
        const std::string key = img != nullptr ? keyOf(*img) : std::string();
        std::vector<std::pair<std::string, int>> choices;
        if (key.starts_with(kPedalKey))
            for (size_t b = 0; b < ink::kBaseNames.size(); ++b)
                choices.emplace_back(ink::kBaseNames[b], static_cast<int>(b));
        else if ((key.starts_with(kAmpKey) && whiteData(gearId(key, kAmpKey), true).data != nullptr)
                 || (key.starts_with(kCabKey) && whiteData(gearId(key, kCabKey), true).data != nullptr))
            choices = { { "Dark", static_cast<int>(ink::Base::Darker) },
                        { "Normal", static_cast<int>(ink::Base::Normal) },
                        { "Light", static_cast<int>(ink::Base::Light) },
                        { "Lighter", static_cast<int>(ink::Base::Lighter) } };
        else
            return {};
        std::vector<MenuEntry> entries { { "Follow theme", MenuAction::SetLook, -1, block.look.empty() } };
        for (const auto& [name, base] : choices)
            entries.push_back({ name, MenuAction::SetLook, base,
                                !block.look.empty() && ink::baseNamed(block.look) == static_cast<ink::Base>(base) });
        return entries;
    }

    void addLookSubmenu(std::vector<MenuEntry>& entries, int index)
    {
        std::vector<MenuEntry> looks = lookEntries(index);
        if (looks.empty())
            return;
        MenuEntry folder { "Look", MenuAction::None };
        folder.submenu = "look";
        entries.push_back(folder);
        for (MenuEntry& entry : looks)
        {
            entry.parent = "look";
            entries.push_back(entry);
        }
    }

    // A dropdown of a choice parameter's choices, under its button
    void openChoiceMenu(uint32_t param, const ParamSpec& spec, const Rect& button)
    {
        fMenuParam = param;
        const int steps = static_cast<int>(spec.max - spec.min);
        const int current = static_cast<int>(std::lround(spec.toValue(normalized(param)) - spec.min));
        std::vector<MenuEntry> entries;
        for (int i = 0; i <= steps; ++i)
        {
            MenuEntry item { spec.choices ? spec.choices[i] : std::to_string(i), MenuAction::SetChoice, i };
            item.current = i == current;
            entries.push_back(std::move(item));
        }
        openMenu(button.x, button.y + button.h + 4.0f, std::move(entries), 160.0f);
    }

    // The arrows beside the preset's name (owner, 2026-12-25): the next or previous preset in the same folder
    void stepPreset(int delta)
    {
        const std::string path = neighbourPreset(listPresets(presetsDir()), fChain.preset, delta);
        if (path.empty())
            showToast("No other presets in this folder");
        else
            openPreset(path, false); // the name beside the arrows says which
    }

    // The preset menu: its commands are a row of icons at the top (owner, 2026-12-25: kPresetActions, drawPresetActions();
    // they were seven rows), then the presets
    void openPresetMenu()
    {
        fMenuParam = kNoParam;
        std::vector<MenuEntry> entries;

        // the built-in presets first (owner, 2026-12-25), all in one folder, Defaults, with a line under it
        fMenuPresets.clear();
        const std::string startup = startupPreset(fSettings.defaultPreset);
        const auto presetItem = [&](const PresetEntry& preset) {
            MenuEntry item { preset.name + (preset.path == startup ? "  (default)" : ""), MenuAction::PresetLoad,
                             static_cast<int>(fMenuPresets.size()) };
            item.current = preset.path == fChain.preset;
            fMenuPresets.push_back(preset.path);
            return item;
        };
        // (the submenus' keys are no user folder's)
        MenuEntry defaults { kDefaultsTitle, MenuAction::None };
        defaults.submenu = kBuiltinPresets;
        entries.push_back(std::move(defaults));
        std::set<std::string> shownBuiltinFolders;
        for (const PresetEntry& preset : builtinPresets())
        {
            // in a folder per amp, and Synth
            const std::string key = std::string(kBuiltinPresets) + preset.folder;
            if (!preset.folder.empty() && shownBuiltinFolders.insert(key).second)
            {
                MenuEntry folder { preset.folder, MenuAction::None };
                folder.parent = kBuiltinPresets;
                folder.submenu = key;
                entries.push_back(std::move(folder));
            }
            MenuEntry item = presetItem(preset);
            item.parent = key;
            entries.push_back(std::move(item));
        }

        // the preset folder as it is on disk: top-level presets, then a folder entry per folder that opens a submenu
        // of its presets and subfolders when hovered
        const std::vector<PresetEntry> presets = listPresets(presetsDir());
        const size_t firstOwn = entries.size();
        if (presets.empty())
            entries.push_back({ "No saved presets yet", MenuAction::None });
        std::set<std::string> shownFolders;
        for (const PresetEntry& preset : presets)
        {
            std::string parent;
            if (!preset.folder.empty())
            {
                size_t pos = 0;
                for (;;)
                {
                    const size_t slash = preset.folder.find('/', pos);
                    const std::string path = preset.folder.substr(0, slash);
                    if (shownFolders.insert(path).second)
                    {
                        MenuEntry folder { path.substr(pos), MenuAction::None };
                        folder.parent = parent;
                        folder.submenu = path;
                        entries.push_back(std::move(folder));
                    }
                    parent = path;
                    if (slash == std::string::npos)
                        break;
                    pos = slash + 1;
                }
            }
            MenuEntry item = presetItem(preset);
            item.parent = parent;
            entries.push_back(std::move(item));
        }
        entries[firstOwn].divider = true;
        openMenu(fPresetButtonX, kTopBarHeight - 6.0f, std::move(entries));
        fPresetMenu = true;
    }

    void runMenu(int index)
    {
        if (index < 0 || index >= static_cast<int>(fMenu.size()))
            return;
        const MenuEntry entry = fMenu[index];
        closeDialog();
        runMenuAction(entry.action, entry.arg);
    }

    void runMenuAction(MenuAction action, int arg)
    {
        switch (action)
        {
        case MenuAction::None:
            break;
        case MenuAction::MidiLearn:
            startMidiLearn(fMenuParam);
            break;
        case MenuAction::MidiClear:
            beginEdit();
            fChain.clearMidiMappings(fMenuParam);
            sendChain();
            break;
        case MenuAction::ResetParam:
            if (isSlotParam(fMenuParam))
                beginEdit();
            setNormalized(fMenuParam, defaultNormalized(fMenuParam), true);
            break;
        case MenuAction::ToggleBypass:
            beginEdit();
            setNormalized(fMenuParam, normalized(fMenuParam) >= 0.5f ? 0.0f : 1.0f, true);
            syncBypassToChain(fMenuParam);
            break;
        case MenuAction::RemoveBlock:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
                removeBlock(fMenuTile);
            break;
        case MenuAction::ReplaceBlock:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
                openReplaceDialog(fMenuTile);
            break;
        case MenuAction::CopyBlock:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
                gBlockClipboard = fChain.blocks[fMenuTile];
            break;
        case MenuAction::PasteBlock:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
            {
                const Section section = fChain.sectionOf(fMenuTile);
                const std::vector<int> indices = fChain.sectionIndices(section);
                pasteBlock(section, static_cast<int>(std::find(indices.begin(), indices.end(), fMenuTile)
                                                     - indices.begin()) + 1);
            }
            else if (fMenuTile < 0)
            {
                pasteBlock(fAddSection, kMaxBlocks);
            }
            break;
        case MenuAction::PresetNew:
            newPreset();
            break;
        case MenuAction::PresetBrowse:
            openPresetsDialog();
            break;
        case MenuAction::PresetOpen:
            browse(BrowseTarget::OpenPreset, "Open a Lunar Rig preset (.lunar)", presetDir());
            break;
        case MenuAction::PresetSave:
            // presets opened from elsewhere, and the built-in ones, are saved into the preset folder with Save As
            if (!fChain.preset.empty() && !isBuiltinPreset(fChain.preset) && isInsideDir(presetsDir(), pathFromUtf8(fChain.preset)))
            {
                savePreset(fChain.preset);
                break;
            }
            [[fallthrough]];
        case MenuAction::PresetSaveAs:
            openSavePresetDialog();
            break;
        case MenuAction::PresetExport: {
            fBrowseTarget = BrowseTarget::ExportPreset;
            FileBrowserOptions options;
            options.saving = true;
            options.title = "Export the preset";
            const std::string name = presetName() + Preset::kExtension;
            options.defaultName = name.c_str();
            const std::string dir = presetDir();
            if (!dir.empty())
                options.startDir = dir.c_str();
            openFileBrowser(options);
            break;
        }
        case MenuAction::PresetLoad:
            if (arg < static_cast<int>(fMenuPresets.size()))
                openPreset(fMenuPresets[arg]);
            break;
        case MenuAction::CabImage:
            openImagesDialog(fMenuTile);
            break;
        case MenuAction::SetLook:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
            {
                beginEdit();
                fChain.blocks[fMenuTile].look = arg < 0 ? std::string() : std::string(ink::kBaseNames[static_cast<size_t>(arg)]);
                sendChain();
            }
            break;
        case MenuAction::SetLookahead:
            if (fMenuTile >= 0 && fMenuTile < static_cast<int>(fChain.blocks.size()))
            {
                beginEdit();
                fChain.blocks[fMenuTile].config["lookahead"] = kLookaheads[arg];
                sendChain();
            }
            break;
        case MenuAction::SetNoteValue:
            setValue(kParamMetroNoteValue, static_cast<float>(arg));
            break;
        case MenuAction::SetGrouping:
            if (const auto all = allGroupings(); arg >= 0 && arg < static_cast<int>(all.size()))
                applyGrouping(all[static_cast<size_t>(arg)]);
            break;
        case MenuAction::SetSubdivision:
            setValue(kParamMetroSubdivision, static_cast<float>(arg));
            break;
        case MenuAction::SetChoice:
            if (const ParamSpec* spec = slotSpec(fMenuParam))
                pickChoice(fMenuParam, *spec, arg);
            break;
        case MenuAction::SaveLoop:
            browseSaveLoop(arg == 1);
            break;
        case MenuAction::SetTuning:
            updateSettings([arg](Settings& settings) {
                const std::vector<Tuning>& tunings = instrumentNamed(settings.instrument).tunings;
                if (arg >= 0 && arg < static_cast<int>(tunings.size()))
                    settings.setOpenStrings(tunings[static_cast<size_t>(arg)].strings);
            });
            break;
        }
    }

    // The system dialog for the file the loop is saved to
    void browseSaveLoop(bool flac)
    {
        fLooperSaveFlac = flac;
        fBrowseTarget = BrowseTarget::SaveLoop;
        FileBrowserOptions options;
        options.saving = true;
        options.title = flac ? "Save the loop as FLAC" : "Save the loop as WAV";
        char name[64];
        std::snprintf(name, sizeof(name), "Loop %.0f BPM.%s", looperValue(kLooperParamBpm), flac ? "flac" : "wav");
        options.defaultName = looperInt(kLooperParamMode) == 0 ? name : (flac ? "Loop.flac" : "Loop.wav");
        openFileBrowser(options);
    }

    // Where preset browsers start: the current preset's folder, else the last one used
    std::string presetDir() const
    {
        std::string path = isBuiltinPreset(fChain.preset) ? std::string() : fChain.preset;
        for (const std::string& recent : fSettings.recentPresets)
            if (path.empty())
                path = recent;
        return path.empty() ? std::string() : pathToUtf8(pathFromUtf8(path).parent_path());
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Settings, library, dialogs

    // The theme in its base (owner, 2026-12-28)
    ink::Look currentLook() const
    {
        return ink::lookOf(ink::themeNamed(fSettings.theme), ink::baseNamed(fSettings.themeBase));
    }

    // The window's colours, all from the look (the `theme` tokens). Dark and Light are the mock-ups the owner picked.
    // Several windows in one process share the tokens; every UI follows the same settings file, so they agree.
    void applyLook()
    {
        const ink::Look look = currentLook();
        theme::base = look.base;
        theme::accent = toColor(look.accent);
        theme::text = toColor(look.text);
        theme::textDim = toColor(look.textDim);
        const Color from = toColor(look.from), glass = toColor(look.glass), line = toColor(look.line);
        const auto mix = [](Color a, const Color& b, float share) { // `share` of a
            a.interpolate(b, 1.0f - share);
            return a;
        };
        switch (look.base)
        {
        case ink::Base::Darker:
            theme::panelFill = theme::buttonFill = Color(0, 0, 0, 0.5f);
            theme::itemFill = Color(0, 0, 0, 0.55f);
            theme::wellFill = Color(0, 0, 0, 0.35f);
            theme::popupFill = Color(0, 0, 0, 0.95f);
            theme::popupItemFill = Color(0, 0, 0, 0.97f);
            theme::tile = Color(0x16, 0x16, 0x1a);
            theme::tileHover = Color(0x1d, 0x1d, 0x22);
            theme::inset = Color(0x05, 0x05, 0x06);
            theme::overlay = Color(0, 0, 0, 0.7f);
            theme::textFaint = Color(0x5c, 0x5c, 0x64);
            theme::capTop = Color(0x12, 0x12, 0x14);
            theme::capBottom = Color(0x05, 0x05, 0x06);
            theme::lineColor = Color(1.0f, 1.0f, 1.0f);
            theme::lineGain = 1.0f;
            break;
        case ink::Base::Dark:
            theme::panelFill = glass.withAlpha(0.54f);
            theme::buttonFill = glass.withAlpha(0.35f);
            theme::itemFill = glass.withAlpha(0.45f);
            theme::wellFill = Color(0, 0, 0, 0.28f);
            theme::popupFill = mix(glass, from, 0.84f).withAlpha(0.96f);
            theme::popupItemFill = glass.withAlpha(0.5f);
            theme::tile = line.withAlpha(0.10f);
            theme::tileHover = line.withAlpha(0.14f);
            theme::inset = Color(0, 0, 0, 0.35f);
            theme::overlay = mix(glass, Color(0, 0, 0), 0.6f).withAlpha(0.66f);
            theme::textFaint = theme::textDim.withAlpha(0.8f);
            theme::capTop = mix(glass, from, 0.72f);
            theme::capBottom = glass;
            theme::lineColor = line;
            theme::lineGain = 1.8f;
            break;
        case ink::Base::Normal:
            theme::panelFill = glass.withAlpha(0.44f);
            theme::buttonFill = glass.withAlpha(0.42f);
            theme::itemFill = glass.withAlpha(0.5f);
            theme::wellFill = glass.withAlpha(0.55f);
            theme::popupFill = mix(glass, from, 0.80f).withAlpha(0.98f);
            theme::popupItemFill = glass.withAlpha(0.6f);
            theme::tile = line.withAlpha(0.13f);
            theme::tileHover = line.withAlpha(0.19f);
            theme::inset = mix(glass, Color(0, 0, 0), 0.7f).withAlpha(0.5f);
            theme::overlay = mix(glass, Color(0, 0, 0), 0.6f).withAlpha(0.6f);
            theme::textFaint = theme::textDim.withAlpha(0.85f);
            theme::capTop = mix(glass, from, 0.35f);
            theme::capBottom = glass;
            theme::lineColor = line;
            theme::lineGain = 2.2f;
            break;
        case ink::Base::Light:
        {
            theme::panelFill = glass.withAlpha(0.42f);
            theme::buttonFill = glass.withAlpha(0.4f);
            theme::itemFill = glass.withAlpha(0.5f);
            theme::wellFill = glass.withAlpha(0.3f);
            theme::popupFill = mix(glass, from, 0.72f).withAlpha(0.98f);
            theme::popupItemFill = mix(glass, from, 0.85f);
            theme::tile = line.withAlpha(0.12f);
            theme::tileHover = line.withAlpha(0.17f);
            theme::inset = line.withAlpha(0.2f);
            theme::overlay = theme::text.withAlpha(0.42f);
            theme::textFaint = theme::textDim;
            theme::capTop = mix(glass, from, 0.9f);
            theme::capBottom = mix(glass, from, 0.45f);
            theme::lineColor = line;
            theme::lineGain = 2.7f;
            break;
        }
        case ink::Base::Lighter:
        {
            ink::Lch cap = ink::toLch({ 0xd3, 0xe3, 0xf3 });
            cap.h = ink::toLch(look.line).h;
            theme::panelFill = glass.withAlpha(0.54f);
            theme::buttonFill = glass.withAlpha(0.5f);
            theme::itemFill = glass.withAlpha(0.6f);
            theme::wellFill = glass.withAlpha(0.45f);
            theme::popupFill = mix(glass, from, 0.88f).withAlpha(0.98f);
            theme::popupItemFill = glass;
            theme::tile = line.withAlpha(0.10f);
            theme::tileHover = line.withAlpha(0.14f);
            theme::inset = line.withAlpha(0.16f);
            theme::overlay = theme::text.withAlpha(0.38f);
            theme::textFaint = theme::textDim;
            theme::capTop = Color(1.0f, 1.0f, 1.0f);
            theme::capBottom = toColor(ink::fromLch(cap));
            theme::lineColor = line;
            theme::lineGain = 2.5f;
            break;
        }
        }
        theme::border = theme::hair(0.10f);
        const bool light = theme::isLight(); // the signal colours, deep enough to read on pale
        theme::good = light ? Color(0x17, 0x80, 0x44) : Color(0x4c, 0xc9, 0x7a);
        theme::warn = light ? Color(0x9a, 0x5b, 0x00) : Color(0xf0, 0xc0, 0x40);
        theme::bad = light ? Color(0xc6, 0x24, 0x2c) : Color(0xe5, 0x48, 0x4d);
        theme::meterHot = light ? Color(0xe0, 0x6a, 0x0c) : Color(0xff, 0x94, 0x40);
        theme::meterHotter = light ? Color(0xd2, 0x44, 0x10) : Color(0xff, 0x6a, 0x2c);
        if (look.base == ink::Base::Normal) // paler on it, as its highlight is
        {
            theme::good = Color(0x7f, 0xe6, 0xa4);
            theme::warn = Color(0xff, 0xd4, 0x6a);
            theme::bad = Color(0xff, 0x9a, 0x98);
            theme::meterHot = Color(0xff, 0xae, 0x66);
            theme::meterHotter = Color(0xff, 0x90, 0x5c);
        }
        if (look.base == ink::Base::Light) // deeper on the mid tone
        {
            theme::good = Color(0x0b, 0x4f, 0x28);
            theme::warn = Color(0x66, 0x3a, 0x00);
            theme::bad = Color(0x94, 0x0d, 0x16);
            theme::meterHot = Color(0xa8, 0x48, 0x00);
            theme::meterHotter = Color(0x9a, 0x2a, 0x08);
        }
    }

    void applySettings()
    {
        applyLook();
        // the folder fields show the home folder as ~ (and take paths typed that way)
        if (fFocusedField != kFieldNamDir)
            fFields[kFieldNamDir] = shortenHomePath(fSettings.namDir);
        if (fFocusedField != kFieldIrDir)
            fFields[kFieldIrDir] = shortenHomePath(fSettings.irDir);
    }

    // Once a second: starts the daily update check when it's due (a few seconds after opening, so it doesn't compete
    // with loading), stops it when it's turned off, and picks up the result, also when another instance checked. A check
    // the user asked for (About's Check Now) starts as soon as no other runs, due or not, the daily one on or off.
    void pollUpdateCheck()
    {
        const bool enabled = updateCheckOn(fSettings.updateCheck, kAppChannel);
        if (!enabled && !fUpdateChecking && fUpdateChecker.busy())
            fUpdateChecker.stop();
        const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
        const bool settled = std::chrono::steady_clock::now() - fOpenedAt > std::chrono::seconds(3);
        const bool finished = fUpdateChecker.poll();
        if (finished && fUpdateChecking)
        {
            fUpdateChecking = false;
            if (fUpdateCheckingChannel == updateChannel())
                fUpdateAnswer = fUpdateChecker.succeeded() ? UpdateAnswer::Checked : UpdateAnswer::Failed;
        }
        if (fUpdateAsked)
        {
            if (fUpdateChecker.start(now, updateChannel(), true))
            {
                fUpdateAsked = false;
                fUpdateChecking = true;
                fUpdateCheckingChannel = updateChannel();
            }
        }
        else if (enabled && settled && fUpdateCache.checkDue(now))
            fUpdateChecker.start(now, updateChannel());
        const int64_t time = fileTime(updateCachePath());
        if (finished || time != fUpdateCacheTime || updateChannel() != fUpdateCacheChannel)
        {
            loadUpdateCache();
            repaint();
        }
    }

    Channel updateChannel() const { return channelFor(fSettings.updateChannel, kAppChannel); }
    std::filesystem::path updateCachePath() const { return UpdateCache::path(cacheDir(), updateChannel()); }

    void loadUpdateCache()
    {
        fUpdateCacheChannel = updateChannel();
        fUpdateCacheTime = fileTime(updateCachePath());
        fUpdateCache = UpdateCache::load(updateCachePath());
    }

    // The build the update banner offers, if any
    std::optional<PublishedBuild> availableUpdate() const
    {
        if (!updateCheckOn(fSettings.updateCheck, kAppChannel) || updateChannel() != fUpdateCacheChannel)
            return std::nullopt;
        return updateToShow(fUpdateCache, kAppVersion, kAppBuild, fSettings.dismissedBuild);
    }

    // Changes the settings file: reloads it first, so changes made meanwhile by other instances aren't lost
    template <typename Change>
    void updateSettings(Change change)
    {
        Settings settings = Settings::load();
        change(settings);
        const bool foldersChanged = settings.namDir != fSettings.namDir || settings.irDir != fSettings.irDir;
        fSettings = settings;
        if (!fSettings.save())
            d_stderr2("Lunar Rig: can't save settings to %s", pathToUtf8(Settings::defaultPath()).c_str());
        fSettingsTime = fileTime(Settings::defaultPath());
        applySettings();
        if (foldersChanged)
            rescan();
        repaint();
    }

    // A scan's result: the lists the library shows, the built-in models first among the NAM ones
    void takeLibraries(LibraryScanner::Result result)
    {
        const std::vector<LibraryEntry>& builtin = builtinNamEntries();
        result.nam.insert(result.nam.begin(), builtin.begin(), builtin.end());
        if (std::exchange(fRescanAsked, false))
        {
            // a scan is often done at once, so say what it found
            std::set<std::string> before;
            for (const auto* library : { &fNamLibrary, &fIrLibrary })
                for (const LibraryEntry& entry : *library)
                    before.insert(entry.path);
            size_t added = 0;
            for (const auto* library : { &result.nam, &result.ir })
                for (const LibraryEntry& entry : *library)
                    added += before.erase(entry.path) == 0 ? 1 : 0;
            const size_t gone = before.size();
            std::string text = "Library rescanned: ";
            if (added > 0)
                text += std::to_string(added) + (added == 1 ? " new file" : " new files");
            if (gone > 0)
                text += (added > 0 ? ", " : "") + std::to_string(gone) + " gone";
            fRescanNote = added + gone > 0 ? text : text + "nothing new";
            fRescanNoteAt = std::chrono::steady_clock::now();
        }
        fRows.clear(); // they point into the old lists; drawn again next frame
        fNamLibrary = std::move(result.nam);
        fIrLibrary = std::move(result.ir);
        fNamInfo.clear();
        fScanned = true;
    }

    // What the Rescan button's scan found, for a few seconds: in Add Block's bottom line and Settings' Library row (a
    // toast would be behind them)
    bool showsRescanNote() const
    {
        return !fRescanNote.empty() && std::chrono::steady_clock::now() - fRescanNoteAt < std::chrono::seconds(5);
    }

    void rescan()
    {
        fScanner.start(fSettings.namDir, fSettings.irDir);
        fScanning = true;
    }

    void openDialog(Dialog dialog)
    {
        fDialog = dialog;
        fListScroll = 0.0f;
        if (dialog == Dialog::AddBlock)
        {
            fPickKey.clear();
            fPreviewing = false;
            fT3kPane = false;
            fT3kPendingModel = 0;
            fT3kCommitPending = false;
            // ready to type a new search
            fFields[kFieldSearch].clear();
            focusField(kFieldSearch);
        }
        repaint();
    }

    // Starts editing a text field, and asks for the keyboard: hosts often keep it until the plugin window takes it
    void focusField(Field field)
    {
        fFocusedField = field;
        fFieldBeforeEdit = fFields[field];
        fEdit.setText(fFields[field]);
        getWindow().focus();
    }

    // Moves the keyboard focus to the next text field drawn (the previous one with `back`), wrapping around, with its
    // text selected so typing replaces it. From no field: the first (or last). False if no field is on screen.
    bool tabToField(bool back)
    {
        if (fDrawnFields.empty())
            return false;
        const int n = static_cast<int>(fDrawnFields.size());
        int at = -1;
        for (int i = 0; i < n; ++i)
            if (fDrawnFields[static_cast<size_t>(i)] == fFocusedField)
                at = i;
        const int next = at < 0 ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n;
        blurField(true);
        focusField(fDrawnFields[static_cast<size_t>(next)]);
        fEdit.selectAll();
        repaint();
        return true;
    }

    // Shows the tour from its first step: by itself the first time the plugin is opened, or from Settings
    void startTour(bool byItself)
    {
        fTourStep = 0;
        fTourByItself = byItself;
        openDialog(Dialog::Tour);
    }

    // Shows a step of the tour; past the last one the tour is over
    void goToTourStep(int step)
    {
        if (step >= kTourSteps)
        {
            closeDialog();
            return;
        }
        blurField(true);
        fTourStep = step;
        repaint();
    }

    void closeDialog()
    {
        if (fDialog == Dialog::AddBlock)
            cancelPreview();
        if (fDialog == Dialog::Tour && !fSettings.tourSeen)
            updateSettings([](Settings& settings) { settings.tourSeen = true; });
        cancelPresetLearn();
        blurField(true);
        fPressPreset.clear();
        fDraggingPreset = fPresetMoving = false;
        if (fDialog == Dialog::CabImages && fCabReturn != Dialog::None)
        {
            // back to Add Block, as it was
            fDialog = std::exchange(fCabReturn, Dialog::None);
            fListScroll = fCabReturnScroll;
            if (fDialog == Dialog::AddBlock)
                focusField(kFieldSearch);
            repaint();
            return;
        }
        if (fDialog == Dialog::HumProfiles && fPedalPopup >= 0)
        {
            // back to the pedal's popup it was opened from
            fDialog = Dialog::Pedal;
            repaint();
            return;
        }
        if (fDialog == Dialog::Menu && fMenuReturn != Dialog::None)
        {
            // back to the dialog whose dropdown it is
            fDialog = std::exchange(fMenuReturn, Dialog::None);
            repaint();
            return;
        }
        if (fDialog == Dialog::About)
        {
            // back to Settings, where it was opened
            fDialog = Dialog::Settings;
            repaint();
            return;
        }
        fPedalPopup = -1;
        fDialog = Dialog::None;
        repaint();
    }

    // The NAM/IR folder picker has closed: use its folder, or pick a file in the folder if the system has no picker
    void pollFolderPicker()
    {
        std::string path;
        const FolderPicker::Status status = fFolderPicker.poll(path);
        if (fFolderForSamples && status != FolderPicker::Status::Idle && status != FolderPicker::Status::Open)
        {
            fFolderForSamples = false;
            if (status == FolderPicker::Status::Picked)
                setSampleLocation(path);
            else if (status == FolderPicker::Status::Unavailable)
                browse(BrowseTarget::SampleFolder, "Pick any file in the folder of samples", sampleStartDir());
            return;
        }
        switch (status)
        {
        case FolderPicker::Status::Picked:
            fFields[fFolderField] = path;
            commitField(fFolderField);
            repaint();
            break;
        case FolderPicker::Status::Unavailable: {
            const bool nam = fFolderField == kFieldNamDir;
            browse(nam ? BrowseTarget::NamDir : BrowseTarget::IrDir,
                   nam ? "Pick any file in your NAM folder" : "Pick any file in your IR folder",
                   nam ? fSettings.namDir : fSettings.irDir);
            break;
        }
        default:
            break;
        }
    }

    void browse(BrowseTarget target, const char* title, const std::string& startDir)
    {
        fBrowseTarget = target;
        FileBrowserOptions options;
        options.title = title;
        if (!startDir.empty())
            options.startDir = startDir.c_str();
        openFileBrowser(options);
    }

    // Ends editing a text field; folder fields are saved to the settings (commit) or restored
    void blurField(bool commit)
    {
        const int field = fFocusedField;
        if (field < 0)
            return;
        fFocusedField = -1;
        if (!commit)
            fFields[field] = fFieldBeforeEdit;
        else
            commitField(static_cast<Field>(field));
        if (field == kFieldPresetRename)
            fPresetRenaming.clear(); // done or called off
        if (field == kFieldPresetNewFolder)
            fPresetNewFolder = false;
        repaint();
    }

    void commitField(Field field)
    {
        if (field == kFieldPresetRename)
        {
            commitPresetRename();
            return;
        }
        if (field == kFieldPresetNewFolder)
        {
            commitPresetNewFolder();
            return;
        }
        if (field == kFieldNamDir || field == kFieldIrDir)
        {
            const bool nam = field == kFieldNamDir;
            const std::string text = expandHomePath(fFields[field]);
            if (text != (nam ? fSettings.namDir : fSettings.irDir))
                updateSettings([&](Settings& settings) { (nam ? settings.namDir : settings.irDir) = text; });
            fFields[field] = shortenHomePath(text);
        }
        else if (const int param = looperFieldParam(field); param >= 0)
        {
            // a number sets the control (clamped to its range); anything else leaves it as it was
            const std::string& text = fFields[field];
            char* end = nullptr;
            const double value = std::strtod(text.c_str(), &end);
            if (end != text.c_str() && std::isfinite(value))
                setValue(looperParam(param), static_cast<float>(std::round(value)));
            fFields[field] = std::to_string(looperInt(param));
        }
    }

    // The editor of the focused field, in step with its text (which other code may have set meanwhile)
    TextEdit& focusedEdit()
    {
        if (fFocusedField >= 0 && fEdit.text != fFields[fFocusedField])
            fEdit.setText(fFields[fFocusedField]);
        fEdit.clamp();
        return fEdit;
    }

    void pasteInto(TextEdit& edit)
    {
        size_t size = 0;
        const void* data = getClipboard(size);
        if (data == nullptr)
            return;
        std::string text(static_cast<const char*>(data), size);
        // a pasted line break or tab reads as a space
        for (char& c : text)
            if (c == '\n' || c == '\r' || c == '\t')
                c = ' ';
        while (!text.empty() && (text.back() == ' ' || text.back() == '\0'))
            text.pop_back();
        edit.insert(text);
    }

    void copyText(const std::string& text)
    {
        if (!text.empty())
            setClipboard("text/plain", text.data(), text.size());
    }

    // The character boundary in a field nearest to x, from where its text was last drawn
    size_t fieldPosAt(int field, float x) const
    {
        const FieldLayout& layout = fFieldLayout[field];
        size_t best = 0;
        float bestDistance = 1e9f;
        for (size_t i = 0; i < layout.offsets.size(); ++i)
        {
            const float distance = std::fabs(layout.xs[i] - x);
            if (distance < bestDistance)
            {
                bestDistance = distance;
                best = layout.offsets[i];
            }
        }
        return best;
    }

    // An image file (PNG, JPEG or WebP), loaded once; nullptr if it can't be loaded
    NanoImage* image(const std::string& path)
    {
        if (path.empty())
            return nullptr;
        auto it = fImages.find(path);
        if (it == fImages.end())
        {
            it = fImages.emplace(path, std::make_unique<NanoImage>()).first;
            // readLibraryFile(): a sidecar image may be inside a zip, next to its model
            if (const std::optional<std::string> bytes = readLibraryFile(path))
                loadImage(*it->second, reinterpret_cast<const uchar*>(bytes->data()), static_cast<uint>(bytes->size()));
            // damaged, not an image, or past decodeRaster()'s size limits
            if (!it->second->isValid())
                d_stderr2("Lunar Rig: can't load image %s (use a PNG, JPEG or WebP of up to 50 megapixels)", path.c_str());
        }
        return it->second->isValid() ? it->second.get() : nullptr;
    }

    // The user's own image for a block (UserImages.hpp) if it has one and it's still in the library, else its
    // type's built-in image (or its thumbnail) if it has one
    NanoImage* blockImage(const BlockState& block, bool thumb = false)
    {
        if (NanoImage* img = userImage(block))
            return img;
        if (NanoImage* img = sidecarImage(block))
            return img;
        return stockImage(block, thumb);
    }

    // The sidecar image next to a NAM or IR block's file ("My Amp.png" next to "My Amp.nam"; owner, 2026-12-07),
    // unless the user picked the stock image over it (kStockImageId)
    NanoImage* sidecarImage(const BlockState& block)
    {
        if (block.image == kStockImageId)
            return nullptr;
        const std::string sidecar = sidecarPath(block);
        return sidecar.empty() ? nullptr : image(sidecar);
    }

    // The sidecar image of a NAM or IR block's file, "" if it has none
    std::string sidecarPath(const BlockState& block)
    {
        if (block.typeId != kNamBlockDescriptor.typeId && block.typeId != kIrBlockDescriptor.typeId)
            return {};
        return sidecarFor(block.config.value("path", std::string()));
    }

    // The sidecar image of a file, "" if it has none. Looked up again every couple of seconds (a zip's every 15), so
    // one the user puts next to the file, changes or removes outside Lunar Rig shows up by itself.
    std::string sidecarFor(const std::string& file)
    {
        if (file.empty())
            return {};
        const auto now = std::chrono::steady_clock::now();
        auto it = fSidecars.find(file);
        const bool archived = splitArchivePath(file).has_value();
        if (it != fSidecars.end() && now - it->second.checked < std::chrono::seconds(archived ? 15 : 2))
            return it->second.image;
        if (it == fSidecars.end())
            it = fSidecars.emplace(file, SidecarCheck {}).first;
        SidecarCheck& check = it->second;
        check.checked = now;
        const std::string image = findSidecarImage(file);
        int64_t mtime = 0;
        if (!image.empty())
        {
            std::error_code ec;
            const std::optional<ArchivePath> inZip = splitArchivePath(image);
            const auto time = std::filesystem::last_write_time(pathFromUtf8(inZip ? inZip->archive : image), ec);
            if (!ec)
                mtime = static_cast<int64_t>(time.time_since_epoch().count());
        }
        if (image != check.image || mtime != check.mtime)
        {
            // a changed image is decoded again
            if (!check.image.empty())
                fImages.erase(check.image);
            fImages.erase(image);
            check.image = image;
            check.mtime = mtime;
            repaint();
        }
        return check.image;
    }

    // Forgets what's known about a file's sidecar, so the next look finds it at once
    void forgetSidecar(const std::string& file)
    {
        if (auto it = fSidecars.find(file); it != fSidecars.end())
        {
            fImages.erase(it->second.image);
            fSidecars.erase(it);
        }
    }

    // A block's own built-in image: IR blocks show their cab image (cabImageFor()), NAM pedal captures a generic
    // pedal (pedalImageFor()), the others their type's (typeImage())
    // The base a block's picture is shown in: its own (right-click its picture; owner, 2026-12-28), else the window's
    static ink::Base lookFor(const BlockState& block)
    {
        return block.look.empty() ? theme::base : ink::baseNamed(block.look);
    }

    NanoImage* stockImage(const BlockState& block, bool thumb)
    {
        // a tone from TONE3000: its own image
        if (NanoImage* img = toneImage(block))
            return img;
        if (block.typeId == kIrBlockDescriptor.typeId)
            return cabImage(cabImageFor(block), thumb, lookFor(block));
        if (isNamPedal(block))
            return pedalImage(pedalImageFor(block), thumb, lookFor(block));
        if (isNamAmp(block))
        {
            const std::string id = ampImageFor(block);
            return ampImage(id, thumb, lookFor(block),
                            ampTint(id, block.config.value("hash", std::string()), block.config.value("path", std::string())));
        }
        return typeImage(BlockRegistry::builtin().find(block.typeId), thumb, lookFor(block));
    }

    // A block type's built-in image: its own alien pedal (alienTypePedal(); owner, 2026-12-10), or the one
    // the user picked for the type (Settings::pedalImages["type:<typeId>"]); a pedal without one shows a generic pedal
    // picked by its typeId. NAM and IR blocks have none of their own.
    NanoImage* typeImage(const BlockDescriptor* type, bool thumb, ink::Base look = theme::base)
    {
        if (type == nullptr || type == &kNamBlockDescriptor || type == &kIrBlockDescriptor)
            return nullptr;
        if (NanoImage* img = pedalImage(typePedalImageFor(type->typeId), thumb, look))
            return img;
        return pedalImage(defaultPedalImage(type->typeId, sparePedalIds()), thumb, look);
    }

    // What a pedal type's picked image is kept under in Settings::pedalImages
    static constexpr std::string_view kTypePickPrefix = "type:";
    static std::string typePickKey(const std::string& typeId) { return std::string(kTypePickPrefix) + typeId; }
    static bool isTypePickKey(const std::string& key) { return key.rfind(kTypePickPrefix, 0) == 0; }

    // The pedal a pedal type shows: the user's pick, else its own; "" if there's none
    std::string typePedalImageFor(const std::string& typeId) const
    {
        const std::vector<std::string>& ids = builtinPedalIds();
        const auto has = [&](const std::string& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
        const auto picked = fSettings.pedalImages.find(typePickKey(typeId));
        if (picked != fSettings.pedalImages.end() && has(picked->second))
            return picked->second;
        const char* own = ownTypePedal(typeId.c_str());
        return own != nullptr && has(own) ? std::string(own) : std::string();
    }

    // A pedal type's own alien pedal
    static const char* ownTypePedal(const char* typeId) { return alienTypePedal(typeId); }

    // The generic pedals: the built-in pedal images but the block types' own rendered ones (the spares among those
    // rendered, and every photo), which NAM pedal captures and pedals with no image pick from
    static const std::vector<std::string>& sparePedalIds()
    {
        static const std::vector<std::string> ids = [] {
            std::vector<std::string> out;
            for (const std::string& id : builtinPedalIds())
                if (!isTypePedalImage(id.c_str()))
                    out.push_back(id);
            return out;
        }();
        return ids;
    }

    // A built-in generic pedal image (resources/pedals/), or its thumbnail; cached with the block types' images
    NanoImage* pedalImage(const std::string& id, bool thumb, ink::Base look = theme::base)
    {
        if (id.empty())
            return nullptr;
        const std::string key = gearKey(kPedalKey, id, look);
        return thumb ? builtinThumb(key) : builtinImage(key);
    }

    // The gear types shown as an amp head: amps, amps with their cab, outboard preamps, and models that don't say
    static bool isAmpGear(NamGear gear)
    {
        return gear == NamGear::Unknown || gear == NamGear::Amp || gear == NamGear::AmpCab || gear == NamGear::Outboard;
    }

    // A NAM block with a file whose model is an amp (isAmpGear()); one without a file keeps the drawn art
    bool isNamAmp(const BlockState& block) const
    {
        return block.typeId == kNamBlockDescriptor.typeId && !block.config.value("path", std::string()).empty()
            && isAmpGear(namGear(namFileInfo(block).gearType, block.config.value("path", std::string())));
    }

    // A built-in amp head image (resources/amps/), or its thumbnail; cached with the block types' images
    NanoImage* ampImage(const std::string& id, bool thumb, ink::Base look, uint32_t tint)
    {
        if (id.empty())
            return nullptr;
        const std::string key = gearKey(kAmpKey, id, look, tint);
        return thumb ? builtinThumb(key) : builtinImage(key);
    }

    // Which amp a NAM model is of (ampKeyOf())
    static std::string ampKey(const std::string& hash, const std::string& path)
    {
        return path.empty() ? hash : ampKeyOf(shortenHomePath(path), cabKey(hash, path));
    }

    // The colour the user picked for its face's light (Settings::ampColours); "": automatic (ampFaceColour())
    std::string ampColourPick(const std::string& hash, const std::string& path) const
    {
        if (fSettings.ampColours.empty())
            return {};
        const auto pick = fSettings.ampColours.find(ampKey(hash, path));
        return pick != fSettings.ampColours.end() ? pick->second : std::string();
    }

    // What an amp's white covering is tinted with in the Normal and Light bases: the colour its face lights in
    uint32_t ampTint(const std::string& id, const std::string& hash, const std::string& path) const
    {
        const AmpSprites* sprites = ampSprites(id.c_str());
        if (sprites == nullptr)
            return 0;
        return ampFaceColour(ampColourPick(hash, path), shortenHomePath(path), sprites->accent);
    }

    // The amp a NAM amp shows: the one the user picked for that amp (Settings::ampImages), else the one its path or hash gives
    // (ampKeyOf(): the same for every channel of one amp), as a head, or for an amp with its cab (`stack`,
    // showsHalfStack()) a half stack or combo
    std::string ampImageFor(const std::string& hash, const std::string& path, bool stack) const
    {
        const std::vector<std::string>& ids = builtinAmpIds();
        std::string picked = fSettings.ampImages.empty()
                               ? std::string()
                               : pickedAmpImage(fSettings.ampImages, ampKey(hash, path), cabKey(hash, path), stack, ids,
                                                path.empty() ? std::string() : fileStem(path));
        return picked.empty() ? defaultAmpImageFor(hash, path, stack) : picked;
    }

    std::string defaultAmpImageFor(const std::string& hash, const std::string& path, bool stack) const
    {
        const std::vector<std::string>& ids = builtinAmpIds();
        const std::string key = ampKey(hash, path);
        return stack ? defaultStackImage(key, ids, path.empty() ? std::string() : fileStem(path)) : defaultAmpImage(key, ids);
    }

    std::string ampImageFor(const BlockState& block) const
    {
        return ampImageFor(block.config.value("hash", std::string()), block.config.value("path", std::string()),
                           showsHalfStack(block));
    }

    // NAM models of an amp with its cab (gear type Amp + Cab) or a combo amp ("combo" in the file name) show a half
    // stack, so it's plain they include the speakers (owner, 2026-11-01); the other amps a head
    // (`gear` from namGear() with the file's path, so a name or folder saying "full rig", "combo", "stack", "4x12",
    // "SM57"... counts too, for files whose metadata doesn't say; owner, 2026-11-03)
    static bool showsHalfStack(NamGear gear)
    {
        return gear == NamGear::AmpCab;
    }

    bool showsHalfStack(const BlockState& block) const
    {
        return showsHalfStack(namGear(namFileInfo(block).gearType, block.config.value("path", std::string())));
    }

    static const std::vector<std::string>& photoIds(PhotoKind kind)
    {
        return kind == PhotoKind::Pedal ? builtinPedalIds() : kind == PhotoKind::Amp ? builtinAmpIds() : builtinCabIds();
    }

    // A NAM block whose file captures a pedal (its metadata's gear type)
    bool isNamPedal(const BlockState& block) const
    {
        return block.typeId == kNamBlockDescriptor.typeId
            && namGear(namFileInfo(block).gearType, block.config.value("path", std::string())) == NamGear::Pedal;
    }

    // The pedal image a NAM pedal shows: the one the user picked for it (Settings::pedalImages), else one picked by
    // its hash
    // (or, for a key of a pedal type, typePickKey(), the image that type shows)
    std::string pedalImageFor(const std::string& hash, const std::string& path) const
    {
        if (isTypePickKey(hash))
            return typePedalImageFor(hash.substr(kTypePickPrefix.size()));
        const std::vector<std::string>& ids = builtinPedalIds();
        const auto picked = fSettings.pedalImages.find(cabKey(hash, path));
        if (picked != fSettings.pedalImages.end()
            && std::find(ids.begin(), ids.end(), picked->second) != ids.end())
            return picked->second;
        return defaultPedalImageFor(hash, path);
    }

    std::string defaultPedalImageFor(const std::string& hash, const std::string& path) const
    {
        if (isTypePickKey(hash))
        {
            const char* own = ownTypePedal(hash.c_str() + kTypePickPrefix.size());
            return own != nullptr ? std::string(own) : std::string();
        }
        return defaultPedalImage(cabKey(hash, path), sparePedalIds());
    }

    std::string pedalImageFor(const BlockState& block) const
    {
        return pedalImageFor(block.config.value("hash", std::string()), block.config.value("path", std::string()));
    }

    // A built-in cab image (resources/cabs/), or its thumbnail; cached with the block types' images
    NanoImage* cabImage(const std::string& id, bool thumb, ink::Base look = theme::base)
    {
        if (id.empty())
            return nullptr;
        const std::string key = gearKey(kCabKey, id, look);
        return thumb ? builtinThumb(key) : builtinImage(key);
    }

    // What an IR's picked cab image (or a NAM pedal's picked pedal image) is stored under in the settings: its
    // content hash (its path if it has none)
    static std::string cabKey(const std::string& hash, const std::string& path) { return hash.empty() ? path : hash; }

    // The cab image an IR shows: the one the user picked for it (Settings::cabImages), else one picked by its hash
    std::string cabImageFor(const std::string& hash, const std::string& path) const
    {
        const std::vector<std::string>& ids = builtinCabIds();
        const auto picked = fSettings.cabImages.find(cabKey(hash, path));
        if (picked != fSettings.cabImages.end()
            && std::find(ids.begin(), ids.end(), picked->second) != ids.end())
            return picked->second;
        return defaultCabImage(cabKey(hash, path), path.empty() ? std::string() : fileStem(path), ids);
    }

    std::string cabImageFor(const BlockState& block) const
    {
        return cabImageFor(block.config.value("hash", std::string()), block.config.value("path", std::string()));
    }

    NanoImage* userImage(const BlockState& block)
    {
        return block.image.empty() ? nullptr : image(userImagePath(imageKindFor(block.typeId), block.image));
    }

    // What picks a block's own look in the placeholder art: its file's path
    static std::string fileLookKey(const BlockState& block) { return block.config.value("path", std::string()); }

    // An embedded image: WebP (the block images and the background) through libwebp, else what stb_image reads (PNG,
    // JPEG), into `img`; left as it was (invalid) if it doesn't decode.
    void loadImage(NanoImage& img, const unsigned char* data, unsigned int size)
    {
        // WebP through libwebp, PNG and JPEG through a current stb_image (RasterImage.cpp): never NanoVG's own
        // createImageFromMemory(), whose bundled 2016 stb_image a crafted JPEG can make write out of bounds
        RgbaImage decoded;
        if (isWebp(data, size) ? decodeWebp(data, size, decoded) : decodeRaster(data, size, decoded))
            loadImage(img, decoded);
    }

    void loadImage(NanoImage& img, const RgbaImage& decoded)
    {
        img = createImageFromRGBA(decoded.width, decoded.height, decoded.pixels.data(), IMAGE_GENERATE_MIPMAPS);
    }

    // The built-in image of a cache key (builtinData()); of kTintKey and kWhiteKey its part of the amp's light
    void loadBuiltin(NanoImage& img, const std::string& key, bool thumb)
    {
        const bool tint = key.starts_with(kTintKey), white = key.starts_with(kWhiteKey);
        const std::string id = tint || white ? key.substr(key.find(':') + 1) : std::string();
        const BuiltinImage data = builtinData(tint || white ? std::string(kLightsKey) + id : key, thumb);
        if (data.data == nullptr)
            return;
        if (key.starts_with(kPedalKey))
            return loadPainted(img, data, gearId(key, kPedalKey), gearId(key, kPedalKey), gearLook(key), thumb);
        if (key.starts_with(kCabKey) && theme::isPainted(gearLook(key)))
        {
            const std::string cab = gearId(key, kCabKey);
            return loadCovered(img, data, cab, gearLook(key), cabColour(cab.c_str()), thumb);
        }
        if (key.starts_with(kAmpKey) && theme::isPainted(gearLook(key)))
            return loadCovered(img, data, gearId(key, kAmpKey), gearLook(key), gearTint(key), thumb);
        if (!tint && !white)
            return loadImage(img, data.data, data.size);
        const AmpSprites* sprites = ampSprites(id.c_str());
        RgbaImage lights;
        if (sprites == nullptr || !decodeWebp(data.data, data.size, lights))
            return;
        const AmpLightParts parts = splitAmpLight(lights, sprites->accent);
        loadImage(img, tint ? parts.colour : parts.white);
    }

    // The window background behind the panels: the owner's image (BackgroundImage.cpp), scaled to cover the window and
    // centred; the panels over it are translucent black
    void drawBackground()
    {
        fillRect(0, 0, fWidth, fHeight, theme::background);
        if (!fBackgroundTried)
        {
            fBackgroundTried = true;
            if (theme::base == ink::Base::Darker)
                loadImage(fBackground, kBackgroundImage, kBackgroundImageSize);
            else
                loadTintedBackground();
        }
        const Size<uint> size = fBackground.getSize();
        if (!fBackground.isValid() || size.getWidth() == 0 || size.getHeight() == 0)
            return;
        const float scale = std::max(fWidth / size.getWidth(), fHeight / size.getHeight());
        const float w = size.getWidth() * scale, h = size.getHeight() * scale;
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        beginPath();
        rect(0, 0, fWidth, fHeight);
        fillPaint(imagePattern(x, y, w, h, 0.0f, fBackground, 1.0f));
        fill();
        if (theme::base == ink::Base::Darker)
            drawThemeGlows();
    }

    // Dark's and Light's background: the same image as faint gray smoke under the look's two colours, which run from the
    // top left to the bottom right
    void loadTintedBackground()
    {
        RgbaImage image;
        if (!decodeWebp(kBackgroundImage, kBackgroundImageSize, image) || image.width <= 0 || image.height <= 0)
            return;
        const ink::Look look = currentLook();
        ink::tintBackground(image.pixels, image.width, image.height, look);
        loadImage(fBackground, image);
    }

    // The theme's faint glows over the background, top right and bottom left (as in Kaia)
    void drawThemeGlows()
    {
        const ink::Theme& look = ink::themeNamed(fSettings.theme);
        const auto glow = [this](uint32_t argb, float cx, float cy, float radius) {
            if ((argb >> 24) == 0 || radius <= 0.0f)
                return;
            const Color inner(static_cast<int>((argb >> 16) & 0xff), static_cast<int>((argb >> 8) & 0xff),
                              static_cast<int>(argb & 0xff), static_cast<float>(argb >> 24) / 255.0f);
            Color outer = inner;
            outer.alpha = 0.0f;
            beginPath();
            rect(0, 0, fWidth, fHeight);
            fillPaint(radialGradient(cx, cy, 0.0f, radius, inner, outer));
            fill();
        };
        glow(look.glowA, fWidth * 0.85f, 0.0f, fWidth * 0.62f);
        glow(look.glowB, 0.0f, fHeight, fWidth * 0.5f);
    }

    // The built-in images are cached by typeId, the cab images by kCabKey and their id, the generic pedal images by
    // kPedalKey and theirs
    static constexpr float kWhiteLights = 0.3f; // how much of a pedal's lit glyph is added to a light one's printed glyph
    static constexpr std::string_view kCabKey = "cab:";
    static constexpr std::string_view kPedalKey = "pedal:";
    static constexpr std::string_view kAmpKey = "amp:";
    static constexpr std::string_view kLightsKey = "lights:"; // a pedal's or amp's "-lights" part
    static constexpr std::string_view kTintKey = "tint:";     // of an amp's, what's of its colour, in white (AmpLight.hpp)
    static constexpr std::string_view kWhiteKey = "white:";   // ... and what's white in it

    // A gear image's cache key: its kind and id, and after '@' its base's number where that isn't Darker (the dark picture)
    // An amp in the Normal and Light bases has its tint after '#' too.
    static std::string gearKey(std::string_view kind, const std::string& id, ink::Base look, uint32_t tint = 0)
    {
        std::string key = std::string(kind) + id;
        if (kind != kPedalKey && !theme::isPainted(look))
            look = ink::Base::Darker; // amps and cabinets are dark or repainted
        if (look != ink::Base::Darker)
            key += "@" + std::to_string(static_cast<int>(look));
        if (kind == kAmpKey && (look == ink::Base::Normal || look == ink::Base::Light))
            key += "#" + std::to_string(tint);
        return key;
    }

    static uint32_t gearTint(const std::string& key)
    {
        const size_t at = key.find('#');
        return at == std::string::npos ? 0u : static_cast<uint32_t>(std::strtoul(key.c_str() + at + 1, nullptr, 10));
    }

    static std::string gearId(const std::string& key, std::string_view kind)
    {
        return key.substr(kind.size(), key.find('@') - kind.size());
    }

    static ink::Base gearLook(const std::string& key)
    {
        const size_t at = key.find('@');
        return at == std::string::npos ? ink::Base::Darker : static_cast<ink::Base>(key[at + 1] - '0');
    }

    // The white covering's paint layer of an amp or cabinet, which the pale bases show (owner, 2026-12-28); none for those that are
    // white or orange anyway
    static BuiltinImage whiteData(const std::string& id, bool thumb)
    {
        return thumb ? builtinWhiteThumb(id.c_str()) : builtinWhiteImage(id.c_str());
    }

    // The dark picture of an amp or cabinet with its white covering over it, for the pale bases; as it is if it can't be
    void loadCovered(NanoImage& img, BuiltinImage dark, const std::string& id, ink::Base look, uint32_t tint, bool thumb)
    {
        const BuiltinImage white = whiteData(id, thumb);
        RgbaImage picture, layer;
        if (white.data == nullptr || !decodeWebp(dark.data, dark.size, picture) || !decodeWebp(white.data, white.size, layer))
            return loadImage(img, dark.data, dark.size);
        paintGear(picture, layer, look, tint);
        loadImage(img, picture);
    }

    // The dark picture of a cache key
    static BuiltinImage builtinData(const std::string& key, bool thumb)
    {
        if (key.starts_with(kCabKey))
        {
            const std::string id = gearId(key, kCabKey);
            return thumb ? builtinCabThumb(id.c_str()) : builtinCabImage(id.c_str());
        }
        if (key.starts_with(kPedalKey))
        {
            const std::string id = gearId(key, kPedalKey);
            return thumb ? builtinPedalThumb(id.c_str()) : builtinPedalImage(id.c_str());
        }
        if (key.starts_with(kAmpKey))
        {
            const std::string id = gearId(key, kAmpKey);
            return thumb ? builtinAmpThumb(id.c_str()) : builtinAmpImage(id.c_str());
        }
        if (key.starts_with(kLightsKey))
        {
            const std::string name = key.substr(kLightsKey.size()) + "-lights";
            return thumb ? builtinAmpPartThumb(name.c_str()) : builtinAmpPartImage(name.c_str());
        }
        return { nullptr, 0 };
    }

    // A pedal picture repainted for a base with its paint layer `name` (PedalPaint.hpp) and loaded; `dark` as it is if it
    // can't be
    void loadPainted(NanoImage& img, BuiltinImage dark, const std::string& name, const std::string& id, ink::Base look,
                     bool thumb)
    {
        const BuiltinImage paint = thumb ? builtinPaintThumb(name.c_str()) : builtinPaintImage(name.c_str());
        const AmpSprites* sprites = ampSprites(id.c_str());
        RgbaImage picture, layer;
        if (look == ink::Base::Darker || sprites == nullptr || paint.data == nullptr
            || !decodeWebp(dark.data, dark.size, picture) || !decodeWebp(paint.data, paint.size, layer))
            return loadImage(img, dark.data, dark.size);
        paintPedal(picture, layer, look, sprites->led);
        loadImage(img, picture);
    }

    // A built-in image by its cache key (one of the above and its id). Decoded when first
    // drawn; the least recently drawn ones beyond kMaxFullImages are freed (never one drawn this frame: NanoVG renders
    // at the frame's end).
    NanoImage* builtinImage(const std::string& typeId)
    {
        auto it = fBuiltinImages.find(typeId);
        if (it == fBuiltinImages.end())
        {
            it = fBuiltinImages.emplace(typeId, CachedImage { std::make_unique<NanoImage>(), 0 }).first;
            loadBuiltin(*it->second.image, typeId, false);
            if (!it->second.image->isValid())
                return nullptr; // stays in the map, empty, so it isn't looked up again
            evictBuiltinImages(typeId);
        }
        it->second.lastFrame = fFrame;
        return it->second.image->isValid() ? it->second.image.get() : nullptr;
    }

    void evictBuiltinImages(const std::string& keep)
    {
        for (;;)
        {
            size_t loaded = 0;
            auto oldest = fBuiltinImages.end();
            for (auto it = fBuiltinImages.begin(); it != fBuiltinImages.end(); ++it)
            {
                if (!it->second.image->isValid())
                    continue;
                ++loaded;
                if (it->first != keep && it->second.lastFrame < fFrame
                    && (oldest == fBuiltinImages.end() || it->second.lastFrame < oldest->second.lastFrame))
                    oldest = it;
            }
            if (loaded <= kMaxFullImages || oldest == fBuiltinImages.end())
                return;
            fBuiltinImages.erase(oldest);
        }
    }

    // A built-in image's thumbnail, for the tiles and lists
    NanoImage* builtinThumb(const std::string& typeId)
    {
        auto it = fBuiltinThumbs.find(typeId);
        if (it == fBuiltinThumbs.end())
        {
            it = fBuiltinThumbs.emplace(typeId, std::make_unique<NanoImage>()).first;
            loadBuiltin(*it->second, typeId, true);
        }
        return it->second->isValid() ? it->second.get() : nullptr;
    }

    // The cache key of a built-in image (full or thumbnail); "" for a user's
    std::string keyOf(const NanoImage& img) const
    {
        for (const auto& [key, cached] : fBuiltinImages)
            if (cached.image.get() == &img)
                return key;
        for (const auto& [key, thumb] : fBuiltinThumbs)
            if (thumb.get() == &img)
                return key;
        return {};
    }

    // The face drawn over an image: a built-in pedal's or amp's, found by its id; none on a user's image
    const PedalFace* faceOf(const NanoImage& img, const BlockDescriptor*) const
    {
        const std::string key = keyOf(img);
        if (key.starts_with(kPedalKey))
            return genericPedalFace(gearId(key, kPedalKey).c_str());
        if (key.starts_with(kAmpKey))
            return ampHeadFace(gearId(key, kAmpKey).c_str());
        return nullptr;
    }

    // A rendered head's or pedal's moving parts (PedalFaces.hpp, AmpSprites), if the image is one (full or thumbnail)
    const AmpSprites* spritesOf(const NanoImage& img) const
    {
        const std::string key = keyOf(img);
        if (key.starts_with(kAmpKey))
            return ampSprites(gearId(key, kAmpKey).c_str());
        if (key.starts_with(kPedalKey))
            return ampSprites(gearId(key, kPedalKey).c_str());
        return nullptr;
    }

    // What the knobs of a face that shows any block turn (a rendered pedal's, PedalFace knobs with an empty name;
    // owner, 2026-12-09), `count` of them, -1 for none: a NAM capture's Input, Treble and Output (Input and Output on
    // two knobs); a pedal type's own face knobs, the controls its photo's knobs turn; then its first other knobs
    static std::vector<int> genericFaceParams(const BlockDescriptor* type, size_t count)
    {
        std::vector<int> result;
        if (type == nullptr)
            return std::vector<int>(count, -1);
        const auto add = [&](const char* name) {
            for (int p = 0; p < type->numParams; ++p)
                if (std::strcmp(type->params[p].name, name) == 0
                    && std::find(result.begin(), result.end(), p) == result.end())
                    result.push_back(p);
        };
        if (type == &kNamBlockDescriptor)
        {
            if (count >= 3)
                add("Input"), add("Treble"), add("Output");
            else
                add("Input"), add("Output");
        }
        else if (const FaceParams* own = faceParams(type->typeId))
            for (const char* name : own->params)
                add(name);
        for (int p = 0; p < type->numParams && result.size() < count; ++p)
        {
            const ParamScale scale = type->params[p].scale;
            if (!type->params[p].retired
                && (scale == ParamScale::Linear || scale == ParamScale::Log || scale == ParamScale::Stepped)
                && std::find(result.begin(), result.end(), p) == result.end())
                result.push_back(p);
        }
        // a face with many knobs (the DI boxes'; owner, 2026-12-11) lays them out in the panel's order
        if (count >= 4)
            std::sort(result.begin(), result.end());
        result.resize(count, -1);
        return result;
    }

    // One of those parts ("<id>-pointer", "<id>-glow"), decoded once and kept
    NanoImage* ampPart(const std::string& name)
    {
        auto it = fAmpParts.find(name);
        if (it == fAmpParts.end())
        {
            it = fAmpParts.emplace(name, std::make_unique<NanoImage>()).first;
            const BuiltinImage data = builtinAmpPartImage(name.c_str());
            if (data.data != nullptr)
                loadImage(*it->second, data.data, data.size);
        }
        return it->second->isValid() ? it->second.get() : nullptr;
    }

    // Where a rendered part's lit LED or lamp is (LedFlare.hpp), found once from its pixels
    const FlareSpot& flareSpot(const std::string& name)
    {
        auto it = fFlareSpots.find(name);
        if (it == fFlareSpots.end())
        {
            FlareSpot spot;
            const BuiltinImage data = builtinAmpPartImage(name.c_str());
            RgbaImage image;
            if (data.data != nullptr && decodeWebp(data.data, data.size, image))
                spot = findFlareSpot(image);
            it = fFlareSpots.emplace(name, spot).first;
        }
        return it->second;
    }

    // A lit LED's flare (owner, 2026-12-10: "some kind of flare effect so that it looks brighter and more like it's
    // turned on"; all gear): a halo of its light, a hot core and a faint cross of streaks, added over the image.
    // `cx`, `cy` its centre and `r` its radius on screen. Kept small and faint (owner, 2026-12-10: "way too intense",
    // "enormous on some graphics"; then "too small": its reach halfway back): callers cap `r` by the gear's size (flareRadius()), and its colour stays in the core.
    // On a white face (`white`) added light hardly shows, so its halo is the colour itself, laid over the paint.
    void drawLedFlare(float cx, float cy, float r, const Color& colour, bool white = false)
    {
        r = std::max(r, 1.2f);
        if (white)
            for (const auto [reach, alpha] : { std::pair { 9.0f, 0.22f }, std::pair { 4.0f, 0.4f } })
            {
                beginPath();
                circle(cx, cy, r * reach);
                fillPaint(radialGradient(cx, cy, r * 0.8f, r * reach, colour.withAlpha(alpha), colour.withAlpha(0.0f)));
                fill();
            }
        const auto scaled = [](const Color& c, float k) {
            return Color(std::min(c.red * k, 1.0f), std::min(c.green * k, 1.0f), std::min(c.blue * k, 1.0f), 1.0f);
        };
        const Color none(0.0f, 0.0f, 0.0f, 1.0f);
        const Color hot(0.3f + 0.7f * colour.red, 0.3f + 0.7f * colour.green, 0.3f + 0.7f * colour.blue, 1.0f);
        const auto glow = [&](float inner, float outer, const Color& c) {
            beginPath();
            circle(cx, cy, outer);
            fillPaint(radialGradient(cx, cy, inner, outer, c, none));
            fill();
        };
        save();
        beginAdditive();
        glow(0.0f, r * 12.0f, scaled(colour, 0.06f)); // the light it throws
        glow(r * 0.55f, r * 5.0f, scaled(colour, 0.2f));
        // the streaks: a short one across, a shorter one up and down
        for (const auto [sx, sy, len] : { std::tuple { 1.0f, 0.05f, 11.0f }, std::tuple { 0.05f, 1.0f, 5.5f } })
        {
            save();
            translate(cx, cy);
            scale(sx, sy);
            beginPath();
            circle(0.0f, 0.0f, r * len);
            fillPaint(radialGradient(0.0f, 0.0f, 0.0f, r * len, scaled(hot, 0.25f), none));
            fill();
            restore();
        }
        glow(0.0f, r * 1.6f, scaled(hot, 0.6f)); // the hot core
        endAdditive();
        restore();
    }

    // A flare's radius on screen for a lit spot of `spotR` on gear drawn `gearW` wide: no bigger than a small LED's
    // on that gear, however big the lit patch (a lamp's whole jewel, a lit panel)
    static float flareRadius(float spotR, float gearW) { return std::min(spotR, gearW * 0.012f); }

    // ---- the treadles' rocking frames (owner, 2026-12-10; BlockImages.hpp)

    // Whether a rendered pedal has them
    static bool hasRockFrames(const char* id)
    {
        return builtinPedalRockImage((std::string(id) + "-0").c_str()).data != nullptr;
    }

    // Where a treadle block's treadle is, 0 heel down .. 1 toe down: what moves it (the auto pedals: where they've
    // moved it, which the DSP reports as their meter)
    float rockPosition(int block, uint32_t param) const
    {
        const BlockState& state = fChain.blocks[block];
        if (state.typeId == "autowah" || state.typeId == "laserwhammy" || state.typeId == "talkbox")
            return std::clamp(fParams[slotMeterParam(state.slot)], 0.0f, 1.0f);
        // the Volume pedal with Envelope or LFO (owner, 2026-12-10) moves its treadle itself too
        if (state.typeId == "volume" && normalized(slotParam(state.slot, kVolumeParamSource)) > 0.25f)
            return std::clamp(fParams[slotMeterParam(state.slot)], 0.0f, 1.0f);
        return std::clamp(normalized(param), 0.0f, 1.0f);
    }

    // One rocking frame of a rendered treadle, decoded once: full size for the block panel (the frames of one pedal at
    // a time are kept: only the selected block's treadle rocks there), thumbnails for the chain's tiles (owner,
    // 2026-12-11: they rock too; small, so every treadle's in the chain are kept)
    NanoImage* rockFrame(const std::string& id, int k, bool thumb, ink::Base look)
    {
        if (const std::string shown = gearKey(kPedalKey, id, look); !thumb && shown != fRockId)
        {
            fRockFrames.clear();
            fRockId = shown;
        }
        auto& cache = thumb ? fRockThumbs : fRockFrames;
        const std::string name = id + "-" + std::to_string(k);
        const std::string key = gearKey(kPedalKey, name, look);
        auto it = cache.find(key);
        if (it != cache.end())
            return it->second->isValid() ? it->second.get() : nullptr;
        if (thumb && cache.size() >= kMaxRockThumbs)
            cache.clear(); // a long chain of treadles, or ones since removed: start again
        auto img = std::make_unique<NanoImage>();
        const BuiltinImage data = thumb ? builtinPedalRockThumb(name.c_str()) : builtinPedalRockImage(name.c_str());
        if (data.data != nullptr)
            loadPainted(*img, data, name, id, look, thumb);
        it = cache.emplace(key, std::move(img)).first;
        return it->second->isValid() ? it->second.get() : nullptr;
    }

    // Draws a treadle at `position` (0 heel down .. 1 toe down) in the rect: the nearest frames, the second faded in
    // by how far between them it is; returns where it went (where `img`, the pedal's own image, would go)
    Rect drawRockingTreadle(NanoImage& img, const char* id, float position, float x, float y, float w, float h,
                            bool thumb, ink::Base look)
    {
        const Size<uint> size = img.getSize();
        if (size.getWidth() == 0 || size.getHeight() == 0)
            return {};
        const float scale = std::min(w / size.getWidth(), h / size.getHeight());
        const Rect r { x + (w - size.getWidth() * scale) / 2, y + (h - size.getHeight() * scale) / 2,
                       size.getWidth() * scale, size.getHeight() * scale };
        const float f = std::clamp(position, 0.0f, 1.0f) * (kRockFrames - 1);
        const int k0 = std::min(static_cast<int>(f), kRockFrames - 2);
        const float t = f - k0;
        const auto draw = [&](NanoImage* frame, float alpha) {
            beginPath();
            rect(r.x, r.y, r.w, r.h);
            fillPaint(imagePattern(r.x, r.y, r.w, r.h, 0.0f, *frame, alpha));
            fill();
        };
        NanoImage* a = rockFrame(id, k0, thumb, look);
        if (a == nullptr)
            return drawImageFit(img, x, y, w, h, 0.0f);
        draw(a, 1.0f);
        if (t > 0.002f)
            if (NanoImage* b = rockFrame(id, k0 + 1, thumb, look))
                draw(b, t);
        return r;
    }

    // The soft shadow gear throws from the Normal base up: the image's own outline, laid down a dozen times round a point a
    // little below it. The rect is the one the image is fitted to.
    void drawGearShadow(NanoImage& img, float x, float y, float w, float h)
    {
        const Size<uint> size = img.getSize();
        if (size.getWidth() == 0 || size.getHeight() == 0)
            return;
        const float scale = std::min(w / size.getWidth(), h / size.getHeight());
        const float dw = size.getWidth() * scale, dh = size.getHeight() * scale;
        const float reach = std::min(9.0f, h * 0.045f), drop = reach * 0.8f;
        for (int i = 0; i < 12; ++i)
        {
            const float a = static_cast<float>(i) * 2.4f, d = reach * std::sqrt((static_cast<float>(i) + 0.5f) / 12.0f);
            const float dx = x + (w - dw) / 2 + d * std::cos(a), dy = y + (h - dh) / 2 + drop + d * std::sin(a);
            Paint paint = imagePattern(dx, dy, dw, dh, 0.0f, img, 1.0f);
            paint.innerColor = paint.outerColor = Color(0.0f, 0.0f, 0.0f, 0.032f);
            beginPath();
            rect(dx, dy, dw, dh);
            fillPaint(paint);
            fill();
        }
    }

    // A pedal's light colour as print on white paint: a pale one deeper, so it shows (decal_pedals.py's glyphs too)
    static Color deepened(const Color& colour)
    {
        const auto lin = [](float v) { return std::pow(std::max(v, 0.0f), 2.2f); };
        const float y = 0.2126f * lin(colour.red) + 0.7152f * lin(colour.green) + 0.0722f * lin(colour.blue);
        const float k = std::pow(std::min(1.0f, 0.16f / std::max(y, 0.001f)), 1.0f / 2.2f);
        return Color(colour.red * k, colour.green * k, colour.blue * k);
    }

    // Draws an image scaled to fit the rect, centred, keeping its aspect ratio; returns where it went
    Rect drawImageFit(NanoImage& img, float x, float y, float w, float h, float radius)
    {
        const Size<uint> size = img.getSize();
        if (size.getWidth() == 0 || size.getHeight() == 0)
            return {};
        const float scale = std::min(w / size.getWidth(), h / size.getHeight());
        const float dw = size.getWidth() * scale, dh = size.getHeight() * scale;
        const float dx = x + (w - dw) / 2, dy = y + (h - dh) / 2;
        beginPath();
        roundedRect(dx, dy, dw, dh, radius);
        fillPaint(imagePattern(dx, dy, dw, dh, 0.0f, img, 1.0f));
        fill();
        return { dx, dy, dw, dh };
    }

    // How a list shows a built-in image: a pedal or amp lit, so what lights on it shows (owner, 2026-12-22)
    Led listLed(const NanoImage& img) const
    {
        const AmpSprites* sprites = spritesOf(img);
        return sprites != nullptr && sprites->led != 0 ? Led::On : Led::None;
    }

    // Draws a block's image, and if it's its type's built-in one, the knobs on its face (PedalFaces.cpp), turned to
    // the slot's values (slot < 0: the defaults). Interactive ones (the block panel's, `block` its position in the
    // chain) turn the same host parameters as the panel's knobs, so either turns both, and their footswitch turns the
    // block on or off. Its LEDs show `led` (Led::None: as the image has them).
    //
    // A rendered pedal (decal_pedals.py) shows any block: its knobs turn the block's face knobs
    // (genericFaceParams()), and their names and `title` (the block's name) are printed on it in its ink.
    //
    // An amp's channel LED lights in the colour its file's path names (ampChannelColour(); owner, 2026-12-23): the
    // block's, or `file` (its content hash `fileHash`) where there's no block (the lists). Its face lights in its own colour, in
    // that one if the path names it, or in the user's pick (ampFaceColour(); owner, 2026-12-24).
    //
    // A treadle rocks to where its block has it (`block` given): in the panel (interactive) and on the chain's tiles.
    void drawBlockImage(NanoImage& img, const BlockDescriptor* type, int slot, float x, float y, float w, float h,
                        float radius, bool interactive, Led led = Led::None, int block = -1,
                        const std::string& title = {}, const std::string& file = {}, const std::string& fileHash = {})
    {
        // a treadle with its rocking frames (owner, 2026-12-10; on the tiles too, 2026-12-11): drawn where the block
        // has it, or for the auto pedals where they've moved it
        const AmpSprites* sprites = spritesOf(img);
        std::optional<uint32_t> treadle;
        if (block >= 0 && sprites != nullptr && hasRockFrames(sprites->id))
            treadle = treadleParam(block);
        // a pedal repainted light (the Light and Lighter bases): what's printed on it is dark, and its light is colour, not
        // brightness
        const ink::Base shown = gearLook(keyOf(img));
        const bool white = sprites != nullptr && sprites->accent == 0 && theme::isLight(shown);
        if (theme::isPainted(theme::base))
            drawGearShadow(img, x, y, w, h);
        Rect r;
        if (treadle)
            r = drawRockingTreadle(img, sprites->id, rockPosition(block, *treadle), x, y, w, h, !interactive, shown);
        else
            r = drawImageFit(img, x, y, w, h, radius);
        const PedalFace* face = faceOf(img, type);
        if (face == nullptr || r.w <= 0.0f || type == nullptr)
            return;
        if (interactive && block >= 0 && face->footswitch.radius > 0.0f)
        {
            const float sr = face->footswitch.radius * r.w;
            const float sx = r.x + face->footswitch.x * r.w, sy = r.y + face->footswitch.y * r.h;
            fHits.push_back({ { sx - sr, sy - sr, 2 * sr, 2 * sr }, Hit::FaceSwitch, block });
        }
        // the board, over a rocker's toe switch: a press that doesn't move is the switch's (onMouse())
        if (treadle && interactive)
        {
            // a rocker is all board; a treadle with a column of knobs has its board on the left (decal_pedals.py's
            // SIDE_TREADLE_W of its 15.4 cm)
            const float right = face->knobs.empty() ? 0.96f : 0.66f;
            fHits.push_back({ { r.x + r.w * 0.03f, r.y + r.h * 0.01f, r.w * (right - 0.03f), r.h * 0.98f }, Hit::Treadle,
                              block, static_cast<float>(*treadle) });
        }
        NanoImage* pointer = sprites != nullptr ? ampPart(std::string(sprites->id) + "-pointer") : nullptr;
        const bool ampLit = sprites != nullptr && sprites->accent != 0; // an amp's lights have their own colours
        Color channel(0, 0, 0);
        unsigned lit = sprites == nullptr ? 0u : ampLit ? sprites->accent : sprites->led;
        if (ampLit)
        {
            const auto* const config = block >= 0 ? &fChain.blocks[block].config : nullptr;
            const std::string path = config != nullptr ? config->value("path", std::string()) : file;
            const std::string shown = shortenHomePath(path);
            channel = rgbColor(ampChannelColour(shown));
            if (!ampKeepsColour(sprites->id))
                lit = ampFaceColour(ampColourPick(config != nullptr ? config->value("hash", std::string()) : fileHash, path), shown, lit);
        }
        const Color accent = rgbColor(lit);
        const auto addLight = [&](NanoImage& img, float x, float y, float w, float h, const Color& tint) {
            Paint paint = imagePattern(x, y, w, h, 0.0f, img, 1.0f);
            // (a tint's alpha is how much of the light is added)
            paint.innerColor = paint.outerColor = Color(tint.red * tint.alpha, tint.green * tint.alpha, tint.blue * tint.alpha);
            beginAdditive();
            beginPath();
            rect(x, y, w, h);
            fillPaint(paint);
            fill();
            endAdditive();
        };
        // what lights with the block: its LED's light, white, added in the LED's colour, with a flare; then what else
        // does (PedalFaces.hpp, AmpSprites), over the whole image
        if (NanoImage* glow = sprites != nullptr && led == Led::On ? ampPart(std::string(sprites->id) + "-glow") : nullptr)
        {
            const Color colour = ampLit ? channel : accent;
            const float ox = r.x + sprites->onX * r.w, oy = r.y + sprites->onY * r.h;
            const float ow = sprites->onW * r.w, oh = sprites->onH * r.h;
            addLight(*glow, ox, oy, ow, oh, colour);
            const auto addLights = [&](std::string_view kind, const Color& tint) {
                const std::string key = std::string(kind) + sprites->id;
                if (NanoImage* lights = interactive ? builtinImage(key) : builtinThumb(key))
                    addLight(*lights, r.x, r.y, r.w, r.h, tint);
            };
            const Color full(1.0f, 1.0f, 1.0f);
            if (ampLit && lit != sprites->accent) // in another colour than it's rendered in
            {
                addLights(kTintKey, accent);
                addLights(kWhiteKey, full);
            }
            else
                addLights(kLightsKey, ampLit ? full : white ? accent.withAlpha(kWhiteLights) : accent);
            if (const FlareSpot& spot = flareSpot(std::string(sprites->id) + "-glow"); spot.found)
                drawLedFlare(ox + spot.x * ow, oy + spot.y * oh, flareRadius(spot.r * ow, r.w), colour, white);
        }
        // a rendered pedal: the block's name where its name goes
        const bool printsNames = sprites != nullptr && sprites->nameH > 0.0f;
        constexpr float kSmallestName = 0.7f;
        const Color ink = white ? theme::whiteInk : rgbColor(sprites != nullptr ? sprites->ink : 0u);
        if (printsNames && !title.empty() && sprites->nameH * r.h >= 6.0f)
        {
            const float size = sprites->nameH * r.h / kFontScale;
            std::string name = title;
            for (char& c : name)
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            // in Regular, a little spaced, as pedals print their names; one a little too long for its place is printed
            // smaller, not cut ("AUTO WHAMMY" beside a treadle; in steps, as letters are whole pixels wide)
            Rectangle<float> bounds;
            for (float part = 1.0f; part >= kSmallestName; part -= 0.04f)
            {
                fontSize(size * part);
                if (fUiFontSmall >= 0)
                    fontFaceId(fUiFontSmall);
                textLetterSpacing(size * part * kFontScale * 0.06f);
                if (textBounds(0, 0, name.c_str(), nullptr, bounds) <= sprites->nameW * r.w)
                    break;
            }
            name = fitText(name, sprites->nameW * r.w);
            fillColor(ink);
            textAlign(ALIGN_CENTER | ALIGN_MIDDLE);
            text(r.x + (sprites->nameX + sprites->nameW / 2) * r.w, r.y + (sprites->nameY + sprites->nameH / 2) * r.h,
                 name.c_str(), nullptr);
            textLetterSpacing(0.0f);
        }
        const std::vector<int> generic = genericFaceParams(type, face->knobs.size());
        for (size_t k = 0; k < face->knobs.size(); ++k)
        {
            const FaceKnob& knob = face->knobs[k];
            int param = -1;
            if (knob.param[0] == '\0')
                param = generic[k];
            else
                for (int p = 0; p < type->numParams; ++p)
                    if (std::strcmp(type->params[p].name, knob.param) == 0)
                        param = p;
            const float cx = r.x + knob.x * r.w, cy = r.y + knob.y * r.h, kr = knob.radius * r.w;
            // a pedal's knobs may differ in size: the pointer and the dots are the first one's
            const float relative = knob.radius / face->knobs[0].radius;
            // the rendered pointer, turned like the face knobs (pointing up at the middle of the range)
            const auto drawPointer = [&](float n) {
                if (pointer == nullptr)
                    return;
                const float half = sprites->pointerHalf * r.w * relative;
                save();
                translate(cx, cy);
                rotate((std::clamp(n, 0.0f, 1.0f) - 0.5f) * 1.5f * static_cast<float>(M_PI));
                beginPath();
                rect(-half, -half, 2 * half, 2 * half);
                fillPaint(imagePattern(-half, -half, 2 * half, 2 * half, 0.0f, *pointer, 1.0f));
                fill();
                restore();
            };
            if (param < 0)
            {
                // a rendered knob with nothing to turn (the block has fewer controls): it stays at noon
                if (sprites != nullptr)
                    drawPointer(0.5f);
                continue;
            }
            const ParamSpec& spec = type->params[param];
            const uint32_t index = slot >= 0 ? slotParam(slot, param) : 0;
            const float n = slot >= 0 ? normalized(index) : spec.toNormalized(spec.def);
            drawPointer(n);
            if (sprites != nullptr && sprites->dots > 0.0f && kr >= (ampLit ? 5.0f : 8.0f))
                drawKnobDots(cx, cy, sprites->dots * r.w * relative, n, accent, led == Led::On, white);
            // a rendered pedal's knob names, printed under them in its ink (its value while it's turned)
            if (printsNames && kr >= 6.0f)
            {
                const bool turning = interactive && slot >= 0 && fDragParam == static_cast<int>(index);
                std::string text = turning ? valueText(index) : std::string(faceKnobLabel(spec.name));
                if (!turning)
                    for (char& c : text)
                        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                const float size = std::max(5.0f, kr * 0.425f / kFontScale);
                label(cx, cy + kr * 1.625f, text.c_str(), ink, size, ALIGN_CENTER | ALIGN_MIDDLE);
            }
            if (!interactive || slot < 0)
                continue;
            if (fLearnParam == static_cast<int>(index))
            {
                beginPath();
                circle(cx, cy, kr + 4.0f);
                strokeColor(theme::accent);
                strokeWidth(1.5f);
                stroke();
            }
            // a rendered head has its knobs' names printed: only the value, while it's turned, on a dark tab (a
            // rendered pedal prints it in place of the name, above)
            if (sprites != nullptr)
            {
                if (!printsNames && fDragParam == static_cast<int>(index))
                {
                    const std::string value = valueText(index);
                    fontSize(11.0f);
                    Rectangle<float> bounds;
                    const float tw = textBounds(0, 0, value.c_str(), nullptr, bounds) + 12.0f;
                    const float ty = cy + kr * 1.6f + 4.0f;
                    beginPath();
                    roundedRect(cx - tw / 2, ty, tw, 18.0f, 4.0f);
                    fillColor(theme::popupFill);
                    fill();
                    label(cx, ty + 9.0f, value.c_str(), theme::text, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                }
            }
            // the knob's name engraved under it, its value while it's turned
            else if (kr >= 12.0f)
            {
                const bool turning = fDragParam == static_cast<int>(index);
                label(cx, cy + kr + 10.0f, turning ? valueText(index).c_str() : faceKnobLabel(spec.name),
                      theme::faceLabel, 9.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            }
            fHits.push_back({ { cx - kr, cy - kr, 2 * kr, 2 * kr }, Hit::Knob, static_cast<int>(index) });
        }
        if (!face->sliders.empty())
            drawFaceSliders(*face, type, slot, r, sprites, pointer, interactive, printsNames, ink, led);
    }

    // The dots round a rendered knob (AmpSprites::dots), eleven from its lowest to its highest: lit up to its value `n`,
    // dimmer while the block is bypassed; the unlit ones are the image's
    // (on a white pedal they're printed dots turned the colour, a deep one, as light would hardly show)
    void drawKnobDots(float cx, float cy, float radius, float n, const Color& colour, bool on, bool white = false)
    {
        if (white)
        {
            const Color deep = deepened(colour).withAlpha(on ? 1.0f : 0.35f);
            for (int i = 0; i <= 10 && static_cast<float>(i) <= n * 10.0f + 0.05f; ++i)
            {
                const float a = (static_cast<float>(i) / 10.0f - 0.5f) * 1.5f * static_cast<float>(M_PI);
                beginPath();
                circle(cx + radius * std::sin(a), cy - radius * std::cos(a), radius * (i % 5 == 0 ? 0.062f : 0.05f));
                NanoVG::fillColor(deep);
                fill();
            }
            return;
        }
        beginAdditive();
        for (int i = 0; i <= 10 && static_cast<float>(i) <= n * 10.0f + 0.05f; ++i)
        {
            const float a = (static_cast<float>(i) / 10.0f - 0.5f) * 1.5f * static_cast<float>(M_PI);
            const float dr = radius * (i % 5 == 0 ? 0.044f : 0.032f);
            const float x = cx + radius * std::sin(a), y = cy - radius * std::cos(a);
            if (on)
            {
                beginPath();
                circle(x, y, dr * 3.5f);
                fillPaint(radialGradient(x, y, dr * 0.5f, dr * 3.5f, colour.withAlpha(0.35f), colour.withAlpha(0.0f)));
                fill();
            }
            beginPath();
            circle(x, y, dr);
            fillColor(colour.withAlpha(on ? 1.0f : 0.3f));
            fill();
        }
        endAdditive();
    }

    // A pedal's sliders (owner, 2026-12-11: the EQs): each cap (the image's "pointer" part, unturned) where its control
    // is, its name under the track in the pedal's ink (its value while it's moved); drag a cap up or down
    void drawFaceSliders(const PedalFace& face, const BlockDescriptor* type, int slot, const Rect& r,
                         const AmpSprites* sprites, NanoImage* cap, bool interactive, bool printsNames,
                         const Color& ink, Led led)
    {
        // dim LEDs in the caps, in the pedal's LED colour (owner, 2026-12-11: so where they are shows at a glance),
        // and their light down the slot below them; dimmer while the block is bypassed
        const bool glows = sprites != nullptr && sprites->led != 0;
        const Color glowColor = glows ? rgbColor(sprites->led) : Color(0, 0, 0);
        const float glowLevel = led == Led::On ? 1.0f : 0.35f;
        const std::vector<int> params = genericFaceParams(type, face.sliders.size());
        const float pitch = face.sliders.size() > 1
                                ? std::fabs(face.sliders[1].x - face.sliders[0].x) * r.w
                                : face.sliders[0].width * r.w * 1.5f;
        for (size_t k = 0; k < face.sliders.size(); ++k)
        {
            const FaceSlider& slider = face.sliders[k];
            const int param = k < params.size() ? params[k] : -1;
            const float cx = r.x + slider.x * r.w;
            const float top = r.y + slider.top * r.h, bottom = r.y + slider.bottom * r.h;
            const float cw = slider.width * r.w;
            uint32_t index = 0;
            float n = 0.5f; // a slider with nothing to move (the block has fewer controls) stays in the middle
            if (param >= 0)
            {
                const ParamSpec& spec = type->params[param];
                index = slot >= 0 ? slotParam(slot, param) : 0;
                n = slot >= 0 ? normalized(index) : spec.toNormalized(spec.def);
            }
            const float cy = bottom + (top - bottom) * std::clamp(n, 0.0f, 1.0f);
            if (glows)
            {
                // the slot lit below the cap, fading toward the bottom
                const float sw = std::max(1.0f, cw * 0.12f);
                beginAdditive();
                beginPath();
                rect(cx - sw, cy, 2 * sw, bottom + cw * 0.35f - cy);
                fillPaint(linearGradient(cx, cy, cx, bottom + cw * 0.35f, glowColor.withAlpha(0.45f * glowLevel),
                                         glowColor.withAlpha(0.12f * glowLevel)));
                fill();
                endAdditive();
            }
            if (cap != nullptr && sprites != nullptr)
            {
                const float half = sprites->pointerHalf * r.w;
                beginPath();
                rect(cx - half, cy - half, 2 * half, 2 * half);
                fillPaint(imagePattern(cx - half, cy - half, 2 * half, 2 * half, 0.0f, *cap, 1.0f));
                fill();
            }
            else
            {
                beginPath();
                roundedRect(cx - cw / 2, cy - cw * 0.3f, cw, cw * 0.6f, cw * 0.1f);
                fillColor(Color(0x10, 0x10, 0x10));
                fill();
                fillRect(cx - cw * 0.42f, cy - 0.75f, cw * 0.84f, 1.5f, Color(0xf0, 0xf0, 0xf0));
            }
            if (glows)
            {
                // the cap's LED: a soft glow round its line, a little brighter on the line itself
                beginAdditive();
                beginPath();
                rect(cx - cw, cy - cw * 0.6f, 2 * cw, cw * 1.2f);
                fillPaint(boxGradient(cx - cw * 0.42f, cy - cw * 0.05f, cw * 0.84f, cw * 0.1f, cw * 0.1f, cw * 0.55f,
                                      glowColor.withAlpha(0.55f * glowLevel), glowColor.withAlpha(0.0f)));
                fill();
                beginPath();
                rect(cx - cw * 0.4f, cy - cw * 0.04f, cw * 0.8f, cw * 0.08f);
                fillColor(glowColor.withAlpha(0.5f * glowLevel));
                fill();
                endAdditive();
            }
            if (param < 0)
                continue;
            const ParamSpec& spec = type->params[param];
            const bool moving = interactive && slot >= 0 && fDragParam == static_cast<int>(index);
            // its name under the track (where the render leaves room), while it's moved its value on a dark tab
            const float labelY = bottom + cw * 1.16f;
            if (moving)
            {
                const std::string value = valueText(index);
                fontSize(11.0f);
                Rectangle<float> bounds;
                const float tw = textBounds(0, 0, value.c_str(), nullptr, bounds) + 12.0f;
                beginPath();
                roundedRect(cx - tw / 2, labelY - 9.0f, tw, 18.0f, 4.0f);
                fillColor(theme::popupFill);
                fill();
                label(cx, labelY, value.c_str(), theme::text, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            }
            else if (printsNames && cw >= 9.0f)
            {
                std::string text = faceKnobLabel(spec.name);
                for (char& c : text)
                    c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                const float size = std::max(4.5f, cw * 0.45f / kFontScale);
                fontSize(size);
                text = fitText(text, pitch * 0.98f);
                label(cx, labelY, text.c_str(), ink, size, ALIGN_CENTER | ALIGN_MIDDLE);
            }
            if (!interactive || slot < 0)
                continue;
            const float pad = cw * 0.35f; // the cap's half height, and a little
            if (fLearnParam == static_cast<int>(index))
            {
                beginPath();
                roundedRect(cx - pitch * 0.45f, top - pad - 2.0f, pitch * 0.9f, bottom - top + 2 * pad + 4.0f, 3.0f);
                strokeColor(theme::accent);
                strokeWidth(1.5f);
                stroke();
            }
            fHits.push_back({ { cx - pitch * 0.48f, top - pad, pitch * 0.96f, bottom - top + 2 * pad },
                              Hit::FaceSlider, static_cast<int>(index), pad });
        }
    }

    // An LED: a lit lens with its glow, or a dark one, both with a little bezel and a highlight
    void drawLed(float cx, float cy, float r, const Color& color, bool lit)
    {
        if (lit)
        {
            beginPath();
            circle(cx, cy, r * 3.2f);
            fillPaint(radialGradient(cx, cy, r * 0.6f, r * 3.2f, color.withAlpha(0.5f), color.withAlpha(0.0f)));
            fill();
        }
        beginPath();
        circle(cx, cy, r * 1.15f);
        fillColor(Color(0x05, 0x05, 0x05));
        fill();
        Color inner = color, outer = color;
        if (lit)
        {
            inner.interpolate(Color(1.0f, 1.0f, 1.0f), 0.55f);
        }
        else
        {
            inner.interpolate(Color(0, 0, 0), 0.72f);
            outer.interpolate(Color(0, 0, 0), 0.86f);
        }
        beginPath();
        circle(cx, cy, r);
        fillPaint(radialGradient(cx - r * 0.15f, cy - r * 0.15f, r * 0.1f, r, inner, outer));
        fill();
        beginPath();
        circle(cx - r * 0.35f, cy - r * 0.35f, r * 0.28f);
        fillColor(Color(1.0f, 1.0f, 1.0f, lit ? 0.45f : 0.18f));
        fill();
    }

    // Whether a block's file exists
    static bool fileExists(const std::string& path) { return libraryFileExists(path); }

    // Adds a block where Add Block was opened for (the end of a section, a gap, or in place of a block being
    // replaced), starting from its defaults (parameter values live in the host)
    void addBlock(const BlockDescriptor* type, nlohmann::json config, bool undoable = true)
    {
        Section section = fAddSection;
        int position = std::exchange(fAddPosition, kMaxBlocks);
        const int replace = indexOfSlot(std::exchange(fReplaceSlot, -1));
        if (replace < 0 && fChain.freeSlot() < 0)
            return;
        if (undoable)
            beginEdit();
        if (replace >= 0)
        {
            section = fChain.sectionOf(replace);
            const std::vector<int> indices = fChain.sectionIndices(section);
            position = static_cast<int>(std::find(indices.begin(), indices.end(), replace) - indices.begin());
            takeOutBlock(replace);
        }
        const int slot = fChain.freeSlot();

        BlockState block;
        block.typeId = type->typeId;
        block.slot = slot;
        block.config = std::move(config);
        markMigrated(block);

        setHostParameter(slotBypassParam(slot), 0.0f);
        for (int p = 0; p < type->numParams; ++p)
        {
            const ParamSpec& spec = type->params[p];
            block.params[p] = spec.toNormalized(spec.def);
        }
        // defaults from Settings (the user's own for the type, Set as Default, come after these)
        if (type == &kNamBlockDescriptor)
        {
            block.config["a2Size"] = fSettings.a2Lite ? 0.0 : 1.0;
            block.config[kNamToneKey] = true;
            block.params[kNamParamNormalize] = fSettings.normalize ? 1.0f : 0.0f;
        }
        else if (type == &kSamplerBlockDescriptor && !block.config.contains("path"))
        {
            // plays something from the start (owner, 2026-12-24: "a meow just like Nyan-Cat")
            block.config["path"] = std::string(kBuiltinSounds) + "/Nyan.flac";
        }
        else if (type == &kLooperBlockDescriptor)
        {
            block.config[kLooperCountInKey] = true;
            block.config[kLooperLatencyKey] = true;
        }
        else if (type == &kIrBlockDescriptor)
        {
            block.params[kIrParamNormalize] = fSettings.normalize ? 1.0f : 0.0f;
        }
        if (hasBlockDefaults(type->typeId))
            for (int p = 0; p < type->numParams; ++p)
                block.params[p] = blockDefault(*type, p);
        for (int p = 0; p < type->numParams; ++p)
            setHostParameter(slotParam(slot, p), block.params[p]);

        fChain.insert(section, position, std::move(block));
        fSelected = indexOfSlot(slot);
        fMergeSelected = false;
        sendChain();
    }

    // ---- Add Block's live preview
    // The first pick takes a snapshot of the chain (and where the block goes); each pick puts the snapshot back and
    // adds the picked block, so what's heard follows the selection. Keeping it records one undo step from the
    // snapshot; cancelling puts the snapshot back with none.

    // What identifies a row or item across frames (fRows is rebuilt as it's drawn): its file, folder or type
    static std::string pickKey(const AddRow& row)
    {
        if (!row.folder.empty())
            return "dir:" + row.folder;
        if (row.entry != nullptr)
            return "file:" + row.entry->path;
        return row.type != nullptr ? std::string("type:") + row.type->typeId : std::string();
    }

    static std::string pickKey(const AddItem& item) { return std::string("type:") + item.type->typeId; }

    void pickAddItem(const AddItem& item)
    {
        if (fPreviewing && fPickKey == pickKey(item))
            return; // already in the chain (the first click of a double-click)
        fPickKey = pickKey(item);
        fPickLabel = item.label;
        previewBlock(item.type, nlohmann::json::object());
    }

    // A row: a file or block type is previewed; a folder is only selected (Enter opens it)
    void pickAddRow(const AddRow& row)
    {
        if (fPreviewing && fPickKey == pickKey(row))
            return;
        fPickKey = pickKey(row);
        if (!row.folder.empty() || row.type == nullptr)
        {
            repaint();
            return;
        }
        fPickLabel = row.entry != nullptr ? row.entry->name : std::string(row.type->displayName);
        nlohmann::json config = nlohmann::json::object();
        if (row.entry)
            config = { { "path", row.entry->path }, { "hash", row.entry->hash } };
        previewBlock(row.type, std::move(config));
    }

    void previewBlock(const BlockDescriptor* type, nlohmann::json config)
    {
        if (!fPreviewing)
        {
            fPreviewBase = fChain;
            fPreviewBaseSelected = fSelected;
            fPreviewSection = fAddSection;
            fPreviewPosition = fAddPosition;
            fPreviewReplaceSlot = fReplaceSlot;
            fPreviewing = true;
        }
        else
        {
            restorePreviewBase();
        }
        fAddSection = fPreviewSection;
        fAddPosition = fPreviewPosition;
        fReplaceSlot = fPreviewReplaceSlot;
        addBlock(type, std::move(config), false);
    }

    // The chain as it was before the preview, its values back in the host (a replaced block's slot may have been
    // reused); not sent
    void restorePreviewBase()
    {
        fChain = fPreviewBase;
        for (const BlockState& block : fChain.blocks)
        {
            setHostParameter(slotBypassParam(block.slot), block.bypass ? 1.0f : 0.0f);
            for (int p = 0; p < kParamsPerSlot; ++p)
                setHostParameter(slotParam(block.slot, p), block.params[p]);
        }
        fSelected = fPreviewBaseSelected;
    }

    // OK, Enter or a double-click: keeps the previewed block (one undo step) and closes Add Block. On a folder row,
    // Enter opens the folder instead.
    void commitPreview()
    {
        if (!fPreviewing && fPickKey.starts_with("dir:"))
        {
            openLibraryDir(fPickKey.substr(4));
            return;
        }
        if (!fPreviewing)
            return;
        fPreviewing = false;
        fUndo.push(fPreviewBase);
        fPickKey.clear();
        closeDialog();
    }

    // Cancel, Esc, × or a click outside: the chain goes back to how it was
    void cancelPreview()
    {
        if (!fPreviewing)
            return;
        fPreviewing = false;
        fPickKey.clear();
        fAddSection = fPreviewSection;
        fAddPosition = kMaxBlocks;
        fReplaceSlot = -1;
        restorePreviewBase();
        sendChain();
    }

    // The arrow keys: the next row (dy) or, in the two-column grid of block types, the next item across (dx); each
    // one is previewed as it's reached
    void movePick(int dx, int dy)
    {
        if (fT3kPane && t3kEnabled() && fFields[kFieldSearch].empty())
            return; // TONE3000's lists are picked with the mouse
        const bool rows = !fFields[kFieldSearch].empty() || isLibraryCategory(fDialogCategory);
        if (rows)
        {
            if (dy == 0)
                return;
            const int count = static_cast<int>(fRows.size());
            int at = -1;
            for (int i = 0; i < count; ++i)
                if (!fPickKey.empty() && pickKey(fRows[static_cast<size_t>(i)]) == fPickKey)
                    at = i;
            int next = at < 0 ? (dy > 0 ? -1 : count) : at;
            do
                next += dy;
            while (next >= 0 && next < count && fRows[static_cast<size_t>(next)].heading != nullptr);
            if (next < 0 || next >= count)
                return;
            fScrollToPick = true;
            pickAddRow(fRows[static_cast<size_t>(next)]);
            return;
        }
        const std::vector<AddItem> items = addItems(fDialogCategory);
        const int count = static_cast<int>(items.size());
        if (count == 0)
            return;
        int at = -1;
        for (int i = 0; i < count; ++i)
            if (pickKey(items[static_cast<size_t>(i)]) == fPickKey)
                at = i;
        const int next = at < 0 ? 0 : fItemGrid.step(at, dx, dy);
        if (next == at || next >= count)
            return;
        fScrollToPick = true;
        pickAddItem(items[static_cast<size_t>(next)]);
    }

    // Inserts a copy of the copied block at a position in a section (past its end: at the end), with its values
    void pasteBlock(Section section, int position)
    {
        if (!gBlockClipboard || BlockRegistry::builtin().find(gBlockClipboard->typeId) == nullptr)
            return;
        if (fChain.freeSlot() < 0)
        {
            showToast("The chain is full (32 blocks)");
            return;
        }
        beginEdit();
        BlockState block = *gBlockClipboard;
        block.slot = fChain.freeSlot();
        setHostParameter(slotBypassParam(block.slot), block.bypass ? 1.0f : 0.0f);
        for (int p = 0; p < kParamsPerSlot; ++p)
            setHostParameter(slotParam(block.slot, p), block.params[p]);
        const int slot = block.slot;
        fChain.insert(section, position, std::move(block));
        fSelected = indexOfSlot(slot);
        fMergeSelected = false;
        sendChain();
    }

    // The chain with the footswitches latched now: only the DSP knows them (Block::latched())
    ChainState withLiveLatches(ChainState chain) const
    {
        for (BlockState& block : chain.blocks)
            block.latched = latchedBits(block.slot);
        return chain;
    }

    uint32_t latchedBits(int slot) const
    {
        return slot >= 0 && slot < kMaxBlocks ? static_cast<uint32_t>(fParams[slotLatchParam(slot)]) : 0u;
    }

    // restoreLatches: the chain is a preset being loaded, so its latched footswitches apply to the blocks the DSP
    // keeps too; otherwise the blocks keep theirs, and new ones get the latched state seen last
    void sendChain(bool restoreLatches = false)
    {
        ChainState chain = restoreLatches ? fChain : withLiveLatches(fChain);
        chain.restoreLatches = restoreLatches;
        for (int pedal = 0; pedal < kPedalCount; ++pedal)
            chain.pedals[static_cast<size_t>(pedal)] = fPedalBlocks[static_cast<size_t>(pedal)].config;
        const std::string json = chain.toJson();
#ifndef LUNAR_RIG_TEST_NO_STATE_MESSAGE // test builds only: behave like a host that drops state messages
        setState("chain", json.c_str());
#endif

        // Second route for hosts that drop the state message (see state/ChainExchange.hpp)
        if (fInstanceId != 0 && writeChainEdit(fInstanceId, json))
        {
            const uint32_t revision = (static_cast<uint32_t>(fParams[kParamChainRevision]) % kMaxExchangeValue) + 1;
            setHostParameter(kParamChainRevision, static_cast<float>(revision));
        }

        chainChanged();
        repaint();
    }

    void loadExchangeChain()
    {
        const std::optional<std::string> json = readLatestChain(fInstanceId);
        if (!json)
            return;
        if (std::optional<ChainState> chain = ChainState::fromJson(*json))
        {
            fChain = std::move(*chain);
            takePedals();
            retireLoopersFromHost();
            retirePolyChipsFromHost();
            retireCaposFromHost();
            fMigratedSlots = migrateBlocks(fChain);
            fSavedChain = fChain;
            fUndo.clear();
            if (fSelected >= static_cast<int>(fChain.blocks.size()))
                fSelected = fChain.blocks.empty() ? -1 : 0;
            repaint();
        }
    }

    void chainChanged()
    {
        fChainChangedAt = std::chrono::steady_clock::now();
        fStatusPending = true;
    }

    bool statusSettled() const { return std::chrono::steady_clock::now() - fChainChangedAt > kStatusGrace; }

    // Whether the host is running audio through the plugin (kParamAudioHeartbeat moved lately)
    bool audioRunning() const { return std::chrono::steady_clock::now() - fHeartbeatAt < kHeartbeatTimeout; }

    // Whether the audio engine reports a block running in this slot
    bool slotRunning(int slot) const
    {
        const uint32_t low = static_cast<uint32_t>(fParams[kParamRunningSlotsLow]);
        const uint32_t high = static_cast<uint32_t>(fParams[kParamRunningSlotsHigh]);
        return ((low | (high << 16)) >> slot) & 1u;
    }

    void releaseMomentary()
    {
        setNormalized(static_cast<uint32_t>(fMomentaryParam), 0.0f, true);
        fMomentaryParam = -1;
        fMomentaryReleasePending = false;
    }

    bool onRelease(float x, float y)
    {
        if (!fPressPreset.empty())
        {
            const std::string path = std::exchange(fPressPreset, std::string());
            if (std::exchange(fDraggingPreset, false))
            {
                fPresetClicked.clear();
                if (const HitArea* hit = hitAt(x, y); hit && hit->kind == Hit::PresetPlace
                    && hit->index < static_cast<int>(fPresetPlaces.size()) && !fPresetPlaces[hit->index].builtin)
                    movePickedPreset(path, fPresetPlaces[hit->index].folder);
            }
            repaint();
            return true;
        }
        if (fTouchListScroll || fTouchFolderScroll)
        {
            fTouchFolderScroll = false;
            fTouchListScroll = false;
            return true;
        }
        if (fPanning)
        {
            fPanning = false;
            repaint();
            return true;
        }
        if (fSelectingText)
        {
            fSelectingText = false;
            return true;
        }
        if (fScrollDragging || fListScrollDragging)
        {
            fScrollDragging = fListScrollDragging = false;
            repaint();
            return true;
        }
        if (fMomentaryParam >= 0)
        {
            // a quick click is held a moment longer (uiIdle releases it), so the DSP sees the press even if the
            // release would land in the same audio buffer
            if (std::chrono::steady_clock::now() - fMomentaryPressedAt < kMomentaryMinHold)
            {
                fMomentaryReleasePending = true;
                return true;
            }
            releaseMomentary();
            return true;
        }
        if (fTreadleParam >= 0)
        {
            editParameter(static_cast<uint32_t>(fTreadleParam), false);
            // a click that didn't rock it, on a rocker's toe: its switch
            if (fTreadleTravel < 4.0f && chainAsDrawn())
                for (const HitArea& area : fHits)
                    if (area.kind == Hit::FaceSwitch && area.index == fTreadleBlock
                        && area.rect.contains(fTreadlePressX, fTreadlePressY))
                    {
                        toggleBlockBypass(fTreadleBlock);
                        break;
                    }
            fTreadleParam = -1;
            fTreadleBlock = -1;
            return true;
        }
        if (fNumberParam >= 0)
        {
            const int param = std::exchange(fNumberParam, -1);
            if (std::exchange(fNumberMoved, false))
                editParameter(static_cast<uint32_t>(param), false);
            else
                for (int field = kFieldLooperBpm; field <= kFieldLooperPasses; ++field)
                    if (static_cast<int>(looperParam(looperFieldParam(field))) == param)
                    {
                        // a click: type over it
                        focusField(static_cast<Field>(field));
                        fEdit.selectAll();
                    }
            repaint();
            return true;
        }
        if (fDragParam >= 0)
        {
            editParameter(static_cast<uint32_t>(fDragParam), false);
            if (fDragParam == fFretboardParam)
                fFretboardUntil = std::chrono::steady_clock::now() + kFretboardLinger;
            fDragParam = -1;
            fSliderRect = Rect {};
            fFaceSliderTravel = 0.0f;
            return true;
        }
        if (fPressTile >= 0)
        {
            // (not if the chain was replaced meanwhile, by an undo or a footswitch's preset)
            if (fDraggingTile && fPressTile < static_cast<int>(fChain.blocks.size()) && fChain.blocks[fPressTile].slot == fPressSlot)
            {
                if (const DropPoint* drop = dropPointAt(x, y))
                {
                    const int slot = fChain.blocks[fPressTile].slot;
                    const ChainState before = fChain;
                    fChain.move(fPressTile, drop->section, drop->position);
                    fSelected = indexOfSlot(slot);
                    if (!(fChain == before))
                    {
                        fUndo.push(before);
                        sendChain();
                    }
                }
            }
            fPressTile = -1;
            fDraggingTile = false;
            repaint();
            return true;
        }
        return false;
    }

    // A block to come back to once a dialog has answered. The chain may have changed by then (an undo, a footswitch's
    // preset), so not its position
    struct BlockRef
    {
        int slot = -1;
        std::string typeId;
    };

    BlockRef blockRef(int index) const
    {
        const BlockState& block = fChain.blocks[static_cast<size_t>(index)];
        return { block.slot, block.typeId };
    }

    // Where it is now; -1 if it's gone
    int indexOf(const BlockRef& ref) const
    {
        const int index = indexOfSlot(ref.slot);
        return index >= 0 && fChain.blocks[static_cast<size_t>(index)].typeId == ref.typeId ? index : -1;
    }

    int indexOfSlot(int slot) const
    {
        for (int i = 0; i < static_cast<int>(fChain.blocks.size()); ++i)
        {
            if (fChain.blocks[i].slot == slot)
                return i;
        }
        return -1;
    }

    // The drop point nearest to a tile dragged with the mouse at (x, y)
    const DropPoint* dropPointAt(float x, float y) const
    {
        const int row = fChain.split && y >= fLayout.rowY[1] - kSplitRowGap / 2 ? 1 : 0;
        const float left = x - fLayout.tile / 2;
        const DropPoint* best = nullptr;
        for (const DropPoint& drop : fLayout.drops)
        {
            if (drop.row == row && (!best || std::fabs(drop.x - left) < std::fabs(best->x - left)))
                best = &drop;
        }
        return best;
    }

    // Nothing where the hit points at a block and the chain has other blocks than when it was drawn (a click queued
    // behind the one that removed a block, a footswitch's preset): it would act on another block, or past the last
    const HitArea* hitAt(float x, float y) const
    {
        const HitArea* hit = drawnHitAt(x, y);
        return hit != nullptr && pointsAtChain(hit->kind) && !chainAsDrawn() ? nullptr : hit;
    }

    bool chainAsDrawn() const
    {
        return std::equal(fChain.blocks.begin(), fChain.blocks.end(), fDrawnSlots.begin(), fDrawnSlots.end(),
                          [](const BlockState& block, int slot) { return block.slot == slot; });
    }

    // The metronome's beats lie on a ring: each one's hit has the whole ring's rectangle, and the ring says which it is
    bool onBeat(const HitArea& hit, float x, float y) const
    {
        return hit.kind != Hit::MetroAccent
               || fBeatRing.beatAt(x - fBeatRingX, y - fBeatRingY, fBeatRingInner, fBeatRingOuter) == hit.index;
    }

    const HitArea* drawnHitAt(float x, float y) const
    {
        // last drawn is on top
        size_t found = fHits.size();
        for (size_t i = fHits.size(); i-- > 0;)
        {
            if (fHits[i].rect.contains(x, y) && onBeat(fHits[i], x, y))
            {
                found = i;
                break;
            }
        }
        const bool background = found < fHits.size()
            && (fHits[found].kind == Hit::DialogBackdrop || fHits[found].kind == Hit::DialogPanel);
        if (!fSettings.touchMode || (found < fHits.size() && !background))
            return found < fHits.size() ? &fHits[found] : nullptr;

        // Touch mode: a finger is wider than a pointer, so a tap just outside a control takes the nearest one, among
        // what's drawn over the dialog it landed on (or anywhere, if it landed on nothing)
        const HitArea* nearest = nullptr;
        float best = kTouchHitSlop;
        for (size_t i = found < fHits.size() ? found + 1 : 0; i < fHits.size(); ++i)
        {
            const HitArea& hit = fHits[i];
            if (hit.kind == Hit::DialogBackdrop || hit.kind == Hit::DialogPanel || hit.kind == Hit::MetroAccent)
                continue; // (a beat's rectangle is the whole ring's)
            const float dx = std::max({ hit.rect.x - x, 0.0f, x - (hit.rect.x + hit.rect.w) });
            const float dy = std::max({ hit.rect.y - y, 0.0f, y - (hit.rect.y + hit.rect.h) });
            const float distance = std::max(dx, dy);
            if (distance <= best) // later (drawn on top) wins a tie
            {
                best = distance;
                nearest = &hit;
            }
        }
        return nearest != nullptr ? nearest : found < fHits.size() ? &fHits[found] : nullptr;
    }

    // Touch mode: a press that has stayed put long enough acts as a right-click; where that does nothing, it shows the
    // help for what's under the finger instead (there's no hovering on a touchscreen)
    void checkLongPress()
    {
        const auto held = std::chrono::steady_clock::now() - fTouchAt;
        if (!fTouchRingShown && held >= kLongPressRing)
        {
            fTouchRingShown = true;
            repaint();
        }
        if (held < kLongPress)
            return;
        fTouchPending = false;
        fTouchSwallow = true;
        repaint();
        if (onRightClick(fTouchX, fTouchY))
            return;
        if (const HitArea* hit = hitAt(fTouchX, fTouchY); hit && helpFor(*hit).body != nullptr)
        {
            fTouchHelp = true;
            fTouchHelpX = fTouchX;
            fTouchHelpY = fTouchY;
        }
    }

    // Touch mode: a ring under the finger while a press is held still, before it becomes a long press. Drawn once,
    // not animated (no animation outside the tuner)
    void drawTouchRing()
    {
        if (!fTouchPending || !fTouchRingShown)
            return;
        beginPath();
        circle(fTouchX, fTouchY, 26.0f);
        strokeColor(theme::accent.withAlpha(0.8f));
        strokeWidth(2.0f);
        stroke();
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Drawing helpers

    // ---------------------------------------------------------------------------------------------------------------
    // Ink: with a gradient on, the highlight colour (outlines, fills, knobs) is drawn with the window's paint: one
    // texture over the window, so the colours sit in the same place wherever a shape is drawn. Text keeps its plain
    // colour (see text()).

    // The colour calls below shadow NanoVG's: an ink colour gets the window's paint instead
    using NanoVG::fillColor;
    using NanoVG::strokeColor;
    using NanoVG::text;
    using NanoVG::textBox;
    void fillColor(const Color& color)
    {
        fFillColor = color;
        fFillIsInk = isInk(color);
        if (fFillIsInk)
            fillPaint(inkPaint(color.alpha));
        else
            NanoVG::fillColor(color);
    }

    // NanoVG draws glyphs with its font atlas and the paint's colour alone, and a window paint's colour is white, so
    // text can't follow the window's paint: ink text is drawn in its plain colour, the rest of the window in the paint
    float text(float x, float y, const char* string, const char* end)
    {
        return withPlainText([&] { return NanoVG::text(x, y, string, end); });
    }
    void textBox(float x, float y, float breakRowWidth, const char* string, const char* end = nullptr)
    {
        withPlainText([&] {
            NanoVG::textBox(x, y, breakRowWidth, string, end);
            return 0.0f;
        });
    }
    template <typename Draw>
    float withPlainText(Draw draw)
    {
        if (!fFillIsInk)
            return draw();
        NanoVG::fillColor(fFillColor);
        const float result = draw();
        fillPaint(inkPaint(fFillColor.alpha));
        return result;
    }
    void strokeColor(const Color& color)
    {
        if (isInk(color))
            strokePaint(inkPaint(color.alpha));
        else
            NanoVG::strokeColor(color);
    }

    // The highlight and text colours (matched by their RGB, so a faded one keeps its alpha), while a gradient is on;
    // text itself is drawn plain (see text())
    bool isInk(const Color& color) const
    {
        if (!fInkImage)
            return false;
        auto same = [&color](const Color& other) {
            return color.red == other.red && color.green == other.green && color.blue == other.blue;
        };
        // (in Dark and Light only the highlight is painted: icons and lines in the text's colour stay plain, as in the
        // mock-ups the owner picked, 2026-12-28)
        return same(theme::accent) || (theme::base == ink::Base::Darker && same(theme::text));
    }

    // The window's paint at `alpha`. A paint is taken in the coordinates the current transform gives, so the
    // window's logical rectangle is mapped back through it: the colours stay put wherever the shape is drawn.
    Paint inkPaint(float alpha)
    {
        float current[6], inverse[6];
        currentTransform(current);
        nvgTransformInverse(inverse, current);
        auto toCall = [&inverse, this](float wx, float wy, float& cx, float& cy) {
            float px = 0.0f, py = 0.0f;
            nvgTransformPoint(&px, &py, fFrameXform, wx, wy);
            nvgTransformPoint(&cx, &cy, inverse, px, py);
        };
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        toCall(0.0f, 0.0f, x0, y0);
        toCall(fWidth, fHeight, x1, y1);
        return imagePattern(x0, y0, x1 - x0, y1 - y0, 0.0f, *fInkImage, alpha);
    }

    // Makes the texture when the theme changes; on the frame, so the GL context is current
    void updateInkImage()
    {
        const std::string_view name = ink::themeNamed(fSettings.theme).name;
        const ink::Look look = currentLook();
        if (fInkTheme == name && fInkBase == look.base)
            return;
        fInkTheme = name;
        fInkBase = look.base;
        // the window behind it all and, the base changed, the gear's pictures
        fBackgroundTried = false;
        if (fGearBase != look.base)
        {
            fGearBase = look.base;
            fBuiltinImages.clear();
            fBuiltinThumbs.clear();
            fRockFrames.clear();
            fRockThumbs.clear();
            fRockId.clear();
        }
        fInkImage.reset();
        fInkPixels.clear();
        if (look.mode == ink::Mode::Solid)
            return;
        std::vector<ink::Rgb> colors;
        for (const ink::Rgb color : look.colors)
            colors.push_back(theme::isLight() ? color : ink::lighten(color));
        if (colors.empty())
            return;
        fInkPixels = ink::makeTexture(look.mode, colors);
        fInkImage = std::make_unique<NanoImage>(
            createImageFromRGBA(ink::kTextureWidth, ink::kTextureHeight, fInkPixels.data(), 0));
    }

    // The highlight colour at a point of the window: the window paint's colour there, or the accent
    Color highlightAt(float x, float y) const
    {
        if (fInkPixels.empty() || fWidth <= 0.0f || fHeight <= 0.0f)
            return theme::accent;
        const int tx = std::clamp(static_cast<int>(x / fWidth * ink::kTextureWidth), 0, ink::kTextureWidth - 1);
        const int ty = std::clamp(static_cast<int>(y / fHeight * ink::kTextureHeight), 0, ink::kTextureHeight - 1);
        const uint8_t* p = &fInkPixels[(static_cast<size_t>(ty) * ink::kTextureWidth + tx) * 4];
        return Color(p[0], p[1], p[2]);
    }

    void fillRect(float x, float y, float w, float h, const Color& color, float radius = 0.0f)
    {
        beginPath();
        if (radius > 0.0f)
            roundedRect(x, y, w, h, radius);
        else
            rect(x, y, w, h);
        fillColor(color);
        fill();
    }

    // A box: translucent black inside (the background image shows through) with a 1 px grey outline that brightens on hover. Bars are black with one dividing line on
    // their inner edge.
    void surface(float x, float y, float w, float h, float radius, Surface kind, bool hover = false)
    {
        float alpha = 0.12f;
        switch (kind)
        {
        case Surface::Bar: alpha = 0.12f; break;
        case Surface::Panel: alpha = 0.10f; break;
        case Surface::Tile: alpha = hover ? 0.30f : 0.14f; break;
        case Surface::Button: alpha = hover ? 0.32f : 0.16f; break;
        case Surface::Dialog: alpha = 0.16f; break;
        case Surface::Inset: alpha = 0.08f; break;
        case Surface::Item: alpha = hover ? 0.30f : 0.14f; break;
        case Surface::Popup: alpha = 0.16f; break;
        case Surface::PopupItem: alpha = hover ? 0.30f : 0.14f; break;
        }
        Color fill = theme::panelFill;
        switch (kind)
        {
        case Surface::Dialog: fill = theme::popupFill; break;
        case Surface::Item: fill = theme::itemFill; break;
        case Surface::Popup: fill = theme::popupFill; break;
        case Surface::PopupItem: fill = theme::popupItemFill; break;
        case Surface::Button: fill = theme::buttonFill; break;
        case Surface::Inset: fill = theme::base == ink::Base::Darker ? theme::panelFill : theme::wellFill; break;
        default: break;
        }
        fillRect(x, y, w, h, fill, radius);
        beginPath();
        if (kind == Surface::Bar)
        {
            const float ly = y > 0.5f ? y + 0.5f : y + h - 0.5f; // the top bar's bottom edge, the bottom bar's top
            moveTo(x, ly);
            lineTo(x + w, ly);
        }
        else
        {
            roundedRect(x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, radius);
        }
        strokeColor(theme::hair(alpha));
        strokeWidth(1.0f);
        stroke();
    }

    // A button that's on: an outline in its colour over a faint tint of it
    void onSurface(const Rect& r, const Color& color, float radius)
    {
        fillRect(r.x, r.y, r.w, r.h, color.withAlpha(theme::base == ink::Base::Dark ? 0.2f : 0.16f), radius);
        beginPath();
        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, radius);
        strokeColor(color);
        strokeWidth(1.0f);
        stroke();
    }

    // Jost is small for its size (a low x-height), so text is drawn larger than the sizes the layout names, and small
    // text in Regular rather than Light so it stays readable. Hides NanoVG::fontSize for everything in this class.
    void fontSize(float size)
    {
        constexpr float kSmallBelow = 13.0f; // layout sizes under this are small text
        NanoVG::fontSize(size * kFontScale);
        const FontId face = size < kSmallBelow ? fUiFontSmall : fUiFont;
        if (face >= 0)
            fontFaceId(face);
    }

    // `str` shortened with … to fit `width` at the current font size
    std::string fitText(const std::string& str, float width)
    {
        Rectangle<float> bounds;
        if (textBounds(0, 0, str.c_str(), nullptr, bounds) <= width)
            return str;
        std::string text = str;
        while (!text.empty())
        {
            popUtf8(text);
            const std::string candidate = text + "…";
            if (textBounds(0, 0, candidate.c_str(), nullptr, bounds) <= width)
                return candidate;
        }
        return "…";
    }

    void label(float x, float y, const char* str, const Color& color, float size, int align)
    {
        if (str == nullptr || str[0] == '\0')
            return;
        fontSize(size);
        fillColor(dimmed(color));
        textAlign(align);
        text(x, y, str, nullptr);
    }

    // A colour as the block panel's controls draw it: dark grey while their block is bypassed (fDimControls), so they
    // show they don't change the sound (they still turn)
    Color dimmed(const Color& color) const
    {
        if (!fDimControls)
            return color;
        if (theme::base != ink::Base::Darker) // faint in the window's own hue, on dark or pale
            return theme::textDim.withAlpha(color.alpha * (theme::textDim.isEqual(color) ? 0.55f : 0.75f));
        const float grey = (color.red + color.green + color.blue) / 3.0f * 0.42f;
        return Color(grey, grey, grey, color.alpha);
    }

    // Fades a button there's nothing to do with now, over it as it's drawn
    void veil(const Rect& r)
    {
        const Color colour = theme::base == ink::Base::Darker ? theme::background : theme::popupFill;
        fillRect(r.x, r.y, r.w, r.h, colour.withAlpha(0.6f), 6.0f);
    }

    void drawButton(const Rect& r, const char* str, bool on, const Color& onColor, Hit kind, int index)
    {
        if (on)
            onSurface(r, dimmed(onColor), 6.0f);
        else
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, r.contains(fMouseX, fMouseY));
        label(r.x + r.w / 2, r.y + r.h / 2, str, on ? onColor : theme::text, 13.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ r, kind, index });
    }

    enum class Icon { Power, Gear, TuningFork, Metronome, Loop, Up, Home, Star, Folder, Rescan, Hum, Retune,
                      New, Save, SaveAs, Export, List, Search, Pencil, Move, Trash, Footswitch, NewFolder,
                      Sliders };

    // A square button with an icon instead of a label
    void drawIconButton(const Rect& r, Icon icon, bool on, Hit kind, int index)
    {
        const bool hover = r.contains(fMouseX, fMouseY);
        if (on)
            onSurface(r, theme::accent, 6.0f);
        else
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, hover);
        drawIcon(icon, r.x + r.w / 2, r.y + r.h / 2, on ? theme::accent : theme::text);
        fHits.push_back({ r, kind, index });
    }

    // A value with its − and + in one outline: hits `index` (down) and `index` + 1 (up)
    void drawStepper(const Rect& r, const char* value, Hit kind, int index, float endW = 28.0f)
    {
        const Rect ends[2] = { { r.x, r.y, endW, r.h }, { r.x + r.w - endW, r.y, endW, r.h } };
        surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, false);
        for (int i = 0; i < 2; ++i)
        {
            const Rect& end = ends[i];
            if (end.contains(fMouseX, fMouseY))
                fillRect(end.x + 1.0f, end.y + 1.0f, end.w - 2.0f, end.h - 2.0f, theme::tileHover, 5.0f);
            label(end.x + end.w / 2, end.y + end.h / 2, i == 0 ? "−" : "+", theme::text, 15.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
            const float dx = std::round(i == 0 ? end.x + end.w : end.x) + 0.5f;
            beginPath();
            moveTo(dx, r.y + 5.0f);
            lineTo(dx, r.y + r.h - 5.0f);
            strokeColor(theme::hair(0.16f));
            strokeWidth(1.0f);
            stroke();
            fHits.push_back({ end, kind, index + i });
        }
        label(r.x + r.w / 2, r.y + r.h / 2, value, theme::text, 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // One button split in two by a divider (owner, 2026-12-21): the icon on the left (an on/off: lit while `on`), a
    // chevron on the right that opens a panel (in the highlight while `open`)
    void drawSplitButton(const Rect& r, float leftW, Icon icon, bool on, bool open, Hit leftKind, int leftIndex,
                         Hit rightKind, int rightIndex)
    {
        const bool hover = r.contains(fMouseX, fMouseY);
        if (on)
            onSurface(r, theme::accent, 6.0f);
        else
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, hover);
        const float dx = std::round(r.x + leftW) + 0.5f;
        beginPath();
        moveTo(dx, r.y + 5.0f);
        lineTo(dx, r.y + r.h - 5.0f);
        strokeColor(on ? theme::accent.withAlpha(0.5f) : theme::hair(0.16f));
        strokeWidth(1.0f);
        stroke();
        drawIcon(icon, r.x + leftW / 2, r.y + r.h / 2, on ? theme::accent : theme::text);
        drawChevron(r.x + leftW + (r.w - leftW) / 2, r.y + r.h / 2, on || open ? theme::accent : theme::text);
        fHits.push_back({ { r.x, r.y, leftW, r.h }, leftKind, leftIndex });
        fHits.push_back({ { r.x + leftW, r.y, r.w - leftW, r.h }, rightKind, rightIndex });
    }

    // A small hairline "v", for buttons that open a menu or panel
    void drawChevron(float cx, float cy, const Color& color)
    {
        beginPath();
        moveTo(cx - 4.5f, cy - 2.0f);
        lineTo(cx, cy + 2.5f);
        lineTo(cx + 4.5f, cy - 2.0f);
        strokeColor(color);
        strokeWidth(1.2f);
        lineCap(ROUND);
        lineJoin(ROUND);
        stroke();
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // A line through points around (cx, cy), in the current stroke
    void drawIconLines(float cx, float cy, std::initializer_list<std::pair<float, float>> points)
    {
        beginPath();
        bool first = true;
        for (const auto& [px, py] : points)
        {
            if (first)
                moveTo(cx + px, cy + py);
            else
                lineTo(cx + px, cy + py);
            first = false;
        }
        stroke();
    }

    // An icon about 18 px across, centred on (cx, cy)
    void drawIcon(Icon icon, float cx, float cy, const Color& color)
    {
        constexpr float pi = static_cast<float>(M_PI);
        lineCap(ROUND);
        lineJoin(ROUND);
        strokeColor(color);
        strokeWidth(1.2f); // hairline, like the rest of the UI
        switch (icon)
        {
        case Icon::Power:
            // a ring open at the top, with a bar through the gap
            beginPath();
            arc(cx, cy + 1.0f, 7.0f, -pi / 2 + 0.75f, -pi / 2 - 0.75f + 2 * pi, CW);
            stroke();
            beginPath();
            moveTo(cx, cy - 8.0f);
            lineTo(cx, cy);
            stroke();
            break;

        case Icon::Gear:
        {
            // eight teeth around a ring, outlined
            constexpr int teeth = 8;
            beginPath();
            for (int i = 0; i < teeth * 4; ++i)
            {
                const float a = (i - 1.0f) * 2 * pi / (teeth * 4);
                const float radius = (i % 4 < 2) ? 8.5f : 6.2f;
                if (i == 0)
                    moveTo(cx + std::cos(a) * radius, cy + std::sin(a) * radius);
                else
                    lineTo(cx + std::cos(a) * radius, cy + std::sin(a) * radius);
            }
            closePath();
            circle(cx, cy, 3.0f);
            stroke();
            break;
        }

        case Icon::TuningFork:
            // the tuner (owner, 2026-12-21, T1 of ten): two prongs joined by a U, on a stem, ringing
            beginPath();
            moveTo(cx - 3.5f, cy - 8.5f);
            lineTo(cx - 3.5f, cy - 1.0f);
            arc(cx, cy - 1.0f, 3.5f, pi, 0.0f, CCW);
            lineTo(cx + 3.5f, cy - 8.5f);
            moveTo(cx, cy + 2.5f);
            lineTo(cx, cy + 8.8f);
            stroke();
            beginPath();
            arc(cx, cy - 5.0f, 7.2f, pi * 160 / 180, pi * 200 / 180, CW);
            stroke();
            beginPath();
            arc(cx, cy - 5.0f, 7.2f, -pi * 20 / 180, pi * 20 / 180, CW);
            stroke();
            break;

        case Icon::Metronome:
            // the metronome (owner, 2026-12-21, N20 of the second round): four beat lights in a row like a drum
            // machine's, the downbeat lit
            beginPath();
            roundedRect(cx - 9.6f, cy - 2.4f, 3.8f, 4.8f, 1.0f);
            fillColor(color);
            fill();
            beginPath();
            roundedRect(cx - 4.5f, cy - 2.4f, 3.8f, 4.8f, 1.0f);
            roundedRect(cx + 0.7f, cy - 2.4f, 3.8f, 4.8f, 1.0f);
            roundedRect(cx + 5.8f, cy - 2.4f, 3.8f, 4.8f, 1.0f);
            stroke();
            break;

        case Icon::Hum:
        {
            // the Hum Eliminator (owner, 2026-12-21, H5 of ten): the hum and, dashed, its inverse that cancels it
            auto wave = [&](float dy, float phase, bool dashed) {
                constexpr int n = 72;
                constexpr float dash = 1.6f, gap = 1.8f;
                float run = 0.0f, px = 0.0f, py = 0.0f;
                bool drawing = false;
                beginPath();
                for (int i = 0; i <= n; ++i)
                {
                    const float t = static_cast<float>(i) / n;
                    const float x = cx - 9.0f + 18.0f * t;
                    const float y = cy + dy - 4.2f * std::sin(phase + t * 3.0f * pi);
                    if (i > 0)
                        run += std::hypot(x - px, y - py);
                    const bool on = !dashed || std::fmod(run, dash + gap) < dash;
                    if (on && !drawing)
                        moveTo(i > 0 ? px : x, i > 0 ? py : y);
                    if (on && i > 0)
                        lineTo(x, y);
                    drawing = on;
                    px = x;
                    py = y;
                }
                stroke();
            };
            wave(-0.2f, 0.0f, false);
            strokeColor(Color(color.red, color.green, color.blue, color.alpha * 0.75f));
            wave(0.2f, pi, true);
            strokeColor(color);
            break;
        }

        case Icon::Retune:
            // Retune (owner, 2026-12-25, number 19 of twenty): higher, lower; its pedal's glyph too
            for (const float k : { -1.0f, 1.0f })
            {
                const float x = cx + 3.2f * k;
                beginPath();
                moveTo(x, cy - 5.2f * k);
                lineTo(x, cy + 6.4f * k);
                moveTo(x - 2.5f, cy + 3.9f * k);
                lineTo(x, cy + 6.4f * k);
                lineTo(x + 2.5f, cy + 3.9f * k);
                stroke();
            }
            break;

        case Icon::Loop:
            // the looper's infinity sign (its block's glyph)
            beginPath();
            moveTo(cx, cy);
            bezierTo(cx - 3.0f, cy - 5.0f, cx - 9.0f, cy - 5.0f, cx - 9.0f, cy);
            bezierTo(cx - 9.0f, cy + 5.0f, cx - 3.0f, cy + 5.0f, cx, cy);
            bezierTo(cx + 3.0f, cy - 5.0f, cx + 9.0f, cy - 5.0f, cx + 9.0f, cy);
            bezierTo(cx + 9.0f, cy + 5.0f, cx + 3.0f, cy + 5.0f, cx, cy);
            stroke();
            break;

        case Icon::Up:
            // an arrow pointing up: up a folder
            beginPath();
            moveTo(cx, cy + 7.0f);
            lineTo(cx, cy - 7.0f);
            moveTo(cx - 5.5f, cy - 1.5f);
            lineTo(cx, cy - 7.0f);
            lineTo(cx + 5.5f, cy - 1.5f);
            stroke();
            break;

        case Icon::Home:
            // a house: the roof, the walls and a door
            beginPath();
            moveTo(cx - 8.0f, cy - 0.5f);
            lineTo(cx, cy - 7.5f);
            lineTo(cx + 8.0f, cy - 0.5f);
            moveTo(cx - 5.5f, cy - 2.5f);
            lineTo(cx - 5.5f, cy + 7.0f);
            lineTo(cx + 5.5f, cy + 7.0f);
            lineTo(cx + 5.5f, cy - 2.5f);
            moveTo(cx - 2.0f, cy + 7.0f);
            lineTo(cx - 2.0f, cy + 2.5f);
            lineTo(cx + 2.0f, cy + 2.5f);
            lineTo(cx + 2.0f, cy + 7.0f);
            stroke();
            break;

        case Icon::Rescan:
            // an arrow going round in a circle, open at the top right
            beginPath();
            arc(cx, cy, 6.5f, -0.1f * pi, 1.65f * pi, CW);
            stroke();
            beginPath();
            moveTo(cx + 6.6f, cy - 7.2f);
            lineTo(cx + 6.2f, cy - 2.0f);
            lineTo(cx + 1.2f, cy - 2.6f);
            stroke();
            break;

        case Icon::Star:
            // a five-pointed star
            beginPath();
            for (int k = 0; k < 10; ++k)
            {
                const float a = -pi / 2 + k * pi / 5;
                const float rr = k % 2 == 0 ? 8.5f : 3.6f;
                if (k == 0)
                    moveTo(cx + rr * std::cos(a), cy + 0.8f + rr * std::sin(a));
                else
                    lineTo(cx + rr * std::cos(a), cy + 0.8f + rr * std::sin(a));
            }
            closePath();
            stroke();
            break;

        case Icon::Folder:
            // a folder: browse for another library folder
            drawFolderIcon(cx - 10.0f, cy - 9.0f, 20.0f, 18.0f, color);
            break;

        case Icon::New:
            // a sheet with a folded corner and a plus
            drawIconLines(cx, cy, { { -5, -7.5f }, { 2, -7.5f }, { 5.5f, -4 }, { 5.5f, 7.5f }, { -5, 7.5f }, { -5, -7.5f } });
            drawIconLines(cx, cy, { { 2, -7.5f }, { 2, -4 }, { 5.5f, -4 } });
            drawIconLines(cx, cy, { { 0.2f, -1 }, { 0.2f, 4 } });
            drawIconLines(cx, cy, { { -2.3f, 1.5f }, { 2.7f, 1.5f } });
            break;

        case Icon::Save:
            // a floppy disk
            drawIconLines(cx, cy, { { -7, -7 }, { 4.5f, -7 }, { 7, -4.5f }, { 7, 7 }, { -7, 7 }, { -7, -7 } });
            drawIconLines(cx, cy, { { -4, -7 }, { -4, -2.5f }, { 3, -2.5f }, { 3, -7 } });
            drawIconLines(cx, cy, { { -4, 7 }, { -4, 1 }, { 4, 1 }, { 4, 7 } });
            break;

        case Icon::SaveAs:
            // the disk with a pencil over its corner
            drawIconLines(cx, cy, { { -1, 7 }, { -7, 7 }, { -7, -7 }, { 4.5f, -7 }, { 7, -4.5f }, { 7, -2 } });
            drawIconLines(cx, cy, { { -4, -7 }, { -4, -2.5f }, { 3, -2.5f }, { 3, -7 } });
            drawIconLines(cx, cy, { { 1.4f, 7.5f }, { 2, 4.9f }, { 7, 0 }, { 9, 2 }, { 4, 6.9f }, { 1.4f, 7.5f } });
            break;

        case Icon::Export:
            // an arrow up out of a tray
            drawIconLines(cx, cy, { { 0, 2.5f }, { 0, -7.5f } });
            drawIconLines(cx, cy, { { -3.5f, -4 }, { 0, -7.5f }, { 3.5f, -4 } });
            drawIconLines(cx, cy, { { -6.5f, 1 }, { -6.5f, 7 }, { 6.5f, 7 }, { 6.5f, 1 } });
            break;

        case Icon::List:
            // three lines with their bullets
            for (const float row : { -5.0f, 0.0f, 5.0f })
            {
                drawIconLines(cx, cy, { { -3, row }, { 7.5f, row } });
                drawIconLines(cx, cy, { { -7, row }, { -6, row } });
            }
            break;

        case Icon::Search:
            beginPath();
            circle(cx - 1.5f, cy - 1.5f, 5.0f);
            stroke();
            drawIconLines(cx, cy, { { 2.2f, 2.2f }, { 7, 7 } });
            break;

        case Icon::Pencil:
            drawIconLines(cx, cy, { { -7, 7 }, { -6, 3 }, { 4, -7 }, { 7, -4 }, { -3, 6 }, { -7, 7 } });
            drawIconLines(cx, cy, { { 1.8f, -4.8f }, { 4.8f, -1.8f } });
            break;

        case Icon::Move:
            // a folder with an arrow into it
            drawIconLines(cx, cy, { { -8, -1.5f }, { -8, -6 }, { -3, -6 }, { -1, -4 }, { 8, -4 }, { 8, 6.5f }, { -8, 6.5f }, { -8, 4 } });
            drawIconLines(cx, cy, { { -8, 1.3f }, { 3.5f, 1.3f } });
            drawIconLines(cx, cy, { { 0.7f, -1.5f }, { 3.5f, 1.3f }, { 0.7f, 4.1f } });
            break;

        case Icon::NewFolder:
            drawIconLines(cx, cy, { { -8, 6.5f }, { -8, -6 }, { -3, -6 }, { -1, -4 }, { 8, -4 }, { 8, 6.5f }, { -8, 6.5f } });
            drawIconLines(cx, cy, { { 0, -1.7f }, { 0, 4.3f } });
            drawIconLines(cx, cy, { { -3, 1.3f }, { 3, 1.3f } });
            break;

        case Icon::Trash:
            drawIconLines(cx, cy, { { -7, -5 }, { 7, -5 } });
            drawIconLines(cx, cy, { { -2.5f, -5 }, { -2.5f, -7.5f }, { 2.5f, -7.5f }, { 2.5f, -5 } });
            drawIconLines(cx, cy, { { -5.3f, -5 }, { -4.6f, 7.5f }, { 4.6f, 7.5f }, { 5.3f, -5 } });
            drawIconLines(cx, cy, { { -1.7f, -2 }, { -1.7f, 4.5f } });
            drawIconLines(cx, cy, { { 1.7f, -2 }, { 1.7f, 4.5f } });
            break;

        case Icon::Sliders:
            // three sliders, each at its own place
            for (const auto& [row, knob] : { std::pair { -5.0f, 3.0f }, { 0.0f, -3.0f }, { 5.0f, 1.0f } })
            {
                drawIconLines(cx, cy, { { -7.5f, row }, { knob - 2.0f, row } });
                drawIconLines(cx, cy, { { knob + 2.0f, row }, { 7.5f, row } });
                beginPath();
                circle(cx + knob, cy + row, 2.0f);
                stroke();
            }
            break;

        case Icon::Footswitch:
            // a stomp switch from above
            beginPath();
            circle(cx, cy, 7.5f);
            stroke();
            beginPath();
            circle(cx, cy, 4.0f);
            stroke();
            break;
        }
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Hover help: a translucent popup explaining the control under the mouse, after it rests there a moment

    struct HelpText {
        std::string title;
        const char* body = nullptr;
    };

    HelpText helpFor(const HitArea& hit) const
    {
        switch (hit.kind)
        {
        case Hit::Knob:
        case Hit::Toggle:
        case Hit::Momentary:
        case Hit::Choice:
        case Hit::FaceSlider:
        case Hit::Slider:
        case Hit::Step:
        case Hit::SetValue:
        case Hit::LooperNumber:
        {
            const uint32_t index = static_cast<uint32_t>(hit.index);
            if (!isSlot(index))
                return { globalParamSpec(index).name, globalParamHelp(index) };
            int param = -1;
            const BlockState* block = blockInSlot(slotOfParam(index, param));
            const BlockDescriptor* type = block ? BlockRegistry::builtin().find(block->typeId) : nullptr;
            if (type == nullptr || param < 0 || param >= type->numParams)
                return {};
            const char* name = slotSpec(index)->name;
            return { name, blockParamHelp(type->typeId, name) };
        }
        case Hit::Insert:
            return { "Insert Block", "Adds a new block here, between the blocks on either side." };
        case Hit::Lookahead:
            return { "Lookahead", kLookaheadHelp };
        case Hit::A2Size:
            return { "A2 Full/Lite", kA2SizeHelp };
        case Hit::ChoiceStep:
        case Hit::LookaheadStep:
            return { hit.value < 0.0f ? "Previous" : "Next",
                     hit.value < 0.0f ? "Picks the item above the current one in the menu, without opening it."
                                      : "Picks the item below the current one in the menu, without opening it." };
        case Hit::Tracking:
            return { "Tracking", kTrackingHelp };
        case Hit::Treadle:
            return { "Treadle",
                     "Drag up or down, or turn the mouse wheel over it, to rock the pedal, toe down or heel down, as "
                     "your foot would (Shift: finely; double-click: back to its default). It shows where the pedal is: on the Auto Wah and Auto "
                     "Whammy, where the envelope or LFO is rocking it as you play. Click the toe of a wah or volume "
                     "pedal without dragging to turn it on or off. Right-click to map an expression pedal to it." };
        case Hit::CabImage:
            if (hit.index >= 0 && hit.index < static_cast<int>(fChain.blocks.size()) && isNamAmp(fChain.blocks[hit.index]))
                return { "Amp Image",
                         "The amp shown for this NAM model, picked from its file's name: the captures of one amp's channels "
                         "all show the same amp, as a head, or as a half stack or combo for a model that includes its cab. "
                         "Its channel light takes the color in the file's name (green, red, amber, blue...), or else suits "
                         "the sound the name gives: clean green, crunch amber, lead red. The amp's knobs turn the block's "
                         "Input, Bass, Middle, Treble and Output, and its power button turns the block on or off. Right-click "
                         "it (or use Image…) to pick another amp, or one of your own images: a built-in pick is for every "
                         "capture of that amp, told by their names (\"Red Gain 7\" and \"Green\" of the same amp), in every "
                         "chain and preset, until you pick again or reset it to the default." };
            if (hit.index >= 0 && hit.index < static_cast<int>(fChain.blocks.size()) && isNamPedal(fChain.blocks[hit.index]))
                return { "Pedal Image",
                         "The pedal shown for this NAM pedal capture. Each capture gets one of the built-in pedals "
                         "from its file's content. Use Image… to pick another or one of your own images (right-click "
                         "it to change its look too): a built-in pick follows the file into every chain and preset, until you pick again "
                         "or reset it to the default." };
            if (hit.index >= 0 && hit.index < static_cast<int>(fChain.blocks.size())
                && fChain.blocks[hit.index].typeId == kIrBlockDescriptor.typeId)
                return { "Cab Image",
                         "The speaker cabinet shown for this IR. Each IR gets one of the built-in cabs from its file's "
                         "content (one of the size its name gives, like 4x12, if it gives one). Use Image… (right-click "
                         "it to show it dark or light too) to pick another or one of your own images: a built-in pick follows the IR file into "
                         "every chain and preset, until you pick again or reset it to the default. You can also "
                         "right-click an IR in Add Block." };
            if (treadleParam(hit.index))
                return { "Pedal",
                         "This block's pedal. Right-click it and choose MIDI Learn, then rock your expression pedal "
                         "(or a MIDI wah or volume pedal): from then on it moves the pedal, as the Position or "
                         "Volume knob. The same menu clears the mapping, Look shows this one pedal darker or lighter "
                         "than the rest, and Image… shows one of your own images instead." };
            return { "Block Image",
                     "This block's image. Right-click it to show this one darker or lighter than the rest (Look), or use "
                     "Image… to show one of your own images instead." };
        case Hit::AmpColourPick:
            if (hit.index == -2)
                return { "Auto",
                         "The amp's face lights in its own color, or in its channel's when the file's name says one: red "
                         "for \"Red\", green for \"Green\"." };
            if (hit.index == -1)
                return { "Original", "The amp's face always lights in its own color, whatever channel the file names." };
            return { "Light Color",
                     "Lights the amp's face in this color, for this model and the others of the same amp, whichever "
                     "image they show, except an orange one, which keeps its own. The small channel light keeps the channel's color." };
        case Hit::CabChoose:
            if (hit.index < 0)
                return { "Reset to Default",
                         fCabKind == PhotoKind::Pedal
                             ? "Shows the pedal this capture gets by default again: picked from its file's content."
                         : fCabKind == PhotoKind::Amp
                             ? "Shows the amp this model gets by default again: picked from its file's content (and "
                               "for a head, its name)."
                             : "Shows the cab this IR gets by default again: picked from its file's content." };
            return {};
        case Hit::BlockImage:
            return { "Image",
                     "Picks the image this block shows: its stock image (for IRs and NAM models, any of the built-in "
                     "cabs, pedals, amp heads or half stacks) or one of your own, from your library of amp, cab or "
                     "pedal images. Add a photo of your real gear (PNG, JPEG or WebP) and pick it. For a NAM model or IR you "
                     "can instead save it next to the file, with the same name (My Amp.png next to My Amp.nam): an "
                     "image put there by hand shows up by itself too. Your images are shown as they "
                     "are, with no knobs, power light or footswitch on them. Deleting an image from the library puts "
                     "the stock image back on the blocks that used it. Right-clicking the block's image opens the "
                     "same chooser." };
        case Hit::SamplerFile:
            return { "Sample",
                     "Opens the sample browser, to choose the sound this Sampler plays: a WAV, AIFF, FLAC or MP3 file "
                     "(the first 30 seconds of it). Open a folder, a zip or an MPC expansion (.xpn) in it and click "
                     "through its samples: each one plays as you click it, and stays picked. Lunar Rig finds the note "
                     "it's at, shown under the block's name, and plays it at every note you pick from there, at its own "
                     "speed. If the note it found is wrong, correct it with Tune. Exported presets carry the sample "
                     "with them when Export with files is on in the settings." };
        case Hit::SamplerStep:
            return { hit.value < 0.0f ? "Previous sample" : "Next sample",
                     hit.value < 0.0f
                         ? "Picks the sample before this one in its folder, zip or expansion, and plays it, without "
                           "opening the browser."
                         : "Picks the sample after this one in its folder, zip or expansion, and plays it, without "
                           "opening the browser." };
        case Hit::SampleRow:
            return {};
        case Hit::HumProfile:
            return { "Profile",
                     "Saves and loads hum profiles: what the Hum Eliminator has learned about your hum, kept under a "
                     "name (\"Boden 7\") in the hum-profiles folder of the settings folder. Load the one for the "
                     "guitar and room you're playing in and it takes the hum away at once, with nothing to learn: "
                     "loading one sets Learning to Hold, so it stays exactly as it was saved. To make or retrain one: "
                     "press Learn, turn the guitar every way with the strings muted until the Learned meter is full, "
                     "then open this and Save under its name. One profile usually covers all of a guitar's pickups, "
                     "which hear the same hum; Stack adds another pickup's or another room's to it. Default makes one "
                     "load by itself whenever the pedal is switched on." };
        case Hit::HumProfileStep:
            return { hit.value < 0.0f ? "Previous profile" : "Next profile",
                     hit.value < 0.0f ? "Loads the hum profile before this one (by name), without opening the list."
                                      : "Loads the hum profile after this one (by name), without opening the list." };
        case Hit::HumProfileRow:
            return {};
        case Hit::HumProfileDelete:
            return { "Delete", "Deletes this hum profile's file. Click again to confirm. Blocks that loaded it keep "
                               "what it held." };
        case Hit::HumProfileDefault:
            return { "Default",
                     "Makes this the default profile: whenever the Hum Eliminator is switched on, in any project, it "
                     "loads it and takes the hum away at once, instead of learning it afresh. Another profile you load, "
                     "or what you teach it with Learn, stays until you close the plugin or project. Click again to "
                     "have no default: then it learns each time it's switched on, with Learning on Auto." };
        case Hit::HumProfileStack:
            return { "Stack",
                     "Adds what the Hum Eliminator has learned now to this profile, so one profile covers both: another "
                     "pickup's hum, or another room's. Save a profile first; then switch to the other pickup, press "
                     "Learn, turn the guitar every way with the strings muted until the Learned meter is full, and "
                     "click Stack on that profile. Hums much alike, as one guitar's pickups' usually are, are joined "
                     "into one. Others are kept side by side, up to six, and it uses the one it hears, changing "
                     "over within about a second of not playing." };
        case Hit::HumProfileSave:
            return { "Save", "Saves what the Hum Eliminator has learned now under the name typed, replacing a profile with the "
                             "same name." };
        case Hit::SampleUp:
            return { "Up", "Goes up a level: out of a folder, or out of a zip or expansion to the folder it's in." };
        case Hit::SampleBuiltin:
            return { "Included", "The sounds that come with Lunar Rig: cats, a dog, a cow, a kazoo and more. All public domain." };
        case Hit::SampleOpenFile:
            return { "Open File",
                     "Opens a sample file, a zip or an Akai MPC expansion (.xpn) from anywhere. A zip or expansion "
                     "opens in the browser like a folder; a sample is picked and the browser shows the folder it's in." };
        case Hit::SampleOpenFolder:
            return { "Open Folder", "Opens a folder of samples from anywhere in the browser." };
        case Hit::SetDefaults:
            return { "Set as Default",
                     "Makes this block's current settings the ones new blocks of its type start with, in every "
                     "instance, instead of the stock ones. Double-clicking a control (or Reset to default in its "
                     "menu) goes back to your default too. Blocks already in a chain don't change. Clear Default "
                     "puts the stock settings back." };
        case Hit::ClearDefaults:
            return { "Clear Default",
                     "Forgets the settings you saved with Set as Default for this block type: new blocks start with "
                     "the stock settings again. Blocks already in a chain don't change." };
        case Hit::ImageAdd:
            return { "Add Image",
                     "Picks an image file (PNG, JPEG or WebP) and copies it into your library, so it stays "
                     "even if you move or delete the original, and shows it on this block." };
        case Hit::SidecarAdd:
            return { "Add Next to File",
                     "Picks an image file (PNG, JPEG or WebP) and saves a copy next to this block's NAM model or IR, "
                     "with the same name (My Amp.png next to My Amp.nam): a sidecar image. Every block that uses the "
                     "file shows it, in every project and preset, and it moves with the file. Replaces a sidecar "
                     "the file already has. You can also put one there yourself: Lunar Rig finds it on its own." };
        case Hit::T3kOpen:
            return { "TONE3000",
                     "Tones from TONE3000 (tone3000.com): a free library of NAM captures and IRs of real amps, pedals "
                     "and cabs, made by musicians around the world. Sign in once, then pick from your favorites, your "
                     "uploads and your downloads, or browse the whole library in your browser. A model you pick is "
                     "downloaded and heard in the chain like any other; Add keeps it." };
        case Hit::T3kContinue:
            return { "Continue",
                     "Opens TONE3000 in your browser to sign in (or make a free account) and pick a tone. The tone "
                     "comes back here by itself. Lunar Rig keeps your sign-in in your system's keychain, for every "
                     "instance; sign out in Settings." };
        case Hit::T3kSignIn:
            return { "Sign In",
                     "Opens TONE3000 in your browser to sign in (or make a free account), then pick a tone if you like." };
        case Hit::T3kCancel:
            return { "Cancel", "Stops waiting for your browser. Nothing you picked there comes back." };
        case Hit::T3kOpenPage:
            return { "Open the Page Again",
                     "Opens TONE3000's page in your browser again, if it didn't come up or you closed it." };
        case Hit::T3kTab:
            return { "Your Tones",
                     "Favorites: the tones you starred on TONE3000. Created: the ones you uploaded. Downloaded: the "
                     "ones you've downloaded before. Trending and Latest: TONE3000's top ten right now. Click a tone "
                     "for its details and models." };
        case Hit::T3kBrowse:
            return { "Browse TONE3000",
                     "Opens TONE3000's library in your browser, to search everything there and pick a tone (NAM "
                     "models or IRs, as the buttons beside it say). The tone comes back here with its models." };
        case Hit::T3kFormat:
            return { "NAM or IR",
                     "What Browse TONE3000 looks for: NAM models (amps, pedals, rigs) or IRs (speaker cabinets)." };
        case Hit::T3kTone:
            return { "Tone", "Shows this tone's details and its models, to pick one to hear." };
        case Hit::T3kMore:
            return { "More", "Loads the next page of this list." };
        case Hit::T3kRetry:
            return { "Try Again", "Asks TONE3000 again." };
        case Hit::T3kBack:
            return { "Back", "Back to your lists." };
        case Hit::T3kArch:
            return { "Architecture",
                     "Which kind of NAM model to list: A2 (the newest, and the lightest to run), A1 (the original "
                     "standard models) or Custom (others the creator trained). They sound alike; A2 uses less CPU." };
        case Hit::T3kModel:
            return { "Model",
                     "Downloads this model (only the first time) and puts it in the chain to hear it; double-click, "
                     "Add or Enter keeps it. Its creator's name, the tone's licence and a link to its page go with the "
                     "block, and with presets made from it (presets carry where it came from, not the file, so "
                     "anyone opening one gets it from TONE3000)." };
        case Hit::T3kLink:
            return { "TONE3000", "Opens this page of tone3000.com in your browser." };
        case Hit::T3kBlock:
            return { "From TONE3000",
                     "This block's tone came from TONE3000. Click to see its details and models, to pick another "
                     "model of the same tone." };
        case Hit::T3kGet:
            return { "Get from TONE3000",
                     "This block's model came from TONE3000 but isn't on this computer (a preset or project from "
                     "another one, or a cleared cache). Downloads it again, signing you in first if needed." };
        case Hit::T3kSignOut:
            return { "Sign Out",
                     "Signs out of TONE3000 in every instance and deletes your sign-in from this computer. Blocks "
                     "already loaded keep working." };
        case Hit::SettingsTone3000:
            return { "TONE3000",
                     "Shows TONE3000 in Add Block: tones from tone3000.com's library of NAM captures and IRs. Off "
                     "hides it; blocks already loaded from it keep working." };
        case Hit::SidecarChoose:
            return { "Next to the File",
                     "The image next to this block's file with the same name (My Amp.png next to My Amp.nam): its "
                     "sidecar image, shown on every block that uses the file unless you pick another here. Put one "
                     "there yourself, or use Add Next to File; rename or delete it to stop showing it." };
        case Hit::Split:
            return { "Split",
                     "Splits the chain here into two parallel paths, A and B, which both start empty. Add blocks to "
                     "each with its +; the merge after them mixes the two back together. One split at a time." };
        case Hit::PhaseFix:
            return { "Out of Phase",
                     "Lunar Rig compared the NAM and IR blocks in the two branches by playing a quiet test signal through "
                     "copies of them, and one branch comes out with its polarity flipped against the other. Merged, "
                     "the two cancel each other's low end, so the sound goes thin. Click to flip the Invert switch "
                     "named here; the warning goes away once they're in phase. The check runs in the background each "
                     "time the branches' amps, cabs, their settings or Align change." };
        case Hit::CabWarning:
            if (cabProblem(hit.index) == CabProblem::TwoCabs)
                return { "Two Cabs",
                         "This NAM model was captured with its cab (Amp + Cab), so it already sounds like an amp "
                         "through a speaker. An IR block (or a cabinet model) after it adds a second cab, which "
                         "usually sounds muffled and boxy. Bypass or remove the IR, or use an amp-only model." };
            return { "No Cab",
                     "This NAM model is an amp without its cab (Amp Head), so on its own it sounds harsh and fizzy, "
                     "like an amp's output without a speaker. Add an IR block after it, or a cabinet model, for the "
                     "sound of the amp through a speaker cab. With a split, each path after it needs one." };
        case Hit::Latency:
            return { "Latency",
                     "How late the guitar comes out of Lunar Rig, in milliseconds, and in samples as reported to your DAW, "
                     "whose plugin delay compensation (PDC) lines the track up with the others by it on playback. It "
                     "changes as you add, remove and set pedals: a pitch shifter is a few milliseconds late, a synth "
                     "must hear a note before it plays it (about 15 ms), and Lookahead adds what it says. It's a typical "
                     "note's: low strings take longer. A pedal with your dry guitar as loud beside it adds nothing. Your "
                     "audio interface's own latency isn't in it, and no compensation makes live playing feel quicker." };
        case Hit::NoLoudness:
            return { "No Loudness",
                     "This NAM model's file doesn't say how loud it is, so Normalize can't bring it to the level "
                     "set in Settings: it plays at whatever level it was captured at, which may be much louder or "
                     "quieter than your other models. Set its Output by ear. Models made with a recent NAM trainer "
                     "store their loudness; training the model again with one adds it." };
        case Hit::Tile:
            if (hit.index >= 0 && hit.index < static_cast<int>(fChain.blocks.size()))
                return typeHelp(BlockRegistry::builtin().find(fChain.blocks[hit.index].typeId));
            return {};
        case Hit::DialogItem: {
            const std::vector<AddItem> items = addItems(fDialogCategory);
            return hit.index >= 0 && hit.index < static_cast<int>(items.size()) ? typeHelp(items[hit.index].type)
                                                                                 : HelpText {};
        }
        case Hit::ListRow:
            // built-in blocks in the search results (library files are just files of the NAM or IR block)
            if (hit.index >= 0 && hit.index < static_cast<int>(fRows.size()) && fRows[hit.index].entry == nullptr
                && fRows[hit.index].folder.empty())
                return typeHelp(fRows[hit.index].type);
            if (hit.index >= 0 && hit.index < static_cast<int>(fRows.size()) && fRows[hit.index].entry != nullptr
                && fRows[hit.index].type == &kIrBlockDescriptor)
                return { fRows[hit.index].entry->name,
                         "Click to hear this IR in the chain, double-click to add it. Right-click it to pick the cab "
                         "image it shows, here and in every chain and preset." };
            return {};
        case Hit::MetroAccent:
            return { "Beat " + std::to_string(hit.index + 1), globalParamHelp(kParamMetroAccent1) };
        case Hit::MetroNoteValue:
            return { "Note Value", globalParamHelp(kParamMetroNoteValue) };
        case Hit::MetroGrouping:
            return { "Beat Grouping", globalParamHelp(kParamMetroGrouping) };
        case Hit::MetroSubdivision:
            return { "Subdivision", globalParamHelp(kParamMetroSubdivision) };
        case Hit::Tap:
            return { "Tap Tempo",
                     "Click this button in time with the music, four times or more, and the metronome takes the "
                     "tempo you tap. The T key does the same while the metronome panel is open." };
        case Hit::LooperSave:
            return { "Save the Loop",
                     "Saves the loop, all its passes as you hear them, to a file: a 24-bit WAV, which any DAW or audio "
                     "program opens, or a FLAC, just as good and about half the size. Use it to keep an idea, or to "
                     "take it into your DAW. It works while the loop plays or is stopped." };
        case Hit::LooperOptions:
            return { "Click, Latency and Tap",
                     "Opens the looper settings you set once: how loud the click is, the latency that lines the loop "
                     "up with your playing, and Tap, to tap in the tempo." };
        case Hit::LooperSeek:
            return { "Loop Start",
                     "Click the timeline to set where Play starts the loop, marked with a flag; a loop that's playing "
                     "jumps there at once. Right-click it, or click at the very start, to start from the beginning "
                     "again. Clearing the loop puts it back at the start." };
        case Hit::LooperDeletePass:
            return { "Delete Pass " + std::to_string(hit.index + 1),
                     "Deletes this pass from the loop, keeping the others; the passes after it move up. Click once, "
                     "then click Delete? to confirm. There's no undo. A pass that's being recorded can't be deleted, "
                     "and deleting the only pass left clears the loop." };
        case Hit::LooperPanel:
            return { "Looper",
                     "Opens the looper in place of the chain. It records what you hear, after the whole rig, and "
                     "keeps playing when you load another preset, so you can loop a part with one sound and play "
                     "over it with another. The dot on this button shows its state while the page is closed: red "
                     "recording, amber overdubbing, green playing. Map footswitches to its buttons with MIDI learn "
                     "(right-click a button)." };
        case Hit::PedalPopup:
            return hit.index == kHumPedal
                       ? HelpText { "Hum Eliminator",
                                    "Opens the whole Hum Eliminator pedal: Amount, Hiss, Mains, Learning, Learn, "
                                    "how much it has learned, and its profiles (Profile…), to save what it learned "
                                    "about your hum under a name, load it again later, or make it the default, "
                                    "loaded whenever the pedal is switched on." }
                       : HelpText { "Retune",
                                    "Opens the whole Retune pedal: the shift in semitones, Fine (cents), Timbre, "
                                    "which gives back the pick attack retuning softens, and Mode, which shifts "
                                    "chords cleanly (Poly) or as before (Classic)." };
        case Hit::PedalPower:
            return hit.index == kHumPedal
                       ? HelpText { "Hum Eliminator On/Off",
                                    "Turns the Hum Eliminator on or off. It takes a single coil's mains hum, buzz and "
                                    "whines away before everything else, Retune and the tuner included, whatever the "
                                    "preset. Switched on, it loads your default hum profile and works at once (Default, "
                                    "under Profile… in its popup, picks it). Without one it learns your rig's hum afresh: "
                                    "mute the strings and turn the guitar every way, like calibrating a phone's compass, "
                                    "until the bar above is full, about ten seconds. Then it knows the hum whichever way "
                                    "you point. (With Learning on Hold, as a loaded profile sets it, it keeps what it has "
                                    "instead.) Learn, in its popup, makes it learn again." }
                       : HelpText { "Retune On/Off",
                                    "Turns Retune on or off: it shifts everything after the Hum Eliminator and the "
                                    "tuner, whatever the preset." };
        case Hit::MetroPanel:
            return { "Metronome Settings",
                     "Opens the metronome panel: tempo, time signature, accents, beat grouping, subdivisions, "
                     "sounds, DAW sync, and the tempo and gap trainers." };
        case Hit::OpenSettings:
            return { "Settings",
                     "Opens the settings: the folders for your NAM and IR files, the default NAM A2 size, volume "
                     "normalization for new blocks and the levels it brings NAM models and IRs to, parallel processing of a split on a second CPU core, the "
                     "instrument you play and its tuning, the daily check for a new version, whether exported presets embed their files, touch mode for touchscreens, and the theme." };
        case Hit::UpdateOpen:
            return { "New Build",
                     "A newer build of Lunar Rig is out. Click to open its release page in your web browser, where "
                     "you can download it. Close your DAW before installing. "
                     "Your presets and projects keep working." };
        case Hit::UpdateDismiss:
            return { "Hide",
                     "Hides this notice until there's an even newer build. To stop checking altogether, turn off "
                     "Check for updates in the settings." };
        case Hit::OpenAbout:
            return { "About Lunar Rig", "Shows Lunar Rig's version, who makes it and its license." };
        case Hit::OpenTour:
            return { "Tour",
                     "Shows the short tour from the first time you opened Lunar Rig again: your folders, presets, the "
                     "signal chain, the tuner, looper and metronome, and the pedals in the bottom bar." };
        case Hit::SettingsTouch:
            return { "Touch Mode",
                     "For a touchscreen, such as one on a pedalboard. Hold a finger on something to do what a "
                     "right-click does (MIDI Learn, image choosers), or to read its help where there's no menu. Drag "
                     "the chain's empty space to scroll it and drag lists up and down. Taps reach controls a little "
                     "outside them, and help no longer pops up wherever the pointer rests. Turn it off for a "
                     "mouse." };
        case Hit::SettingsEmbed:
            return { "Embed Files When Exporting",
                     "When on, Export… in the preset menu puts copies of the NAM models, IRs, samples and images the "
                     "preset uses inside the preset file, so it works on another computer that doesn't have them. "
                     "When off, exported presets only name the files, which keeps them small. Presets saved with "
                     "Save never embed files. TONE3000 models are never embedded." };
        case Hit::SettingsInstrument:
            return { "Instrument",
                     "What you play. The fretboard that shows at a Threshold knob has its strings. It doesn't change the "
                     "sound, and each instrument keeps its own tuning." };
        case Hit::SettingsTuning:
            return { "Tuning",
                     "How your instrument is tuned, for the fretboard that shows at a Threshold knob. Pick a common tuning "
                     "here, or set each string with the − and + beside it. It doesn't change the sound: to shift what "
                     "you play, use Retune." };
        case Hit::SettingsString:
            return { "String",
                     "Tunes this string of the fretboard down or up a semitone, for a tuning that isn't in the list. The "
                     "lowest string is on the left." };
        case Hit::SettingsUpdates:
            return { "Check for Updates",
                     "Once a day, Lunar Rig reads the latest build's number from GitHub and shows a notice in the top "
                     "bar when it's newer than yours. Nothing about you is sent, and nothing is downloaded or "
                     "installed. When it's off, Lunar Rig only checks when you click Check Now." };
        case Hit::SettingsCheckNow:
            return { "Check Now",
                     "Asks GitHub for the latest build on this channel right away, however lately it was checked. If "
                     "there's a newer one than yours, a Get Build button appears that opens its download page in "
                     "your web browser." };
        case Hit::SettingsChannel:
            return { "Update Channel",
                     "Release tells you about finished releases. Dev tells you about every new development build, "
                     "which is newer and less tested. It starts as whichever your copy is." };
        case Hit::PresetStep:
            return { hit.value > 0.0f ? "Next Preset" : "Previous Preset",
                     "Opens the next or previous preset in the same folder, going round at the end. Changes you haven't "
                     "saved are replaced; Undo brings them back." };
        case Hit::PresetMove:
            return { "Move", "Moves this preset to another of your folders: press this, then the folder on the left. "
                             "With a mouse you can also drag the preset onto the folder. Its footswitch and being the "
                             "default go with it." };
        case Hit::PresetDefault:
            return { "Start new instances with it",
                     "Lunar Rig opens with this preset each time you add it to a track. Projects you've saved keep their "
                     "own sound. Without one of your own, it's Magnetar 5420 Clean." };
        case Hit::PresetProgram:
            return { "Footswitch",
                     "Loads this preset from a MIDI footswitch, even with this window closed. Click, then press the "
                     "switch: it must send Program Changes, and your host must send its MIDI to this track. Click, then "
                     "click again, to take the switch away." };
        case Hit::PresetDelete:
            return { "Delete", "Deletes this preset's file. Click again to confirm. The sound that's open stays." };
        case Hit::PresetNewFolder:
            return { "New folder", "Makes a folder for your presets, inside the one that's open. Type / between names for "
                                   "a folder in a folder: Songs/Live." };
        case Hit::PresetAction: // with a mouse, the name alone shows at once (drawPresetActions())
            if (fSettings.touchMode)
                return { kPresetActions[hit.index].name, kPresetActions[hit.index].help };
            return {};
        case Hit::LibraryUp:
            return { "Up", "Goes up one folder in your library." };
        case Hit::LibraryHome:
            return { "Home",
                     "Goes straight back to the top of your library: the NAM or IR folder set in the settings." };
        case Hit::LibraryRescan:
            return { "Rescan",
                     "Looks through your NAM and IR folders again, so files you've just downloaded or moved show up "
                     "in the list." };
        case Hit::LibraryFavorites:
            return { "Favorites",
                     "Shows only your favorite files, from every folder of the library. Click again to browse the "
                     "folders. Star a file in the list to make it a favorite." };
        case Hit::LibraryBrowse:
            return { "Browse",
                     "Opens your system's file dialog to add a NAM model (or, in IR, a cab IR) from anywhere on your "
                     "computer, outside the library folder." };
        default:
            return {};
        }
    }

    static HelpText typeHelp(const BlockDescriptor* type)
    {
        if (type == nullptr)
            return {};
        return { type->displayName, blockTypeHelp(type->typeId) };
    }

    // Is a mouse button held on something (a knob drag, a tile drag)?
    bool mouseBusy() const
    {
        return fDragParam >= 0 || fNumberParam >= 0 || fPressTile >= 0 || fDraggingPreset;
    }

    // Frame-rate readout (LUNAR_RIG_SHOW_FPS=1 in the host's environment), to see how often the host lets the UI run
    // and redraw: idle ticks and frames per second, the longest gap between frames, and the CPU time of a draw
    void drawFps(std::chrono::steady_clock::time_point drawStart)
    {
        const auto now = std::chrono::steady_clock::now();
        ++fFpsFrames;
        fFpsMaxGap = std::max(fFpsMaxGap, std::chrono::duration<float, std::milli>(drawStart - fFpsLastFrame).count());
        fFpsLastFrame = drawStart;
        fFpsDrawMs += std::chrono::duration<float, std::milli>(now - drawStart).count();
        const float elapsed = std::chrono::duration<float>(now - fFpsSince).count();
        if (elapsed >= 1.0f)
        {
            std::snprintf(fFpsText, sizeof(fFpsText),
                          "idle %.0f/s · mouse %.0f/s · frames %.0f/s · worst gap %.0f ms · draw %.2f ms",
                          fIdleCount / elapsed, fMotionCount / elapsed, fFpsFrames / elapsed, fFpsMaxGap,
                          fFpsDrawMs / std::max(1, fFpsFrames));
            fMotionCount = 0;
            fFpsSince = now;
            fIdleCount = 0;
            fFpsFrames = 0;
            fFpsMaxGap = 0.0f;
            fFpsDrawMs = 0.0f;
        }
        fillRect(fWidth - 452.0f, fHeight - 24.0f, 444.0f, 18.0f, Color(0, 0, 0, 0.7f), 4.0f);
        label(fWidth - 12.0f, fHeight - 15.0f, fFpsText, theme::warn, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    // A Threshold knob (kThresholdSpec) is being turned: the fretboard shows by it, and stays a moment after
    void showFretboard(uint32_t index, const Rect& knob)
    {
        const ParamSpec* spec = isSlotParam(index) ? slotSpec(index) : nullptr;
        if (spec == nullptr || !isNoteThreshold(*spec))
            return;
        fFretboardParam = static_cast<int>(index);
        fFretboardKnob = knob;
        fFretboardUntil = std::chrono::steady_clock::now() + kFretboardLinger;
        repaint();
    }

    static const char* noteClass(int note)
    {
        static constexpr const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return names[(note % 12 + 12) % 12];
    }

    static constexpr int kFretboardFrets = 24;
    static constexpr float kFretboardPad = 14.0f, kFretboardHeader = 30.0f, kFretboardFooter = 38.0f, kFretboardOpenW = 30.0f,
                           kFretW = 25.0f, kStringH = 21.0f;

    // Before drawHelp(), which keeps clear of it: whether the fretboard shows, and where. It does while the knob is being
    // turned (showFretboard()), and with the knob's help while the mouse rests on it.
    void placeFretboard()
    {
        fFretboardRect = Rect {};
        const HitArea* hit = fSettings.touchMode || mouseBusy() ? nullptr : hitAt(fMouseX, fMouseY);
        const ParamSpec* hovered = hit != nullptr && hit->kind == Hit::Knob && isSlotParam(hit->index) ? slotSpec(hit->index) : nullptr;
        const bool resting = fHelpKind == static_cast<int>(Hit::Knob) && hit != nullptr && fHelpIndex == hit->index
                             && std::chrono::steady_clock::now() - fHelpSince >= kHelpDelay;
        const bool hover = resting && hovered != nullptr && isNoteThreshold(*hovered);
        if (hover)
        {
            fFretboardParam = hit->index;
            fFretboardKnob = hit->rect;
        }
        else if (fFretboardHover && fDragParam != fFretboardParam && std::chrono::steady_clock::now() >= fFretboardUntil)
            fFretboardParam = -1; // the mouse left: it goes with the help
        fFretboardHover = hover;
        if (fFretboardParam < 0)
            return;
        const ParamSpec* const spec = slotSpec(static_cast<uint32_t>(fFretboardParam));
        if (fDialog != Dialog::None || spec == nullptr || !isNoteThreshold(*spec))
        {
            fFretboardParam = -1;
            fFretboardHover = false;
            return;
        }
        const float width = 2 * kFretboardPad + kFretboardOpenW + kFretboardFrets * kFretW;
        const float height = kFretboardPad + kFretboardHeader + static_cast<float>(fSettings.openStrings().size()) * kStringH
                             + kFretboardFooter + 6.0f;
        const Rect& r = fFretboardKnob;
        const float x = std::clamp(r.x + r.w / 2 - width / 2, 8.0f, std::max(8.0f, fWidth - width - 8.0f));
        float y = r.y - height - 8.0f; // over the knob, so its value shows
        if (y < 8.0f)
            y = std::min(r.y + r.h + 8.0f, std::max(8.0f, fHeight - height - 8.0f));
        fFretboardRect = { x, y, width, height };
    }

    // The neck, with every note the Threshold lets move the pedal lit where it's played (owner, 2026-12-30: "easy for all
    // players to understand where the hotspots are"), on the instrument and tuning picked in Settings. The highest string
    // on top, as in a tab. Retune shifts what the pedals hear, so it moves the lit notes, and the notes carry the names
    // they sound at, as the knob's value does.
    void drawFretboard()
    {
        if (fFretboardRect.w <= 0.0f || fFretboardParam < 0)
            return;
        const auto index = static_cast<uint32_t>(fFretboardParam);
        const ParamSpec* const spec = slotSpec(index);
        if (spec == nullptr)
            return;
        const OpenStrings& open = fSettings.openStrings();
        const int strings = static_cast<int>(open.size());
        constexpr int kFrets = kFretboardFrets;
        constexpr float pad = kFretboardPad, header = kFretboardHeader, openW = kFretboardOpenW, fretW = kFretW, stringH = kStringH;
        const float boardW = kFrets * fretW, boardH = static_cast<float>(strings) * stringH;
        const auto [x, y, width, height] = fFretboardRect;
        const int threshold = thresholdNote(static_cast<int>(spec->toValue(fParams[index])));
        const double shift = retuneSemitones();

        beginPath();
        roundedRect(x, y, width, height, 8.0f);
        fillColor(theme::popupFill.withAlpha(1.0f));
        fill();
        strokeColor(theme::accent.withAlpha(0.45f));
        strokeWidth(1.0f);
        stroke();

        const std::string title = threshold == 0 ? std::string("Threshold off: every note plays the pedal")
                                                 : "Notes that play the pedal: " + valueText(index) + " and up";
        label(x + pad, y + pad + 9.0f, title.c_str(), theme::accent, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        const float nut = x + pad + openW, top = y + pad + header, bottom = top + boardH;
        fillRect(nut, top, boardW, boardH, theme::inset, 2.0f);
        // the inlays, then the frets, the nut and the strings, thicker towards the lowest
        for (const int fret : { 3, 5, 7, 9, 12, 15, 17, 19, 21, 24 })
        {
            const float cx = nut + (static_cast<float>(fret) - 0.5f) * fretW, middle = (top + bottom) / 2;
            fillColor(theme::hair(0.16f));
            beginPath();
            if (fret % 12 == 0)
            {
                const float apart = strings % 2 == 0 ? stringH : 1.5f * stringH; // between strings
                circle(cx, middle - apart, 4.0f);
                circle(cx, middle + apart, 4.0f);
            }
            else
            {
                circle(cx, middle, 4.0f);
            }
            fill();
            label(cx, bottom + 11.0f, std::to_string(fret).c_str(), theme::textDim, 9.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
        for (int fret = 0; fret <= kFrets; ++fret)
        {
            const float fx = nut + static_cast<float>(fret) * fretW;
            beginPath();
            moveTo(fx, top);
            lineTo(fx, bottom);
            strokeColor(fret == 0 ? theme::textDim : theme::hair(0.18f));
            strokeWidth(fret == 0 ? 3.0f : 1.0f);
            stroke();
        }
        for (int s = 0; s < strings; ++s)
        {
            const float sy = top + (static_cast<float>(s) + 0.5f) * stringH;
            beginPath();
            moveTo(nut, sy);
            lineTo(nut + boardW, sy);
            strokeColor(theme::hair(0.3f));
            strokeWidth(0.8f + 0.25f * static_cast<float>(s));
            stroke();
            for (int fret = 0; fret <= kFrets; ++fret)
            {
                const double heard = open[static_cast<size_t>(strings - 1 - s)] + fret + shift;
                const bool lit = threshold == 0 || heard >= threshold - 0.5; // (NoteThreshold's line)
                const float cx = fret == 0 ? nut - openW / 2 : nut + (static_cast<float>(fret) - 0.5f) * fretW;
                const char* const name = noteClass(static_cast<int>(std::lround(heard)));
                if (lit)
                {
                    beginPath();
                    circle(cx, sy, 9.0f);
                    fillColor(theme::accent);
                    fill();
                }
                if (lit || fret == 0) // (the open strings keep their names, to read the neck by)
                    label(cx, sy + 0.5f, name, !lit ? theme::textDim : theme::isLight() ? Color(1.0f, 1.0f, 1.0f) : Color(0x0a, 0x10, 0x18), 7.5f,
                          ALIGN_CENTER | ALIGN_MIDDLE);
            }
        }
        const Instrument& played = instrumentNamed(fSettings.instrument);
        std::string note = std::string(played.name) + ", " + tuningName(played, open) + " tuning";
        if (std::fabs(shift) >= 0.005)
        {
            char text[48];
            std::snprintf(text, sizeof(text), ", with Retune at %+.4g st", shift);
            note += text;
        }
        label(x + width - pad, y + height - pad, note.c_str(), theme::textDim, 9.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    // Finds the help a place clear of the fretboard and of the knob both are for: under the knob, over, under or beside the
    // fretboard; wider, so lower, where there's no room for it as it is (a small window). `heightAt` measures it at a width.
    template <typename HeightAt>
    Rect placeByFretboard(const Rect& knob, float width, HeightAt heightAt) const
    {
        const Rect& f = fFretboardRect;
        Rect help {};
        for (const float w : { width, f.w, fWidth - 16.0f })
        {
            const float h = heightAt(w);
            const auto clear = [&](const Rect& a, float x, float y) {
                return x >= a.x + a.w || x + w <= a.x || y >= a.y + a.h || y + h <= a.y;
            };
            const float centred = std::clamp(knob.x + knob.w / 2 - w / 2, 8.0f, fWidth - w - 8.0f);
            const float level = std::clamp(f.y + f.h - h, 8.0f, std::max(8.0f, fHeight - h - 8.0f));
            const std::pair<float, float> places[] = {
                { centred, knob.y + knob.h + 6.0f }, { centred, f.y - h - 6.0f }, { centred, f.y + f.h + 6.0f },
                { f.x - w - 6.0f, level },           { f.x + f.w + 6.0f, level },
            };
            for (const auto& [x, y] : places)
                if (x >= 8.0f && x + w <= fWidth - 8.0f && y >= 8.0f && y + h <= fHeight - 8.0f && clear(f, x, y) && clear(knob, x, y))
                    return { x, y, w, h };
            // nowhere: at the end of the window the fretboard leaves more of
            help = { centred, f.y > fHeight - f.y - f.h ? 8.0f : fHeight - h - 8.0f, w, h };
        }
        return help;
    }

    void drawHelp()
    {
        const auto now = std::chrono::steady_clock::now();
        // touch mode has no hover: the help shows after a long press on something without a right-click menu
        const bool touch = fSettings.touchMode;
        const HitArea* hit = touch ? (fTouchHelp ? hitAt(fTouchHelpX, fTouchHelpY) : nullptr)
                                   : mouseBusy() ? nullptr : hitAt(fMouseX, fMouseY);
        const HelpText help = hit != nullptr ? helpFor(*hit) : HelpText {};
        const int kind = help.body != nullptr ? static_cast<int>(hit->kind) : -1;
        const int index = help.body != nullptr ? hit->index : -1;
        if (kind != fHelpKind || index != fHelpIndex)
        {
            fHelpKind = kind;
            fHelpIndex = index;
            fHelpSince = now;
            fHelpShown = false;
            if (!touch)
                return;
        }
        if (kind < 0 || (!touch && now - fHelpSince < kHelpDelay))
            return;
        fHelpShown = true;

        // measure the wrapped text, then place the popup below the control (above it if there's no room)
        constexpr float pad = 14.0f, titleSize = 14.0f, bodySize = 12.5f;
        const float titleH = titleSize * kFontScale; // drawn size
        fontSize(bodySize);
        textLineHeight(1.35f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        const auto heightAt = [&](float w) {
            float bounds[4] = {};
            textBoxBounds(0.0f, 0.0f, w - 2 * pad, help.body, nullptr, bounds);
            return pad + titleH + 6.0f + bounds[3] - bounds[1] + pad;
        };
        float width = 440.0f, h = heightAt(width);
        const Rect& r = hit->rect;
        float x = std::clamp(r.x + r.w / 2 - width / 2, 8.0f, fWidth - width - 8.0f);
        float y = r.y + r.h + 6.0f;
        if (y + h > fHeight - 8.0f)
            y = std::max(8.0f, r.y - h - 6.0f);
        if (fFretboardRect.w > 0.0f)
        {
            const Rect place = placeByFretboard(r, width, heightAt);
            x = place.x;
            y = place.y;
            width = place.w;
            h = place.h;
        }

        beginPath();
        roundedRect(x, y, width, h, 8.0f);
        fillColor(theme::popupFill);
        fill();
        strokeColor(theme::accent.withAlpha(0.45f));
        strokeWidth(1.0f);
        stroke();

        label(x + pad, y + pad + titleH / 2, help.title.c_str(), theme::accent, titleSize, ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(bodySize);
        textLineHeight(1.35f);
        textAlign(ALIGN_LEFT | ALIGN_TOP);
        fillColor(theme::text);
        textBox(x + pad, y + pad + titleH + 6.0f, width - 2 * pad, help.body, nullptr);
        textLineHeight(1.0f);
    }

    void drawKnob(float cx, float cy, uint32_t index, const char* name)
    {
        drawKnobDial(cx, cy, kKnobRadius, index);
        label(cx, cy + kKnobRadius + 18.0f, name, theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, cy + kKnobRadius + 38.0f, valueText(index).c_str(), theme::text, 12.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);

        fHits.push_back({ { cx - kKnobRadius - 6, cy - kKnobRadius - 6, 2 * kKnobRadius + 12, 2 * kKnobRadius + 48 },
                          Hit::Knob, static_cast<int>(index) });
    }

    // A small knob with its name above its value to its right (the bottom bar; owner, 2026-10-31). Returns its width.
    // Compact (a narrow bottom bar): a smaller dial and text.
    // (`value` instead of the knob's value, in `valueColor` when given; `textW` for a longer name than the usual room)
    float drawSideKnob(float x, float cy, uint32_t index, const char* name, bool compact = false,
                       const char* value = nullptr, float textW = 0.0f, std::optional<Color> valueColor = std::nullopt)
    {
        const float r = compact ? 11.0f : 14.0f, gap = compact ? 9.0f : 14.0f, size = compact ? 10.0f : 12.0f;
        drawKnobDial(x + r + 4.0f, cy, r, index);
        const float tx = x + 2 * r + gap;
        label(tx, cy - 8.0f, name, theme::textDim, size, ALIGN_LEFT | ALIGN_MIDDLE);
        label(tx, cy + 9.0f, value ? value : valueText(index).c_str(), valueColor.value_or(theme::text), size,
              ALIGN_LEFT | ALIGN_MIDDLE);
        const float width = 2 * r + gap + std::max(textW, compact ? 46.0f : 62.0f);
        fHits.push_back({ { x - 2.0f, cy - r - 8.0f, width + 4.0f, 2 * r + 16.0f }, Hit::Knob, static_cast<int>(index) });
        return width;
    }

    // Whether a knob's zero is halfway round (-12 to +12 dB): its lamps light from the middle, so at zero only the
    // top one is lit
    bool zeroInMiddle(uint32_t index) const
    {
        if (const ParamSpec* spec = slotSpec(index))
            return spec->min < 0.0f && spec->min == -spec->max
                   && (spec->scale == ParamScale::Linear || spec->scale == ParamScale::Stepped);
        if (isSlot(index))
            return false;
        const GlobalParamSpec& spec = globalParamSpec(index);
        return spec.min < 0.0f && spec.min == -spec.max;
    }

    // A knob's dial (owner, 2026-12-23: the "LED ring" with a "lit line" and no glow, from two rounds of mockups): a black
    // cap with a line at its position, and a ring of 15 small lamps lit up to the value, the last one partly
    void drawKnobDial(float cx, float cy, float radius, uint32_t index)
    {
        const float scale = radius / kKnobRadius; // the shapes scale with it
        constexpr float start = 0.75f * static_cast<float>(M_PI);
        constexpr float sweep = 1.5f * static_cast<float>(M_PI);
        const float n = std::clamp(normalized(index), 0.0f, 1.0f);
        const float angle = start + n * sweep;

        constexpr int lamps = 15, middle = lamps / 2;
        const float ring = radius + 1.5f * scale, lampRadius = 1.55f * scale; // (owner: 18% smaller than the mockup's)
        const float position = n * (lamps - 1);
        const bool fromMiddle = zeroInMiddle(index);
        for (int i = 0; i < lamps; ++i)
        {
            const float above = std::clamp(position - i + 1.0f, 0.0f, 1.0f); // how lit it is, filling clockwise
            const float below = std::clamp(i + 1.0f - position, 0.0f, 1.0f); // and anticlockwise
            const float lit = !fromMiddle ? above : i == middle ? 1.0f : i > middle ? above : below;
            const float lampAngle = start + sweep * i / (lamps - 1);
            beginPath();
            circle(cx + std::cos(lampAngle) * ring, cy + std::sin(lampAngle) * ring, lampRadius);
            fillColor(theme::hair(0.1f));
            fill();
            if (lit > 0.0f)
            {
                fillColor(dimmed(theme::accent).withAlpha(lit));
                fill();
            }
        }

        const float cap = radius - 5.0f * scale;
        beginPath();
        circle(cx, cy, cap);
        fillPaint(linearGradient(cx, cy - radius, cx, cy + radius, theme::capTop, theme::capBottom));
        fill();
        strokeColor(theme::hair(theme::isLight() ? 0.18f : 0.1f));
        strokeWidth(1.0f);
        stroke();

        // the line: the highlight, then white over it, so it's a paler shade of the lamps' colour
        const float r0 = cap * 0.48f, r1 = cap - 1.5f * scale;
        beginPath();
        moveTo(cx + std::cos(angle) * r0, cy + std::sin(angle) * r0);
        lineTo(cx + std::cos(angle) * r1, cy + std::sin(angle) * r1);
        strokeWidth(1.8f * scale);
        lineCap(ROUND);
        strokeColor(dimmed(theme::accent));
        stroke();
        if (!theme::isLight())
        {
            strokeColor(dimmed(Color(1.0f, 1.0f, 1.0f, 0.45f)));
            stroke();
        }
        lineCap(BUTT);

        if (fLearnParam == static_cast<int>(index))
        {
            beginPath();
            circle(cx, cy, radius + 9.0f * std::max(0.7f, scale));
            strokeColor(theme::accent);
            strokeWidth(1.5f);
            stroke();
        }
    }

    // A choice parameter: its name, and a button showing the current choice that opens a menu of them, with arrows
    // beside it for the choice above or below without the menu. `width` is the button's and the arrows' together.
    void drawChoice(float cx, float cy, uint32_t index, const char* name, float width)
    {
        label(cx, cy - 26.0f, name, theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        const Rect button = dropdownButtonRect(cx, cy, width);
        drawButton(button, valueText(index).c_str(), false, theme::accent, Hit::Choice, static_cast<int>(index));
        int current = 0, last = 0;
        if (const ParamSpec* spec = slotSpec(static_cast<int>(index)))
        {
            last = static_cast<int>(spec->max - spec->min);
            current = static_cast<int>(std::lround(spec->toValue(normalized(index)) - spec->min));
        }
        drawStepArrows(button, Hit::ChoiceStep, static_cast<int>(index), current > 0, current < last);
    }

    // The block panel's dropdown buttons (choices, Lookahead): `width` wide with their arrows, about cx
    static Rect dropdownButtonRect(float cx, float cy, float width)
    {
        return { cx - width / 2, cy - 14.0f, width - kStepArrowsWidth - 3.0f, 28.0f };
    }

    static constexpr float kStepArrowsWidth = 16.0f;

    // Up and down arrows right of a dropdown's `button`: the item above or below the current one in its menu, without
    // opening it (owner, 2026-12-11); an arrow with nothing past it is dim and does nothing
    void drawStepArrows(const Rect& button, Hit kind, int index, bool canUp, bool canDown)
    {
        const float x = button.x + button.w + 3.0f, h = (button.h - 2.0f) / 2;
        for (int k = 0; k < 2; ++k)
        {
            const Rect r { x, button.y + k * (h + 2.0f), kStepArrowsWidth, h };
            const bool enabled = k == 0 ? canUp : canDown;
            surface(r.x, r.y, r.w, r.h, 4.0f, Surface::Button, enabled && r.contains(fMouseX, fMouseY));
            const float cx = r.x + r.w / 2, cy = r.y + r.h / 2, d = k == 0 ? -1.0f : 1.0f;
            beginPath();
            moveTo(cx - 4.0f, cy - d * 2.0f);
            lineTo(cx, cy + d * 2.0f);
            lineTo(cx + 4.0f, cy - d * 2.0f);
            strokeColor(dimmed(enabled ? theme::text : theme::textDim.withAlpha(0.35f)));
            strokeWidth(1.2f);
            lineCap(ROUND);
            lineJoin(ROUND);
            stroke();
            lineCap(BUTT);
            lineJoin(MITER);
            if (enabled)
                fHits.push_back({ r, kind, index, k == 0 ? -1.0f : 1.0f });
        }
    }

    // The looper's state, position in the loop and length
    // The looper's status: its state, a bar for the position in the loop (or how much of a Count In recording is
    // done), and the loop's length; while counting in, the click being counted ("2 / 4"). `slot` is the block's, for
    // its Count-In and Measures controls.
    void drawLooperStatus(float cx, float cy, float value, int slot)
    {
        const LooperStatus status = LooperStatus::decode(value);
        static constexpr const char* names[] = { "Empty", "Recording", "Playing", "Overdub", "Stopped", "Count In" };
        const Color colors[] = { theme::textDim, theme::bad, theme::good, theme::warn, theme::textDim, theme::warn };
        const int state = static_cast<int>(status.state);
        label(cx, cy - 18.0f, names[state], colors[state], 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        const auto control = [&](int param) {
            return static_cast<int>(kLooperBlockDescriptor.params[param].toValue(fParams[slotParam(slot, param)]));
        };
        char text[40];
        if (status.state == LooperState::CountIn)
        {
            std::snprintf(text, sizeof(text), "%d / %d", status.progress, control(kLooperParamCountIn));
            label(cx, cy + 4.0f, text, theme::text, 16.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        const float w = 84.0f;
        fillRect(cx - w / 2, cy - 4.0f, w, 8.0f, theme::inset, 3.0f);
        // a timed (Count In) recording counts its progress; a free one doesn't know its end
        const bool timed = status.state == LooperState::Recording && status.progress > 0;
        if (status.state == LooperState::Playing || status.state == LooperState::Overdubbing || timed)
            fillRect(cx - w / 2, cy - 4.0f, w * (status.progress + 1) / 100.0f, 8.0f, colors[state], 3.0f);
        if (timed)
        {
            const int measures = std::max(1, control(kLooperParamMeasures));
            std::snprintf(text, sizeof(text), "Bar %d / %d", std::min(measures, status.progress * measures / 100 + 1),
                          measures);
        }
        else
            std::snprintf(text, sizeof(text), "%.1f s", status.lengthTenths / 10.0);
        label(cx, cy + 18.0f, text, theme::text, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // Gain-reduction meter for a block, in dB: a row of small lamps like the IN and OUT meters' (owner, 2026-12-28),
    // orange past two thirds of its range
    void drawBlockMeter(float cx, float cy, float db, float maxDb, const char* name)
    {
        constexpr float radius = 1.65f, w = 84.0f, y = -6.0f;
        constexpr int lamps = 15;
        const float step = (w - 2 * radius) / static_cast<float>(lamps - 1);
        const float level = std::clamp(db / maxDb, 0.0f, 1.0f) * lamps;
        for (int i = 0; i < lamps; ++i)
        {
            const float lx = cx - w / 2 + radius + step * static_cast<float>(i);
            const auto lamp = [&](const Color& color) {
                beginPath();
                circle(lx, cy + y, radius);
                fillColor(color);
                fill();
            };
            lamp(theme::hair(0.1f));
            const float lit = std::clamp(level - static_cast<float>(i), 0.0f, 1.0f);
            if (lit <= 0.0f)
                continue;
            const Color& color = i < lamps * 2 / 3 ? theme::accent : i < lamps - 1 ? theme::meterHot : theme::meterHotter;
            lamp(color.withAlpha(lit));
        }
        label(cx, cy + kKnobRadius + 18.0f, name, theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        char text[24];
        if (db >= 0.05f)
            std::snprintf(text, sizeof(text), "-%.1f dB", db);
        else
            std::snprintf(text, sizeof(text), "0.0 dB");
        label(cx, cy + kKnobRadius + 38.0f, text, theme::text, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // A meter of how far along something is (MeterStyle::Percent: the Hum Eliminator's learning), filling upward
    void drawBlockProgress(float cx, float cy, float percent, const char* name)
    {
        constexpr float w = 10.0f, h = 64.0f;
        const float x = cx - w / 2, y = cy - h / 2 - 6.0f;
        fillRect(x, y, w, h, theme::inset, 2.0f);
        const float level = std::clamp(percent / 100.0f, 0.0f, 1.0f);
        if (level > 0.0f)
            fillRect(x, y + h * (1.0f - level), w, h * level, theme::accent, 2.0f);
        label(cx, cy + kKnobRadius + 18.0f, name, theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        char text[24];
        std::snprintf(text, sizeof(text), "%d%%", static_cast<int>(std::clamp(percent, 0.0f, 100.0f)));
        label(cx, cy + kKnobRadius + 38.0f, text, theme::text, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // The note a block is on (MeterStyle::Note: the Drone Keeper's root), or a dash
    void drawBlockNote(float cx, float cy, float value, const char* name)
    {
        static constexpr const char* kNotes[] = { "\u2013", "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        const int note = std::clamp(static_cast<int>(std::lround(value)), 0, 12);
        label(cx, cy, kNotes[note], note > 0 ? theme::accent : theme::textDim, 24.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, cy + kKnobRadius + 18.0f, name, theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    static Color artColor(Category category)
    {
        switch (category)
        {
        case Category::Nam:   return theme::amp;
        case Category::Ir:    return theme::cab;
        case Category::Di:         return theme::pedalDi;
        case Category::Delay:      return theme::pedalDelay;
        case Category::Reverb:     return theme::pedalReverb;
        case Category::Dynamics:   return theme::pedalDynamics;
        case Category::Distortion: return theme::pedalDrive;
        case Category::Modulation: return theme::pedalModulation;
        case Category::Eq:         return theme::pedalEq;
        case Category::Pitch:      return theme::pedalPitch;
        case Category::Synth:      return theme::pedalSynth;
        case Category::Filter:
        case Category::Wah:        return theme::pedalFilter;
        default:                   return theme::pedalOther;
        }
    }

    // Placeholder art until real images exist: a pedal, an amp head or a speaker cab, fitted into the rect, as black
    // enclosures outlined in glowing lines. `detailed` (the block panel) adds knobs; thumbnails keep the
    // shapes bold so they read at small sizes. `key` (the file's path) gives each amp and cab its own look
    // (FileLooks.hpp); empty for the generic one.
    void drawBlockArt(const BlockDescriptor* type, float x, float y, float w, float h, bool detailed,
                      const std::string& key = std::string(), Led led = Led::None)
    {
        if (type == nullptr)
            return;
        lineCap(ROUND);
        lineJoin(ROUND);
        drawBlockArtNeon(type, x, y, w, h, detailed, key, led);
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // Strokes the current path as a glowing neon line: wide faint passes under a crisp one
    void glowStroke(const Color& color, float width)
    {
        width = std::max(1.0f, width);
        strokeColor(color.withAlpha(0.14f));
        strokeWidth(width * 4.0f);
        stroke();
        strokeColor(color.withAlpha(0.3f));
        strokeWidth(width * 2.2f);
        stroke();
        strokeColor(color);
        strokeWidth(width);
        stroke();
    }

    // A colour turned around the hue circle by `degrees`
    static Color shiftHue(const Color& color, float degrees)
    {
        if (degrees == 0.0f)
            return color;
        const float hi = std::max({ color.red, color.green, color.blue });
        const float lo = std::min({ color.red, color.green, color.blue });
        const float l = (hi + lo) / 2, d = hi - lo;
        if (d <= 0.0f)
            return color;
        const float s = d / (1.0f - std::fabs(2 * l - 1));
        float h = hi == color.red ? std::fmod((color.green - color.blue) / d + 6.0f, 6.0f)
                : hi == color.green ? (color.blue - color.red) / d + 2.0f
                : (color.red - color.green) / d + 4.0f;
        h = std::fmod(h / 6.0f + degrees / 360.0f + 1.0f, 1.0f);
        return Color::fromHSL(h, s, l, color.alpha);
    }

    // A file's logo, centred on (bx, by), about 2r across, on a black backing so patterns behind it stop short
    void drawBadge(Badge badge, float bx, float by, float r, const Color& color, float width)
    {
        if (badge == BadgeNone)
            return;
        const auto polygon = [&](std::initializer_list<std::pair<float, float>> points) {
            bool first = true;
            for (const auto& [px, py] : points)
            {
                if (first)
                    moveTo(bx + px * r, by + py * r);
                else
                    lineTo(bx + px * r, by + py * r);
                first = false;
            }
            closePath();
        };
        const auto shape = [&] {
            switch (badge)
            {
            case BadgeCircle:
                circle(bx, by, r);
                break;
            case BadgeDiamond:
                polygon({ { 0, -1.1f }, { 1.1f, 0 }, { 0, 1.1f }, { -1.1f, 0 } });
                break;
            case BadgeBolt:
                polygon({ { 0.25f, -1.1f }, { -0.55f, 0.15f }, { 0, 0.15f }, { -0.25f, 1.1f }, { 0.55f, -0.15f },
                          { 0, -0.15f } });
                break;
            case BadgeStar:
            {
                std::pair<float, float> points[10];
                for (int k = 0; k < 10; ++k)
                {
                    const float a = static_cast<float>(M_PI) * (k / 5.0f - 0.5f), pr = k % 2 == 0 ? 1.15f : 0.5f;
                    points[k] = { std::cos(a) * pr, std::sin(a) * pr };
                }
                moveTo(bx + points[0].first * r, by + points[0].second * r);
                for (int k = 1; k < 10; ++k)
                    lineTo(bx + points[k].first * r, by + points[k].second * r);
                closePath();
                break;
            }
            case BadgePlate:
                roundedRect(bx - 1.6f * r, by - 0.55f * r, 3.2f * r, 1.1f * r, 0.4f * r);
                break;
            case BadgeTriangle:
                polygon({ { 0, -1.05f }, { 1.1f, 0.85f }, { -1.1f, 0.85f } });
                break;
            default:
                break;
            }
        };
        beginPath();
        shape();
        fillColor(theme::neonBody);
        fill();
        glowStroke(color, width);
        if (badge == BadgePlate)
        {
            // a line of "script" on the plate
            beginPath();
            moveTo(bx - 1.0f * r, by + 0.1f * r);
            bezierTo(bx - 0.6f * r, by - 0.5f * r, bx - 0.3f * r, by + 0.5f * r, bx, by);
            bezierTo(bx + 0.3f * r, by - 0.5f * r, bx + 0.6f * r, by + 0.4f * r, bx + 1.0f * r, by - 0.1f * r);
            glowStroke(color, width * 0.8f);
        }
    }

    // A grille pattern filling the rect (clipped to it)
    void drawGrille(AmpLook::Grille grille, float gx, float gy, float gw, float gh, bool detailed, const Color& color,
                    float width)
    {
        save();
        intersectScissor(gx, gy, gw, gh);
        beginPath();
        const int rows = detailed ? 5 : 3;
        switch (grille)
        {
        case AmpLook::Slats:
            for (int row = 0; row < rows; ++row)
            {
                const float ly = gy + gh * (row + 0.5f) / rows;
                moveTo(gx + gw * 0.1f, ly);
                lineTo(gx + gw * 0.9f, ly);
            }
            break;
        case AmpLook::Bars:
        {
            const int bars = detailed ? 9 : 5;
            for (int k = 0; k < bars; ++k)
            {
                const float lx = gx + gw * (0.1f + 0.8f * (k + 0.5f) / bars);
                moveTo(lx, gy + gh * 0.15f);
                lineTo(lx, gy + gh * 0.85f);
            }
            break;
        }
        case AmpLook::Crosshatch:
        {
            const float step = gh / (detailed ? 3.0f : 2.0f);
            for (float d = -gh; d < gw + gh; d += step)
            {
                moveTo(gx + d, gy);
                lineTo(gx + d + gh, gy + gh);
                moveTo(gx + d + gh, gy);
                lineTo(gx + d, gy + gh);
            }
            break;
        }
        case AmpLook::Perforated:
        {
            const int dotRows = detailed ? 4 : 3, dotColumns = static_cast<int>(dotRows * gw / gh + 0.5f);
            const float r = gh * (detailed ? 0.045f : 0.07f);
            for (int row = 0; row < dotRows; ++row)
            {
                for (int col = 0; col < dotColumns; ++col)
                {
                    const float offset = row % 2 == 0 ? 0.25f : 0.75f;
                    circle(gx + gw * (col + offset) / dotColumns, gy + gh * (row + 0.5f) / dotRows, r);
                }
            }
            fillColor(color);
            fill();
            restore();
            return;
        }
        case AmpLook::Waves:
            for (int row = 0; row < rows; ++row)
            {
                const float ly = gy + gh * (row + 0.5f) / rows, amplitude = gh * 0.05f;
                for (int k = 0; k <= 24; ++k)
                {
                    const float u = k / 24.0f;
                    const float px = gx + gw * (0.08f + 0.84f * u);
                    const float py = ly + amplitude * std::sin(u * 6.0f * static_cast<float>(M_PI));
                    if (k == 0)
                        moveTo(px, py);
                    else
                        lineTo(px, py);
                }
            }
            break;
        case AmpLook::Zigzag:
            for (int row = 0; row < rows; ++row)
            {
                const float ly = gy + gh * (row + 0.5f) / rows, amplitude = gh * 0.06f;
                const int teeth = detailed ? 10 : 6;
                for (int k = 0; k <= teeth * 2; ++k)
                {
                    const float px = gx + gw * (0.08f + 0.84f * k / (teeth * 2.0f));
                    const float py = ly + (k % 2 == 0 ? -amplitude : amplitude);
                    if (k == 0)
                        moveTo(px, py);
                    else
                        lineTo(px, py);
                }
            }
            break;
        default:
            break;
        }
        glowStroke(color, width);
        restore();
    }

    // Black enclosures outlined in glowing lines of the kind of block's colour
    void drawBlockArtNeon(const BlockDescriptor* type, float x, float y, float w, float h, bool detailed,
                          const std::string& key, Led led)
    {
        const float cx = x + w / 2, cy = y + h / 2;
        Color color = artColor(type->category);
        color.interpolate(Color(1.0f, 1.0f, 1.0f), 0.25f); // lit: a little brighter
        const float line = detailed ? 1.0f : 2.5f; // thumbnails get bolder lines

        if (type->category == Category::Ir)
        {
            // cab: a 2x2 of speaker rings in a box, the cones, cloth, logo and colour from the file (cabLook())
            const CabLook look = cabLook(key);
            if (look.hue != 0.0f)
            {
                // the cab grey has little colour to turn; give it a little more
                color = shiftHue(color, look.hue);
                color.interpolate(shiftHue(Color(0x80, 0x98, 0xc0), look.hue), 0.35f);
            }
            const float band = look.badge != BadgeNone ? 0.22f : 0.0f; // room for the logo, in speaker cells
            constexpr int rows = 2, columns = 2;
            const float aspect = columns / (rows + band);
            const float bw = std::min(w, h * aspect), bh = bw / aspect;
            const float size = std::min(bw, bh);
            const float bx = cx - bw / 2, by = cy - bh / 2;
            const float radius = look.corners ? size * 0.03f : size * 0.08f;
            fillRect(bx, by, bw, bh, theme::neonBody, radius);
            beginPath();
            roundedRect(bx + size * 0.02f, by + size * 0.02f, bw - size * 0.04f, bh - size * 0.04f,
                        std::max(0.0f, radius - size * 0.01f));
            glowStroke(color, size * 0.012f * line);

            const float inset = size * 0.06f;
            const float top = by + inset + (bh - 2 * inset) * band / (rows + band);
            const float cellW = (bw - 2 * inset) / columns, cellH = (by + bh - inset - top) / rows;
            const float speaker = std::min(cellW, cellH) * 0.39f;
            if (look.cloth != CabLook::Bare)
            {
                Color cloth = color;
                cloth.interpolate(theme::neonBody, 0.55f);
                save();
                intersectScissor(bx + inset, top, bw - 2 * inset, by + bh - inset - top);
                beginPath();
                const float step = size * (detailed ? 0.06f : 0.1f);
                if (look.cloth == CabLook::Diagonal)
                {
                    for (float d = -bh; d < bw; d += step)
                    {
                        moveTo(bx + d, by + bh);
                        lineTo(bx + d + bh, by);
                    }
                }
                else
                {
                    for (float lx = bx + inset + step / 2; lx < bx + bw - inset; lx += step)
                    {
                        moveTo(lx, top);
                        lineTo(lx, by + bh - inset);
                    }
                }
                glowStroke(cloth, size * 0.006f * line);
                restore();
            }
            for (int r = 0; r < rows; ++r)
            {
                for (int c = 0; c < columns; ++c)
                {
                    const float sx = bx + inset + cellW * (c + 0.5f), sy = top + cellH * (r + 0.5f);
                    beginPath();
                    circle(sx, sy, speaker);
                    fillColor(theme::neonBody);
                    fill();
                    switch (look.cone)
                    {
                    case CabLook::Plain:
                        if (detailed)
                            circle(sx, sy, speaker * 0.6f);
                        circle(sx, sy, speaker * 0.2f);
                        break;
                    case CabLook::Rim:
                        circle(sx, sy, speaker * 0.84f);
                        circle(sx, sy, speaker * 0.22f);
                        break;
                    case CabLook::Spokes:
                        for (int k = 0; k < 4; ++k)
                        {
                            const float a = static_cast<float>(M_PI) * (0.25f + 0.5f * k);
                            moveTo(sx + std::cos(a) * speaker * 0.3f, sy + std::sin(a) * speaker * 0.3f);
                            lineTo(sx + std::cos(a) * speaker * 0.85f, sy + std::sin(a) * speaker * 0.85f);
                        }
                        circle(sx, sy, speaker * 0.18f);
                        break;
                    case CabLook::BigCap:
                        circle(sx, sy, speaker * 0.42f);
                        if (detailed)
                            circle(sx, sy, speaker * 0.12f);
                        break;
                    default:
                        break;
                    }
                    glowStroke(color, size * 0.012f * line);
                }
            }
            if (look.badge != BadgeNone)
            {
                const float logo = std::min((top - by - inset) * 0.42f, bw * 0.08f);
                drawBadge(look.badge, cx, (by + inset + top) / 2, logo, color, size * 0.01f * line);
            }
            if (look.corners)
            {
                beginPath();
                const float c = size * 0.09f;
                for (int k = 0; k < 4; ++k)
                {
                    const float ex = k % 2 == 0 ? bx : bx + bw, ey = k < 2 ? by : by + bh;
                    const float dx = k % 2 == 0 ? 1.0f : -1.0f, dy = k < 2 ? 1.0f : -1.0f;
                    moveTo(ex + dx * c, ey + dy * size * 0.01f);
                    lineTo(ex + dx * size * 0.01f, ey + dy * size * 0.01f);
                    lineTo(ex + dx * size * 0.01f, ey + dy * c);
                }
                glowStroke(color, size * 0.014f * line);
            }
            return;
        }

        if (type->category == Category::Nam)
        {
            // amp: a wide head, knobs along the top, a glowing grille; the knobs, grille, logo and colour (a red or
            // an orange) from the file (ampLook())
            const AmpLook look = ampLook(key);
            color = Color::fromHSL(look.hue / 360.0f + (look.hue < 0.0f ? 1.0f : 0.0f), 0.78f, 0.52f);
            color.interpolate(Color(1.0f, 1.0f, 1.0f), 0.2f); // lit
            constexpr float ratio = 2.4f;
            float aw = w, ah = w / ratio;
            if (ah > h)
            {
                ah = h;
                aw = h * ratio;
            }
            const float unit = ah; // the head's height, which sizes the details
            const float ax = cx - aw / 2, ay = cy - ah / 2;
            const float inset = unit * 0.017f;
            fillRect(ax, ay, aw, ah, theme::neonBody, unit * 0.085f);
            beginPath();
            roundedRect(ax + inset, ay + inset, aw - 2 * inset, ah - 2 * inset, unit * 0.075f);
            glowStroke(color, unit * 0.012f * line);
            float gy = ay + ah * 0.16f, gh = ah * 0.68f;
            if (detailed)
            {
                const float ky = ay + unit * 0.17f, r = unit * 0.065f;
                const float step = look.knobs >= 6 ? 0.1f : 0.6f / (look.knobs - 1);
                for (int k = 0; k < look.knobs; ++k)
                {
                    const float kx = ax + aw * (0.14f + step * k);
                    const float a = (0.75f + 1.5f * look.turns[k]) * static_cast<float>(M_PI);
                    beginPath();
                    circle(kx, ky, r);
                    moveTo(kx + std::cos(a) * r * 0.3f, ky + std::sin(a) * r * 0.3f);
                    lineTo(kx + std::cos(a) * r * 0.85f, ky + std::sin(a) * r * 0.85f);
                    glowStroke(color, unit * 0.012f);
                }
                // the pilot light
                if (led == Led::None)
                {
                    beginPath();
                    circle(ax + aw * 0.86f, ky, unit * 0.03f);
                    fillColor(color);
                    fill();
                }
                else
                {
                    drawLed(ax + aw * 0.86f, ky, unit * 0.034f, theme::led, led == Led::On);
                }
                gy = ay + unit * 0.34f;
                gh = ah - unit * 0.46f;
            }
            else
            {
                // thumbnails: the knobs as dots, so their number shows too
                const float step = look.knobs >= 6 ? 0.1f : 0.6f / (look.knobs - 1);
                beginPath();
                for (int k = 0; k < look.knobs; ++k)
                    circle(ax + aw * (0.14f + step * k), ay + ah * 0.14f, unit * 0.04f);
                fillColor(color);
                fill();
                gy = ay + ah * 0.26f;
                gh = ah * 0.62f;
            }
            const float gx = ax + unit * 0.12f, gw = aw - unit * 0.24f;
            beginPath();
            roundedRect(gx, gy, gw, gh, unit * 0.042f);
            glowStroke(color, unit * 0.012f * line);
            drawGrille(look.grille, gx, gy, gw, gh, detailed, color, unit * 0.012f * line);
            drawBadge(look.badge, gx + gw / 2, gy + gh / 2, std::min(gh * 0.2f, gw * 0.09f), color,
                      unit * 0.011f * line);
            return;
        }

        // pedal, portrait: outline, knobs, the pedal's symbol, the name and a footswitch, in the same 124x200
        // frame as the panel style
        const float s = std::min(w / 116.0f, h / 196.0f);
        const float px = cx - 58.0f * s, py = cy - 98.0f * s;
        const auto at = [&](float fx, float fy) { return std::pair { px + (fx - 4.0f) * s, py + (fy - 2.0f) * s }; };
        const auto circleAt = [&](float fx, float fy, float r) {
            const auto [ccx, ccy] = at(fx, fy);
            circle(ccx, ccy, r * s);
        };

        fillRect(px, py, 116.0f * s, 196.0f * s, theme::neonBody, 12.0f * s);
        beginPath();
        roundedRect(px + 2.0f * s, py + 2.0f * s, 112.0f * s, 192.0f * s, 10.0f * s);
        glowStroke(color, 1.6f * s * line);

        if (detailed)
        {
            static constexpr float turns[] = { 0.35f, 0.6f, 0.45f };
            beginPath();
            for (int k = 0; k < 3; ++k)
            {
                const auto [kx, ky] = at(30.0f + 32.0f * k, 36.0f);
                const float r = 10.0f * s, a = (0.75f + 1.5f * turns[k]) * static_cast<float>(M_PI);
                circle(kx, ky, r);
                moveTo(kx + std::cos(a) * r * 0.45f, ky + std::sin(a) * r * 0.45f);
                lineTo(kx + std::cos(a) * r * 0.9f, ky + std::sin(a) * r * 0.9f);
            }
            glowStroke(color, 1.4f * s);
        }

        // the pedal's own symbol (blockGlyph()); thumbnails draw it a little higher, as they have no knobs
        const Glyph* glyph = blockGlyph(type->typeId);
        if (glyph == nullptr)
            glyph = &categoryGlyph(type->category);
        const float lift = detailed ? 0.0f : 6.0f;
        beginPath();
        for (const auto& points : glyph->strokes)
        {
            for (size_t k = 0; k < points.size(); ++k)
            {
                const auto [gx, gy] = at(points[k].first, points[k].second - lift);
                if (k == 0)
                    moveTo(gx, gy);
                else
                    lineTo(gx, gy);
            }
        }
        glowStroke(color, (detailed ? 2.6f : 6.0f) * s);
        for (const Glyph::Dot& dot : glyph->dots)
        {
            beginPath();
            circleAt(dot.x, dot.y - lift, dot.r * (detailed ? 1.0f : 1.4f));
            fillColor(color);
            fill();
        }

        beginPath();
        circleAt(62, 164, 14);
        if (detailed)
            circleAt(62, 164, 7);
        glowStroke(color, 1.6f * s * line);

        // the status LED (no name: the panel already shows it)
        if (led != Led::None)
        {
            const auto [lx, ly] = at(104, 164);
            drawLed(lx, ly, (detailed ? 3.2f : 5.5f) * s, theme::led, led == Led::On);
        }
        else if (detailed)
        {
            beginPath();
            circleAt(104, 164, 2.6f);
            fillColor(color);
            fill();
        }
    }

    // A stereo meter (the bottom bar; owner, 2026-12-28): its name, then a row of small lamps per channel like the knobs' rings,
    // in the highlight, orange from -12 dB up, the last peak faintly lit for a moment; the last lamp of each row is the
    // clip light, red until it's clicked
    void drawMeterH(float x, float cy, float w, uint32_t left, uint32_t right, bool latched, Hit clipHit,
                    const char* name)
    {
        constexpr float nameW = 30.0f, radius = 1.65f, rowGap = 8.0f;
        label(x, cy, name, latched ? theme::bad : theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const LampMeter meter = LampMeter::fitting(w - nameW);
        const float first = x + nameW + radius, last = x + w - radius;
        const float step = (last - first) / static_cast<float>(meter.lamps);
        auto lamp = [&](float lx, float ly, const Color& color) {
            beginPath();
            circle(lx, ly, radius);
            fillColor(color);
            fill();
        };
        for (int ch = 0; ch < 2; ++ch)
        {
            const uint32_t index = ch == 0 ? left : right;
            const float y = cy + (ch == 0 ? -0.5f : 0.5f) * rowGap;
            const int held = meter.lampAt(heldPeak(index).db());
            for (int i = 0; i < meter.lamps; ++i)
            {
                const float lx = first + step * static_cast<float>(i);
                lamp(lx, y, theme::hair(0.1f));
                const float lit = std::max(meter.lit(i, fParams[index]), i == held ? 0.6f : 0.0f);
                if (lit <= 0.0f)
                    continue;
                const LampMeter::Tone tone = meter.tone(i);
                const Color& color = tone == LampMeter::Tone::Plain ? theme::accent
                                     : tone == LampMeter::Tone::Hot ? theme::meterHot : theme::meterHotter;
                lamp(lx, y, color.withAlpha(lit));
            }
            lamp(last, y, latched ? theme::bad : theme::hair(0.1f));
        }
        fHits.push_back({ { last - 8.0f, cy - 12.0f, 16.0f, 24.0f }, clipHit, 0 }); // click to reset
    }

    // The held peak of one of the four meter parameters
    HeldPeak& heldPeak(uint32_t index)
    {
        return fHeldPeaks[index == kParamInPeakL ? 0 : index == kParamInPeakR ? 1 : index == kParamOutPeakL ? 2 : 3];
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Sections

    // The preset's name, which opens the preset menu, between arrows to the previous and next preset (owner, 2026-12-25)
    void drawPresetButton(const Rect& r, const std::string& name, bool open)
    {
        const float endW = r.w < 240.0f ? 25.0f : 32.0f;
        const Rect middle { r.x + endW, r.y, r.w - 2 * endW, r.h };
        if (open)
            onSurface(r, theme::accent, 6.0f);
        else
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, middle.contains(fMouseX, fMouseY));
        for (const float side : { -1.0f, 1.0f })
        {
            const Rect end { side < 0.0f ? r.x : r.x + r.w - endW, r.y, endW, r.h };
            if (!open && end.contains(fMouseX, fMouseY))
                fillRect(end.x + 1.0f, end.y + 1.0f, end.w - 2.0f, end.h - 2.0f, theme::tileHover, 5.0f);
            const float dx = std::round(side < 0.0f ? end.x + end.w : end.x) + 0.5f;
            beginPath();
            moveTo(dx, r.y + 5.0f);
            lineTo(dx, r.y + r.h - 5.0f);
            strokeColor(open ? theme::accent.withAlpha(0.5f) : theme::hair(0.16f));
            strokeWidth(1.0f);
            stroke();
            lineCap(ROUND);
            lineJoin(ROUND);
            strokeColor(open ? theme::accent : theme::text);
            strokeWidth(1.2f);
            drawIconLines(end.x + end.w / 2, end.y + end.h / 2,
                          { { -2.2f * side, -4.5f }, { 2.2f * side, 0.0f }, { -2.2f * side, 4.5f } });
            lineCap(BUTT);
            lineJoin(MITER);
            fHits.push_back({ end, Hit::PresetStep, 0, side });
        }
        constexpr float chevronW = 24.0f;
        fontSize(13.0f);
        label(middle.x + (middle.w - chevronW) / 2 + 4.0f, r.y + r.h / 2,
              fitText(name, middle.w - chevronW - 8.0f).c_str(), open ? theme::accent : theme::text, 13.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        drawChevron(middle.x + middle.w - 15.0f, r.y + r.h / 2, open ? theme::accent : theme::textDim);
        fHits.push_back({ middle, Hit::PresetMenu, 0 });
    }

    void drawTopBar()
    {
        surface(0, 0, fWidth, kTopBarHeight, 0.0f, Surface::Bar);
        // the logo at full size from ~1000 px wide; narrower windows shrink it so the buttons still fit
        const float logoRight = drawLogo(10.0f, kTopBarHeight / 2, fWidth - 590.0f);

        // preset menu with the preset's name (• when changed since it was saved or opened)
        constexpr float bh = 36.0f, by = (kTopBarHeight - bh) / 2;
        const std::string preset = presetName() + (presetModified() ? " •" : "");
        // narrower on a small window, so the icon buttons on the right (224 px) still fit
        // (Undo and Redo give the preset's name some of their room there)
        const float room = fWidth - 224.0f - 12.0f - (logoRight + 28.0f) - 8.0f;
        const float undoW = std::clamp((room - 6.0f - 230.0f) / 2, 58.0f, 76.0f);
        const float presetWidth = std::clamp(room - 6.0f - 2 * undoW, 160.0f, 280.0f);
        const Rect presetButton { logoRight + 28.0f, by, presetWidth, bh };
        fTourPresetArea = presetButton;
        fPresetButtonX = presetButton.x;
        const bool presetMenuOpen = fDialog == Dialog::Menu && fPresetMenu;
        drawPresetButton(presetButton, preset, presetMenuOpen);
        const Rect undo { presetButton.x + presetButton.w + 8.0f, by, undoW, bh };
        const Rect redo { undo.x + undo.w + 6.0f, by, undoW, bh };
        drawButton(undo, "Undo", false, theme::accent, Hit::Undo, 0);
        drawButton(redo, "Redo", false, theme::accent, Hit::Redo, 0);
        if (!fUndo.canUndo())
            veil(undo);
        if (!fUndo.canRedo())
            veil(redo);

        std::string learnText;
        if (fLearnParam >= 0)
        {
            learnText = "MIDI learn: move a controller for " + paramName(fLearnParam) + "  (Esc cancels)";
            label(redo.x + redo.w + 16.0f, kTopBarHeight / 2, learnText.c_str(), theme::accent, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
        }
        // icon buttons on the right; hovering shows what they do
        constexpr float iw = 40.0f, step = 46.0f;
        // no global bypass button (owner, 2026-11-13: the DAW's own bypass does it; the parameter stays for hosts)
        const Rect anchor { fWidth - 16.0f - iw + step, by, iw, bh };
        drawIconButton({ anchor.x - step, by, iw, bh }, Icon::Gear, fDialog == Dialog::Settings, Hit::OpenSettings, 0);
        drawIconButton({ anchor.x - 2 * step, by, iw, bh }, Icon::TuningFork, fParams[kParamTuner] >= 0.5f,
                       Hit::Toggle, kParamTuner);
        // the looper (owner, 2026-11-01): opens its page; a dot in the state's colour while it records or plays
        const Rect loop { anchor.x - 3 * step, by, iw, bh };
        drawIconButton(loop, Icon::Loop, fLooperPanel, Hit::LooperPanel, 0);
        if (const LooperReport report = looperReport(); report.state != LooperState::Empty)
        {
            beginPath();
            circle(loop.x + loop.w - 7.0f, loop.y + 7.0f, 3.5f);
            fillColor(looperStateColor(report.state));
            fill();
        }

        // Metronome: on/off, flashing on every beat, and ▾ for its panel
        const bool running = fParams[kParamMetronome] >= 0.5f;
        // (owner, 2026-12-21: one button split in two, on/off on the left, the panel on the right; lit like the
        // tuner's and looper's, its beat a faint flash of the highlight, no longer a bright white one)
        const Rect metro { anchor.x - 4 * step - 30.0f, by, iw + 28.0f, bh };
        fTourToolsArea = { metro.x, by, anchor.x - 2 * step + iw - metro.x, bh };
        drawSplitButton(metro, iw, Icon::Metronome, running, fMetroPanel, Hit::Toggle, kParamMetronome,
                        Hit::MetroPanel, 0);
        const float pulse = beatPulse();
        if (running && pulse > 0.0f)
            fillRect(metro.x, metro.y, iw, metro.h, theme::accent.withAlpha(0.14f * pulse), 6.0f);

        // the latency the host is told, in gray: two short lines left of the buttons, gone where there's
        // no room (owner, 2026-12-25). Its room is a fixed width, so it doesn't come and go as the numbers
        // change, and what else shows there comes first: MIDI learn's message, a new release
        const std::optional<PublishedBuild> update = availableUpdate();
        const auto width = [this](const char* t, float size) {
            fontSize(size);
            Rectangle<float> bounds;
            return textBounds(0, 0, t, nullptr, bounds);
        };
        float usedTo = redo.x + redo.w;
        if (fLearnParam >= 0)
            usedTo += 16.0f + width(learnText.c_str(), 13.0f);
        else if (update)
            usedTo += 16.0f + updateBannerWidth(*update);
        const float latencyRight = metro.x - 10.0f, latencyLeft = latencyRight - width("PDC 0000", 9.0f);
        const bool latencyShown = latencyLeft >= usedTo + 10.0f;
        if (latencyShown)
        {
            char ms[32], pdc[32];
            const auto samples = static_cast<int>(std::lround(fParams[kParamLatencySamples]));
            std::snprintf(ms, sizeof(ms), "%.*f ms", samples > 0 ? 1 : 0, fParams[kParamLatencyMs]);
            std::snprintf(pdc, sizeof(pdc), "PDC %d", samples);
            label(latencyRight, kTopBarHeight / 2 - 8.0f, ms, theme::textDim, 9.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            label(latencyRight, kTopBarHeight / 2 + 8.0f, pdc, theme::textDim, 9.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            const float w = std::max(width(ms, 9.0f), width(pdc, 9.0f));
            fHits.push_back({ { latencyRight - w, by, w, bh }, Hit::Latency, 0 });
        }

        // a new release: after Redo (not during MIDI learn, which shows its message there), up to the latency or metronome
        if (update && fLearnParam < 0)
            drawUpdateBanner(redo.x + redo.w + 16.0f, latencyShown ? latencyLeft - 10.0f : metro.x - 12.0f, by, bh, *update);
    }

    // The logo (LogoImage.cpp: the moon and the wordmark), its left edge at x and centred on y, ending by maxRight
    // if it can (down to 70% of its size); returns where it ends. Its images have room around them, so it's drawn a
    // little past the bar's padding. The Iris theme shows the moon's sliver and the meteor's light in their own
    // colours, the logo as the owner picked it (2026-12-23); the others tint them with the highlight colour (owner,
    // 2026-10-30), with a gradient on, the gradient's colour where they sit. The dark moon and the meteor stay as they
    // are.
    float drawLogo(float x, float y, float maxRight)
    {
        // the image's height, margins included: capitals 21.6 px high, the moon 48 across
        constexpr float kLogoHeight = 68.4f;
        if (!fLogoTried)
        {
            fLogoTried = true;
            loadImage(fLogoMoon, kLogoMoon, kLogoMoonSize);
            loadImage(fLogoMark, kLogoMark, kLogoMarkSize);
            loadImage(fLogoMarkIris, kLogoMarkIris, kLogoMarkIrisSize);
            loadImage(fLogoMeteor, kLogoMeteor, kLogoMeteorSize);
            loadImage(fLogoWordmark, kLogoWordmark, kLogoWordmarkSize);
            loadImage(fLogoDayMoon, kLogoDayMoon, kLogoDayMoonSize);
        }
        const Size<uint> size = fLogoWordmark.getSize();
        if (!fLogoMoon.isValid() || !fLogoMark.isValid() || !fLogoMarkIris.isValid() || !fLogoMeteor.isValid()
            || !fLogoWordmark.isValid() || !fLogoDayMoon.isValid() || size.getHeight() == 0)
        {
            fontSize(24.0f);
            fillColor(theme::text);
            textAlign(ALIGN_LEFT | ALIGN_MIDDLE);
            return text(x + 6.0f, y, "Lunar Rig", nullptr);
        }
        const float aspect = static_cast<float>(size.getWidth()) / size.getHeight();
        const float h = std::clamp((maxRight - x) / (aspect - 0.06f), kLogoHeight * 0.7f, kLogoHeight);
        const float w = h * aspect, top = y - h / 2;
        const ink::Theme& look = ink::themeNamed(fSettings.theme);
        const bool iris = look.name == "Iris";
        Paint mark = imagePattern(x, top, w, h, 0.0f, iris ? fLogoMarkIris : fLogoMark, 1.0f);
        // (a theme with the logo's own colours tints the sliver and the white wordmark with them: Glacier; the moon's
        // centre is 67 of the image's 152 units across, resources/logo/lunar-rig.svg's viewBox)
        const auto rgb = [](ink::Rgb c) { return Color(c.r, c.g, c.b); };
        if (!iris)
            mark.innerColor = mark.outerColor = look.logoTint ? rgb(look.logoMark)
                                                              : highlightAt(x + h * 67.0f / 152.0f, y);
        Paint word = imagePattern(x, top, w, h, 0.0f, fLogoWordmark, 1.0f);
        if (theme::isLight())
            word.innerColor = word.outerColor = theme::text;
        else if (look.logoTint)
            word.innerColor = word.outerColor = rgb(look.logoText);
        const auto draw = [&](const Paint& layer) {
            beginPath();
            rect(x, top, w, h);
            fillPaint(layer);
            fill();
        };
        if (theme::isLight()) // the moon as it looks by day, with no strike (owner, 2026-12-28)
            draw(imagePattern(x, top, w, h, 0.0f, fLogoDayMoon, 1.0f));
        else
        {
            draw(imagePattern(x, top, w, h, 0.0f, fLogoMoon, 1.0f));
            draw(mark);
            draw(imagePattern(x, top, w, h, 0.0f, fLogoMeteor, 1.0f));
        }
        // the letters' strokes are 2.1 of those 152 units wide: under about 1.5 pixels they'd come out gray, so
        // they're drawn twice there, which brightens the thin lines without changing their shape
        draw(word);
        if (h * uiScale() < 110.0f)
            draw(word);
        return x + w - h * 0.06f; // less the image's margin on the right
    }

    // How wide drawUpdateBanner()'s shorter form is
    float updateBannerWidth(const PublishedBuild& update)
    {
        fontSize(13.0f);
        Rectangle<float> bounds;
        return textBounds(0, 0, ("build " + std::to_string(update.build) + " is out").c_str(), nullptr, bounds) + 24.0f + 30.0f;
    }

    // "Lunar Rig 0.1.0 build 412 is out" (shorter when space is tight) and a ×, between x and maxX; returns where it ends
    float drawUpdateBanner(float x, float maxX, float y, float h, const PublishedBuild& update)
    {
        constexpr float closeW = 30.0f;
        fontSize(13.0f);
        Rectangle<float> bounds;
        const std::string build = "build " + std::to_string(update.build);
        std::string text = "Lunar Rig " + update.version + " " + build + " is out";
        float textW = textBounds(0, 0, text.c_str(), nullptr, bounds);
        if (x + textW + 24.0f + closeW > maxX)
        {
            text = build + " is out";
            textW = textBounds(0, 0, text.c_str(), nullptr, bounds);
        }
        const Rect open { x, y, textW + 24.0f, h };
        if (open.x + open.w + closeW > maxX)
            return x - 16.0f; // no room at all on a narrow window; About still has the toggle
        const Rect close { open.x + open.w, y, closeW, h };
        const Rect all { x, y, open.w + close.w, h };
        surface(all.x, all.y, all.w, all.h, 6.0f, Surface::Button, all.contains(fMouseX, fMouseY));
        beginPath();
        roundedRect(all.x + 0.5f, all.y + 0.5f, all.w - 1.0f, all.h - 1.0f, 6.0f);
        strokeColor(theme::accent.withAlpha(0.8f));
        strokeWidth(1.0f);
        stroke();
        const bool overOpen = open.contains(fMouseX, fMouseY), overClose = close.contains(fMouseX, fMouseY);
        label(open.x + open.w / 2, y + h / 2, text.c_str(), overOpen ? theme::accent : theme::text, 13.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        label(close.x + close.w / 2 - 2.0f, y + h / 2, "×", overClose ? theme::text : theme::textDim, 18.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ open, Hit::UpdateOpen, 0 });
        fHits.push_back({ close, Hit::UpdateDismiss, 0 });
        return all.x + all.w;
    }

    // 1 right after a beat, fading to 0 over 150 ms
    float beatPulse() const
    {
        if (fParams[kParamMetroBeat] < 0.0f || fParams[kParamMetroSilent] >= 0.5f)
            return 0.0f;
        const float since = std::chrono::duration<float>(std::chrono::steady_clock::now() - fBeatAt).count();
        return std::clamp(1.0f - since / 0.15f, 0.0f, 1.0f);
    }

    void drawSlider(const Rect& r, uint32_t index, bool enabled = true)
    {
        const float n = std::clamp(normalized(index), 0.0f, 1.0f);
        globalAlpha(enabled ? 1.0f : 0.4f);
        fillRect(r.x, r.y + r.h / 2 - 2.0f, r.w, 4.0f, theme::inset, 2.0f);
        fillRect(r.x, r.y + r.h / 2 - 2.0f, r.w * n, 4.0f, theme::accent, 2.0f);
        beginPath();
        circle(r.x + r.w * n, r.y + r.h / 2, 7.0f);
        fillColor(theme::text);
        fill();
        globalAlpha(1.0f);
        // the hit rect maps x to the value, so it's exactly the track
        if (enabled)
            fHits.push_back({ r, Hit::Slider, static_cast<int>(index) });
    }

    // [−] value [+]
    void drawStepper(float x, float y, float w, const char* text, uint32_t index, float step)
    {
        drawValueButton({ x, y, 24.0f, 24.0f }, "−", false, Hit::Step, index, -step);
        label(x + w / 2, y + 12.0f, text, theme::text, 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        drawValueButton({ x + w - 24.0f, y, 24.0f, 24.0f }, "+", false, Hit::Step, index, step);
    }

    // The metronome's page (owner, 2026-12-26: the old one looked "very cluttered"; mockup 6 of ten, the ring): the bar
    // as a ring of beats round the tempo, what's clicked on its left, the trainers on its right
    void drawMetronome()
    {
        const Rect panel { 16.0f, kTopBarHeight + 16.0f, fWidth - 32.0f,
                           fHeight - kBottomBarHeight - kTopBarHeight - 32.0f };
        surface(panel.x, panel.y, panel.w, panel.h, 10.0f, Surface::Panel);
        label(panel.x + 20.0f, panel.y + 24.0f, "Metronome", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawValueButton({ panel.x + panel.w - 32.0f, panel.y + 8.0f, 24.0f, 24.0f }, "×", false, Hit::MetroPanel, 0, 0);

        const float side = std::clamp(panel.w * 0.28f, 244.0f, 330.0f);
        const float top = panel.y + 46.0f, height = panel.h - 58.0f;
        drawMetronomeSettings({ panel.x + 20.0f, top, side, height });
        drawMetronomeTrainers({ panel.x + panel.w - 20.0f - side, top, side, height });
        const float left = panel.x + 20.0f + side + 14.0f;
        drawMetronomeRing({ left, panel.y + 14.0f, panel.x + panel.w - 34.0f - side - left, panel.h - 26.0f });
    }

    // The ring in the middle, with the tempo in it and the transport under it
    void drawMetronomeRing(const Rect& r)
    {
        const bool running = fParams[kParamMetronome] >= 0.5f;
        const bool sync = fParams[kParamMetroSync] >= 0.5f;
        const bool trainer = fParams[kParamMetroTrainer] >= 0.5f;
        const bool live = running && fParams[kParamMetroBeat] >= 0.0f;
        const int current = live ? static_cast<int>(fParams[kParamMetroBeat]) : -1;

        constexpr float transportH = 32.0f, statusH = 20.0f, gap = 12.0f;
        const float size = std::min({ r.w, r.h - transportH - statusH - gap, 420.0f });
        const float cx = r.x + r.w / 2;
        const float y = r.y + (r.h - size - transportH - statusH - gap) / 2;
        const float cy = y + size / 2;

        // the beats: one band all the way round, cut by straight gaps of one width, each beat filled from the outer edge
        // as far and as brightly as its accent, the one being heard lit. A click on one cycles it.
        const float scale = size / 400.0f, outer = size / 2, band = 27.0f * scale;
        fBeatRing = { metroBeats(), static_cast<uint32_t>(fParams[kParamMetroGrouping]), 5.0f * scale };
        fBeatRingX = cx;
        fBeatRingY = cy;
        fBeatRingInner = outer - band - 6.0f;
        fBeatRingOuter = outer + 3.0f;
        const float pulse = beatPulse();
        constexpr float quarter = BeatRing::kTurn / 4;
        const int hovered = fDialog == Dialog::None
                                ? fBeatRing.beatAt(fMouseX - cx, fMouseY - cy, fBeatRingInner, fBeatRingOuter) : -1;
        for (int i = 0; i < fBeatRing.beats; ++i)
        {
            static constexpr float depth[] = { 0.0f, 0.34f, 0.67f, 1.0f };
            static constexpr float brightness[] = { 0.0f, 0.2f, 0.26f, 0.34f };
            const int level = std::clamp(static_cast<int>(fParams[kParamMetroAccent1 + static_cast<uint32_t>(i)]), 0, 3);
            const bool lit = i == current;
            // filled shapes, not thick strokes: NanoVG cuts a stroked arc's ends askew, along its first straight piece
            const auto filled = [&](float inner, const Color& color) {
                beginPath();
                arc(cx, cy, outer, fBeatRing.start(i, outer) - quarter, fBeatRing.end(i, outer) - quarter, CW);
                arc(cx, cy, inner, fBeatRing.end(i, inner) - quarter, fBeatRing.start(i, inner) - quarter, CCW);
                closePath();
                fillColor(color);
                fill();
            };
            filled(outer - band, theme::textDim.withAlpha(i == hovered ? 0.24f : 0.12f));
            const float inner = outer - band * (lit ? std::max(depth[level], depth[1]) : depth[level]);
            if (lit || level > 0)
                filled(inner, lit ? theme::accent : theme::textDim.withAlpha(brightness[level]));
            if (lit && pulse > 0.0f)
                filled(inner, Color(255, 255, 255, 0.5f * pulse));

            // the clicks inside it: the beat, in line with the gap before it, and its subdivisions, where they fall
            const auto& offsets = Metronome::subdivisionOffsets(static_cast<MetroSubdivision>(
                std::clamp(static_cast<int>(fParams[kParamMetroSubdivision]), 0, static_cast<int>(MetroSubdivision::Count) - 1)));
            const float dots = outer - band - 13.0f * scale;
            const float room = fBeatRing.sector() * dots / static_cast<float>(std::max<size_t>(4, offsets.size()));
            for (size_t k = 0; k < offsets.size(); ++k)
            {
                const float angle = (static_cast<float>(i) + static_cast<float>(offsets[k])) * fBeatRing.sector();
                const float radius = std::min(room * 0.36f, (k == 0 ? 4.4f : 3.0f) * std::max(0.8f, scale));
                beginPath();
                circle(cx + std::sin(angle) * dots, cy - std::cos(angle) * dots, radius);
                fillColor(lit && k == 0 ? theme::accent : theme::textDim.withAlpha(level == 0 ? 0.25f : k == 0 ? 0.8f : 0.5f));
                fill();
            }
            // drawnHitAt() asks the ring which beat it is
            fHits.push_back({ { cx - fBeatRingOuter, cy - fBeatRingOuter, 2 * fBeatRingOuter, 2 * fBeatRingOuter },
                              Hit::MetroAccent, i });
        }

        // the tempo: what's being played if the trainer or the DAW sets it. Dragging it up or down changes it.
        float shown = fParams[kParamMetroTempo];
        if ((trainer || sync) && live)
            shown = fParams[kParamMetroLiveTempo];
        else if (trainer && !sync)
            shown = fParams[kParamMetroTrainerStart];
        const bool unknown = sync && !live;
        const bool locked = trainer || sync;
        const float number = std::clamp(68.0f * scale, 46.0f, 72.0f);
        const float by = cy + number * 0.62f + 6.0f; // the step buttons
        char bpm[16];
        std::snprintf(bpm, sizeof(bpm), unknown ? "DAW" : "%.0f", shown);
        const Rect numberRect { cx - number * 1.3f, cy - number * 0.98f, number * 2.6f, number * 1.05f };
        const bool turning = !locked && fDragParam == static_cast<int>(kParamMetroTempo);
        label(cx, cy - number * 0.42f, bpm, turning ? theme::accent : theme::text, number, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, cy + number * 0.3f, unknown ? "tempo" : (std::string("BPM · ") + tempoMarking(shown)).c_str(),
              theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        if (locked)
        {
            label(cx, by + 12.0f, sync ? "Set by the DAW" : "Set by the trainer", theme::textDim, 11.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
        }
        else
        {
            fHits.push_back({ numberRect, Hit::Knob, static_cast<int>(kParamMetroTempo) });
            drawValueButton({ cx - 70.0f, by, 34.0f, 26.0f }, "−5", false, Hit::Step, kParamMetroTempo, -5.0f);
            drawValueButton({ cx - 33.0f, by, 31.0f, 26.0f }, "−1", false, Hit::Step, kParamMetroTempo, -1.0f);
            drawValueButton({ cx + 2.0f, by, 31.0f, 26.0f }, "+1", false, Hit::Step, kParamMetroTempo, 1.0f);
            drawValueButton({ cx + 36.0f, by, 34.0f, 26.0f }, "+5", false, Hit::Step, kParamMetroTempo, 5.0f);
        }

        // tap, start, DAW sync
        const float ty = y + size + gap, w = std::min(r.w, 340.0f), x = cx - w / 2;
        const float tapFlash = std::clamp(1.0f - std::chrono::duration<float>(std::chrono::steady_clock::now() -
                                                                              fTapAt).count() / 0.15f, 0.0f, 1.0f);
        drawButton({ x, ty, 64.0f, transportH }, "Tap", tapFlash > 0.0f, theme::accent, Hit::Tap, 0);
        drawButton({ x + 72.0f, ty, w - 168.0f, transportH }, running ? "■  Stop" : "▶  Start", running, theme::accent,
                   Hit::Toggle, kParamMetronome);
        drawButton({ x + w - 88.0f, ty, 88.0f, transportH }, "DAW sync", sync, theme::accent, Hit::Toggle, kParamMetroSync);

        char status[96];
        if (!running)
            std::snprintf(status, sizeof(status), "Stopped");
        else if (!live)
            std::snprintf(status, sizeof(status), sync ? "Waiting for the DAW to play" : "Starting…");
        else
            std::snprintf(status, sizeof(status), "Bar %d · Beat %d%s", static_cast<int>(fParams[kParamMetroBar]) + 1,
                          current + 1, fParams[kParamMetroSilent] >= 0.5f ? " · (muted)" : "");
        label(cx, ty + transportH + 13.0f, status, theme::textDim, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // A dropdown's button: what's picked, on the left, and a chevron
    void drawDropdown(const Rect& r, const char* str, Hit kind, int index, int note = -1)
    {
        surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, r.contains(fMouseX, fMouseY));
        float x = r.x + 10.0f;
        if (note >= 0)
            x += drawSubdivisionNotes(x, r.y + r.h / 2, note, theme::text) + 10.0f;
        fontSize(13.0f);
        label(x, r.y + r.h / 2, fitText(str, r.x + r.w - 24.0f - x).c_str(), theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawChevron(r.x + r.w - 13.0f, r.y + r.h / 2, theme::accent);
        fHits.push_back({ r, kind, index });
    }

    // On the left: the meter, its grouping, the subdivision and the sound
    void drawMetronomeSettings(const Rect& r)
    {
        // the rows spread out a little when there's room
        const float air = std::clamp((r.h - 326.0f) / 10.0f, 0.0f, 15.0f);
        float y = r.y;
        char text[32];
        const auto heading = [&](const char* name) {
            label(r.x, y + 9.0f, name, theme::text, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            y += 22.0f + air;
        };
        const auto caption = [&](const char* name) {
            label(r.x, y + 7.0f, name, theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            y += 17.0f;
        };

        heading("Beat");
        caption("Meter");
        std::snprintf(text, sizeof(text), "%d beats", metroBeats());
        drawStepper(r.x, y, 110.0f, text, kParamMetroBeats, 1.0f);
        label(r.x + 118.0f, y + 12.0f, "/", theme::textDim, 14.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        const int noteValue = std::clamp(static_cast<int>(fParams[kParamMetroNoteValue]), 0, 3);
        std::snprintf(text, sizeof(text), "%d", kNoteValues[noteValue]);
        const Rect value { r.x + 126.0f, y, std::min(82.0f, r.w - 126.0f - kStepArrowsWidth - 3.0f), 24.0f };
        drawDropdown(value, text, Hit::MetroNoteValue, 0);
        drawStepArrows(value, Hit::Step, kParamMetroNoteValue, noteValue > 0, noteValue < 3);
        y += 30.0f + air;

        caption("Grouping");
        const float reset = 104.0f, grouping = r.w - reset - 6.0f;
        drawDropdown({ r.x, y, grouping, 26.0f }, groupingText(currentGroups()).c_str(), Hit::MetroGrouping, 0);
        drawButton({ r.x + grouping + 6.0f, y, reset, 26.0f }, "Reset accents", false, theme::accent,
                   Hit::MetroResetAccents, 0);
        y += 32.0f + air;

        caption("Subdivision");
        const int subdivision = std::clamp(static_cast<int>(fParams[kParamMetroSubdivision]), 0, kSubdivisions - 1);
        const Rect button { r.x, y, r.w - kStepArrowsWidth - 3.0f, 32.0f };
        drawDropdown(button, kSubdivisionNames[subdivision], Hit::MetroSubdivision, 0, subdivision);
        drawStepArrows(button, Hit::Step, kParamMetroSubdivision, subdivision > 0, subdivision < kSubdivisions - 1);
        y += 41.0f + air;
        drawDivider(r.x, y, r.w);
        y += 9.0f + air;

        heading("Sound");
        static constexpr const char* sounds[] = { "Classic", "Digital", "Beep" };
        const float seg = (r.w - 2 * 4.0f) / 3.0f;
        for (int i = 0; i < 3; ++i)
            drawValueButton({ r.x + i * (seg + 4.0f), y, seg, 26.0f }, sounds[i],
                            static_cast<int>(fParams[kParamMetroSound]) == i, Hit::SetValue, kParamMetroSound,
                            static_cast<float>(i));
        y += 30.0f + air / 2;
        for (const uint32_t index : { kParamMetroVolume, kParamMetroSubVolume })
        {
            label(r.x, y + 12.0f, index == kParamMetroVolume ? "Volume" : "Subdivisions", theme::textDim, 12.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            std::snprintf(text, sizeof(text), "%.0f%%", fParams[index]);
            label(r.x + r.w, y + 12.0f, text, theme::text, 12.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            drawSlider({ r.x + 96.0f, y, r.w - 96.0f - 46.0f, 24.0f }, index);
            y += 26.0f + air / 2;
        }
    }

    // On the right: the trainers, each with its settings only while it's on
    void drawMetronomeTrainers(const Rect& r)
    {
        const float air = std::clamp((r.h - 326.0f) / 10.0f, 0.0f, 15.0f);
        float y = r.y;
        char text[48];
        const auto row = [&](const char* name, uint32_t index, const char* unit) {
            label(r.x, y + 12.0f, name, theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            std::snprintf(text, sizeof(text), "%.0f %s", fParams[index], unit);
            drawStepper(r.x + r.w - 130.0f, y, 130.0f, text, index, 1.0f);
            y += 28.0f + air / 2;
        };
        const auto note = [&](const char* line, const Color& color) {
            fontSize(11.0f);
            label(r.x, y + 9.0f, fitText(line, r.w).c_str(), color, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            y += 22.0f + air / 2;
        };

        label(r.x, y + 9.0f, "Tempo trainer", theme::text, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        y += 24.0f + air;
        static constexpr const char* modes[] = { "Off", "Step", "Gradual" };
        const int mode = static_cast<int>(fParams[kParamMetroTrainer]);
        const float seg = (r.w - 2 * 4.0f) / 3.0f;
        for (int i = 0; i < 3; ++i)
            drawValueButton({ r.x + i * (seg + 4.0f), y, seg, 26.0f }, modes[i], mode == i, Hit::SetValue,
                            kParamMetroTrainer, static_cast<float>(i));
        y += 34.0f + air;
        if (mode == 0)
        {
            note("The tempo stays where you set it", theme::textDim);
        }
        else
        {
            row("Start", kParamMetroTrainerStart, "BPM");
            row("End", kParamMetroTrainerEnd, "BPM");
            if (mode == 2)
            {
                row("Over", kParamMetroTrainerBars, "bars");
            }
            else
            {
                row("Change by", kParamMetroTrainerStep, "BPM");
                row("Every", kParamMetroTrainerEvery, "bars");
            }
            if (fParams[kParamMetroSync] >= 0.5f)
                note("Off while the DAW sets the tempo", theme::warn);
        }

        y += 4.0f + air;
        drawDivider(r.x, y, r.w);
        y += 9.0f + air;
        const bool gapOn = fParams[kParamMetroGap] >= 0.5f;
        label(r.x, y + 12.0f, "Gap trainer", theme::text, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawSwitch({ r.x + r.w - 42.0f, y, 42.0f, 24.0f }, gapOn, kParamMetroGap);
        y += 32.0f + air;
        if (gapOn)
        {
            row("Play", kParamMetroGapPlay, "bars");
            row("Then mute", kParamMetroGapMute, "bars");
        }
        else
        {
            note("Mutes the click for a few bars", theme::textDim);
        }
    }

    // An on/off switch: its knob on the right, in the highlight, while on
    void drawSwitch(const Rect& r, bool on, uint32_t index)
    {
        if (on)
            onSurface(r, theme::accent, r.h / 2);
        else
            surface(r.x, r.y, r.w, r.h, r.h / 2, Surface::Button, r.contains(fMouseX, fMouseY));
        beginPath();
        circle(on ? r.x + r.w - r.h / 2 : r.x + r.h / 2, r.y + r.h / 2, r.h / 2 - 5.0f);
        fillColor(on ? theme::accent : theme::textDim);
        fill();
        fHits.push_back({ r, Hit::Toggle, static_cast<int>(index) });
    }

    // One beat of a subdivision as it's written, its left edge at x, about cy (26 high). Returns its width.
    float drawSubdivisionNotes(float x, float cy, int subdivision, const Color& color)
    {
        // where the notes are, the beams from each to the next, and the tuplet's number
        enum : int { None, One, Two, HalfLeft, HalfRight, Dot }; // HalfLeft: a second beam's stub on the note before
        struct Figure {
            int notes;
            float at[6];
            int beams[5];
            const char* tuplet;
        };
        static constexpr Figure figures[kSubdivisions] = {
            { 1, { 0 }, {}, nullptr },
            { 2, { 0, 13 }, { One }, nullptr },
            { 3, { 0, 11, 22 }, { One, One }, "3" },
            { 4, { 0, 9, 18, 27 }, { Two, Two, Two }, nullptr },
            { 5, { 0, 8, 16, 24, 32 }, { Two, Two, Two, Two }, "5" },
            { 6, { 0, 7, 14, 21, 28, 35 }, { Two, Two, Two, Two, Two }, "6" },
            { 2, { 0, 15 }, { None }, "3" },              // swing: a quarter and a flagged eighth
            { 2, { 0, 16 }, { Dot }, nullptr },           // a dotted eighth and a sixteenth
            { 3, { 0, 13, 22 }, { One, Two }, nullptr },
            { 3, { 0, 9, 22 }, { Two, One }, nullptr },
            { 3, { 0, 9, 22 }, { HalfLeft, HalfRight }, nullptr },
        };
        const Figure& figure = figures[std::clamp(subdivision, 0, kSubdivisions - 1)];
        const float head = cy + 8.0f, beam = cy - 5.5f;
        const auto line = [&](float x0, float y0, float x1, float y1, float width) {
            beginPath();
            moveTo(x0, y0);
            lineTo(x1, y1);
            strokeColor(color);
            strokeWidth(width);
            stroke();
        };
        const auto stem = [&](int i) { return x + figure.at[i] + 7.4f; };
        for (int i = 0; i < figure.notes; ++i)
        {
            save();
            translate(x + figure.at[i] + 4.0f, head);
            rotate(-0.35f);
            beginPath();
            ellipse(0.0f, 0.0f, 3.8f, 2.7f);
            fillColor(color);
            fill();
            restore();
            line(stem(i), head - 1.0f, stem(i), beam, 1.1f);
        }
        for (int i = 0; i + 1 < figure.notes; ++i)
        {
            const float x0 = stem(i) - 0.55f, x1 = stem(i + 1) + 0.55f, second = beam + 4.0f;
            const int kind = figure.beams[i];
            if (kind != None)
                line(x0, beam + 1.0f, x1, beam + 1.0f, 2.2f);
            if (kind == Two)
                line(x0, second + 1.0f, x1, second + 1.0f, 2.2f);
            if (kind == HalfLeft)
                line(x0, second + 1.0f, x0 + 5.0f, second + 1.0f, 2.2f);
            if (kind == HalfRight || kind == Dot)
                line(x1 - 5.0f, second + 1.0f, x1, second + 1.0f, 2.2f);
            if (kind == Dot)
            {
                beginPath();
                circle(x + figure.at[i] + 10.8f, head - 0.5f, 1.2f);
                fillColor(color);
                fill();
            }
            if (kind == None) // the swung eighth's flag
            {
                beginPath();
                moveTo(stem(i + 1), beam);
                bezierTo(stem(i + 1) + 0.8f, beam + 3.0f, stem(i + 1) + 4.2f, beam + 3.4f, stem(i + 1) + 3.2f, beam + 7.5f);
                strokeColor(color);
                strokeWidth(1.2f);
                stroke();
            }
        }
        if (figure.tuplet != nullptr)
            label((stem(0) + stem(figure.notes - 1)) / 2, beam - 5.0f, figure.tuplet, color, 6.5f, ALIGN_CENTER | ALIGN_MIDDLE);
        return figure.at[figure.notes - 1] + (figure.notes == 2 && figure.beams[0] == None ? 12.0f : 8.0f);
    }

    void openNoteValueMenu(const Rect& button)
    {
        std::vector<MenuEntry> entries;
        for (int i = 0; i < 4; ++i)
        {
            MenuEntry item { std::to_string(kNoteValues[i]), MenuAction::SetNoteValue, i };
            item.current = i == static_cast<int>(fParams[kParamMetroNoteValue]);
            entries.push_back(std::move(item));
        }
        openMenu(button.x, button.y + button.h + 4.0f, std::move(entries), button.w);
    }

    void openGroupingMenu(const Rect& button)
    {
        const std::vector<std::vector<int>> all = allGroupings();
        const std::vector<int> groups = currentGroups();
        std::vector<MenuEntry> entries;
        for (size_t i = 0; i < all.size(); ++i)
        {
            MenuEntry item { groupingText(all[i]), MenuAction::SetGrouping, static_cast<int>(i) };
            item.current = all[i] == groups;
            entries.push_back(std::move(item));
        }
        openMenu(button.x, button.y + button.h + 4.0f, std::move(entries), std::max(140.0f, button.w));
    }

    void openSubdivisionMenu(const Rect& button)
    {
        std::vector<MenuEntry> entries;
        for (int i = 0; i < kSubdivisions; ++i)
        {
            MenuEntry item { kSubdivisionNames[i], MenuAction::SetSubdivision, i };
            item.current = i == static_cast<int>(fParams[kParamMetroSubdivision]);
            item.notes = i;
            entries.push_back(std::move(item));
        }
        openMenu(button.x, button.y + button.h + 4.0f, std::move(entries), button.w);
    }

    // Small button that sets a parameter to a value, or steps it
    void drawValueButton(const Rect& r, const char* str, bool on, Hit kind, uint32_t index, float value)
    {
        drawButton(r, str, on, theme::accent, kind, static_cast<int>(index));
        fHits.back().value = value;
    }

    void drawTuner()
    {
        const Rect panel { 16.0f, kTopBarHeight + 16.0f, fWidth - 32.0f,
                           fHeight - kBottomBarHeight - kTopBarHeight - 32.0f };
        surface(panel.x, panel.y, panel.w, panel.h, 10.0f, Surface::Panel);
        const bool active = tunerActive();
        const double reference = fParams[kParamTunerReference];
        if (fTunerDisplay.hasNote())
        {
            fTunerNote = fTunerDisplay.note(reference);
            fTunerCents = static_cast<float>(fTunerDisplay.cents(reference));
            fNeedleCents = static_cast<float>(fTunerDisplay.needleCents(reference));
        }
        const float cents = active ? fTunerCents : 0.0f;
        const bool inTune = active && std::fabs(cents) <= kTunerInTuneCents;
        const Color stateColor = !active ? theme::textDim : inTune ? theme::good
                                                          : std::fabs(cents) <= 10.0f ? theme::warn : theme::accent;

        // header: mute, reference pitch
        const float hy = panel.y + 16.0f;
        label(panel.x + 16.0f, hy + 14.0f, "Tuner", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        // one view, the Arc needle (owner, 2026-12-21: Runes and Aurora removed; their hidden parameters, Tuner Runes
        // and Tuner Strobe, and the older Tuner Chevrons stay, unused)
        drawButton({ panel.x + 96.0f, hy, 76.0f, 28.0f }, "Mute", fParams[kParamTunerMute] >= 0.5f, theme::accent,
                   Hit::Toggle, kParamTunerMute);

        char ref[32];
        std::snprintf(ref, sizeof(ref), "A4 = %.0f Hz", fParams[kParamTunerReference]);
        const float rx = panel.x + panel.w - 16.0f;
        drawValueButton({ rx - 28.0f, hy, 28.0f, 28.0f }, "+", false, Hit::Step, kParamTunerReference, 1.0f);
        label(rx - 84.0f, hy + 14.0f, ref, theme::text, 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        drawValueButton({ rx - 168.0f, hy, 28.0f, 28.0f }, "−", false, Hit::Step, kParamTunerReference, -1.0f);
        fHits.push_back({ { rx - 136.0f, hy, 104.0f, 28.0f }, Hit::Knob, static_cast<int>(kParamTunerReference) });

        drawArc({ panel.x + 16.0f, panel.y + 56.0f, panel.w - 32.0f, panel.h - 72.0f }, active, inTune, stateColor);
    }

    // ---------------------------------------------------------------------------------------------------------------
    // Looper (owner, 2026-11-01: global, out of the chain; mockup 3 of ten, "Timeline with passes")

    LooperReport looperReport() const
    {
        LooperReport report;
        report.decodeState(fParams[kParamLooperState]);
        report.position = fParams[kParamLooperPosition];
        report.count = static_cast<int>(fParams[kParamLooperCount] + 0.5f);
        report.seconds = fParams[kParamLooperLength];
        return report;
    }

    static Color looperStateColor(LooperState state)
    {
        switch (state)
        {
        case LooperState::Recording: return theme::bad;
        case LooperState::Overdubbing: return theme::warn;
        case LooperState::Playing: return theme::good;
        case LooperState::CountIn: return theme::accent;
        case LooperState::DubCountIn: return theme::accent;
        case LooperState::Empty:
        case LooperState::Stopped: break;
        }
        return theme::textDim;
    }

    // The looper's state and waveform cells from the DSP: a new generation (a cleared loop) empties the waveform
    void looperOutput(uint32_t index, float value)
    {
        if (index == kParamLooperState)
        {
            LooperReport report;
            report.decodeState(value);
            if (report.generation != fLooperGeneration)
            {
                fLooperGeneration = report.generation;
                // a pass this UI deleted: its copy already moved the lanes up; any other new generation (Clear)
                // starts empty
                if (std::chrono::steady_clock::now() < fLooperKeepWaveUntil)
                    fLooperKeepWaveUntil = {};
                else
                    for (auto& lane : fLooperWave)
                        std::fill(std::begin(lane), std::end(lane), uint8_t { 0 });
            }
            return;
        }
        const LooperCell cell = decodeLooperCell(value);
        if (cell.generation == fLooperGeneration)
            fLooperWave[cell.lane][cell.column] = static_cast<uint8_t>(cell.peak);
    }

    // A file picked to save the loop to: the DSP writes the loop to its export file (Looper Export), and
    // finishLoopSave() encodes it there when the answer comes
    void requestLoopSave(const char* filename)
    {
        std::string path = filename;
        const std::string extension = fLooperSaveFlac ? ".flac" : ".wav";
        if (!lowerCase(path).ends_with(extension))
            path += extension;
        if (fInstanceId == 0)
        {
            showToast("The loop couldn't be saved: the plugin hasn't reported in yet.");
            return;
        }
        fLooperSavePath = path;
        fLooperSaveRequest = (static_cast<uint32_t>(fParams[kParamLooperExport] + 0.5f) + 1) % 8388607u;
        if (fLooperSaveRequest == 0)
            fLooperSaveRequest = 1;
        fLooperSavePending = true;
        fLooperSaveAt = std::chrono::steady_clock::now();
        setValue(kParamLooperExport, static_cast<float>(fLooperSaveRequest));
    }

    void finishLoopSave(uint32_t answer)
    {
        if (!fLooperSavePending || answer / 2 != fLooperSaveRequest)
            return;
        fLooperSavePending = false;
        const std::filesystem::path temp = looperExportFile(fInstanceId);
        const std::optional<std::string> bytes = answer % 2 == 1 ? readFile(temp) : std::nullopt;
        std::error_code error;
        std::filesystem::remove(temp, error);
        const std::optional<StereoAudio> audio = bytes ? decodeWav(*bytes) : std::nullopt;
        if (!audio || audio->left.empty())
        {
            showToast("There's no loop to save: record one, and save it while it plays or is stopped.");
            return;
        }
        const size_t frames = audio->left.size();
        const std::string encoded = fLooperSaveFlac
            ? encodeFlac(audio->left.data(), audio->right.data(), frames, audio->sampleRate)
            : encodeWav(audio->left.data(), audio->right.data(), frames, audio->sampleRate, false);
        const std::filesystem::path target = pathFromUtf8(fLooperSavePath);
        if (!writeFileAtomic(target, encoded))
        {
            showToast("The loop couldn't be saved to " + shortenHomePath(fLooperSavePath) + ".");
            return;
        }
        showToast("Saved the loop (" + looperTime(static_cast<float>(frames) / audio->sampleRate) + ") to "
                  + shortenHomePath(fLooperSavePath) + ".");
    }

    // Where Play starts the loop, 0..1 of the way round (Looper Start: counter * 1001 + where in 0..1000)
    void setLooperStart(float fraction)
    {
        if (fraction < 0.01f)
            fraction = 0.0f; // a click at the very start means the start
        const int where = static_cast<int>(std::lround(fraction * 1000.0f));
        const long counter = std::lround(fParams[kParamLooperStart]) / 1001 % 3999 + 1;
        setValue(kParamLooperStart, static_cast<float>(counter * 1001 + where));
        fLooperStart = where / 1000.0f;
        repaint();
    }

    // Deletes a pass (Looper Delete: counter * 8 + its lane); the waveform's copy moves the lanes after it up now,
    // and keeps them when the DSP's new generation comes
    void deleteLooperPass(int lane)
    {
        fLooperDeleteArmed = -1;
        if (lane < 0 || lane >= kLooperWaveLanes)
            return;
        const long counter = std::lround(fParams[kParamLooperDelete]) / 8 % 8000 + 1;
        setValue(kParamLooperDelete, static_cast<float>(counter * 8 + lane));
        for (int l = lane; l + 1 < kLooperWaveLanes; ++l)
            std::copy(std::begin(fLooperWave[l + 1]), std::end(fLooperWave[l + 1]), std::begin(fLooperWave[l]));
        std::fill(std::begin(fLooperWave[kLooperWaveLanes - 1]), std::end(fLooperWave[kLooperWaveLanes - 1]), uint8_t { 0 });
        fLooperKeepWaveUntil = std::chrono::steady_clock::now() + std::chrono::milliseconds(1500);
        repaint();
    }

    float looperValue(int param) const { return fParams[looperParam(param)]; }
    int looperInt(int param) const { return static_cast<int>(std::lround(looperValue(param))); }

    // One of the looper's footswitches: an icon over its name, lit in `color` while `on`; a momentary host parameter. `k` is
    // the icon's size (1: 18 px), `size` the name's
    void drawLooperSwitch(const Rect& r, int param, const char* name, bool on, const Color& color, float k, float size)
    {
        const bool hover = r.contains(fMouseX, fMouseY);
        if (on)
            onSurface(r, color, 8.0f);
        else
            surface(r.x, r.y, r.w, r.h, 8.0f, Surface::Button, hover);
        const float cx = r.x + r.w / 2, cy = r.y + r.h / 2 - 0.68f * size - 2.0f * k;
        const Color ink = on ? color : param == kLooperParamClear ? theme::textDim : theme::text;
        strokeColor(ink);
        strokeWidth(1.4f);
        lineJoin(ROUND);
        beginPath();
        if (param == kLooperParamRecDub)
        {
            circle(cx, cy, 9.0f * k);
            stroke();
            beginPath();
            circle(cx, cy, 5.0f * k);
            fillColor(ink);
            fill();
        }
        else if (param == kLooperParamPlayStop)
        {
            const LooperState state = looperReport().state;
            if (state == LooperState::Playing || state == LooperState::Overdubbing || state == LooperState::Recording
                || state == LooperState::DubCountIn)
                rect(cx - 6.5f * k, cy - 6.5f * k, 13.0f * k, 13.0f * k); // what a press does: stop
            else
            {
                moveTo(cx - 6.0f * k, cy - 9.0f * k);
                lineTo(cx + 9.0f * k, cy);
                lineTo(cx - 6.0f * k, cy + 9.0f * k);
                closePath();
            }
            stroke();
        }
        else
        {
            moveTo(cx - 7.0f * k, cy - 7.0f * k);
            lineTo(cx + 7.0f * k, cy + 7.0f * k);
            moveTo(cx + 7.0f * k, cy - 7.0f * k);
            lineTo(cx - 7.0f * k, cy + 7.0f * k);
            stroke();
        }
        lineJoin(MITER);
        label(cx, cy + 9.0f * k + 1.05f * size, name, ink, size, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ r, Hit::Momentary, static_cast<int>(looperParam(param)) });
    }

    // One of the looper's numbers under its name, centred on cx: drag it, turn the wheel over it, or click it and type
    // (Enter, Tab or a click elsewhere sets it). The dashes under it say so.
    void drawLooperNumber(float cx, float cy, float width, int param, Field field, const char* name)
    {
        const bool typing = fFocusedField == field;
        label(cx, cy - 12.0f, name, theme::textDim, 11.5f, ALIGN_CENTER | ALIGN_MIDDLE);
        if (typing)
        {
            const float w = std::max(width, 54.0f);
            drawTextField({ cx - w / 2, cy - 1.0f, w, 27.0f }, field, "");
            return;
        }
        fFields[field] = std::to_string(looperInt(param));
        fDrawnFields.push_back(field); // (Tab goes through them)
        const uint32_t index = looperParam(param);
        const Rect r { cx - width / 2 - 4.0f, cy - 22.0f, width + 8.0f, 48.0f };
        const bool active = fNumberParam == static_cast<int>(index)
                            || (fNumberParam < 0 && fDialog == Dialog::None && r.contains(fMouseX, fMouseY));
        const std::string text = param == kLooperParamBpm ? fFields[field] + " BPM" : fFields[field];
        label(cx, cy + 10.0f, text.c_str(), theme::text, 16.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fontSize(16.0f);
        Rectangle<float> bounds;
        const float w = std::max(18.0f, textBounds(0, 0, text.c_str(), nullptr, bounds));
        beginPath();
        for (float x = 0.0f; x < w; x += 6.0f)
        {
            moveTo(cx - w / 2 + x, cy + 22.5f);
            lineTo(cx - w / 2 + std::min(w, x + 3.5f), cy + 22.5f);
        }
        strokeColor(theme::accent.withAlpha(active ? 1.0f : 0.55f));
        strokeWidth(1.0f);
        stroke();
        fHits.push_back({ r, Hit::LooperNumber, static_cast<int>(index) });
    }

    // "1:07.3"
    static std::string looperTime(float seconds)
    {
        char buf[32];
        const int tenths = static_cast<int>(std::max(0.0f, seconds) * 10.0f + 0.5f);
        std::snprintf(buf, sizeof(buf), "%d:%02d.%d", tenths / 600, tenths / 10 % 60, tenths % 10);
        return buf;
    }

    // The looper page (owner, 2026-12-26: number 4 of ten mockups, to clear it of buttons): the transport, the state and
    // what plays the loop differently down the left; the loop as a timeline with a lane per pass; one row of settings
    // under it, the rarely used ones in a popup (drawLooperOptions())
    void drawLooper()
    {
        const Rect panel { 16.0f, kTopBarHeight + 16.0f, fWidth - 32.0f,
                           fHeight - kBottomBarHeight - kTopBarHeight - 32.0f };
        surface(panel.x, panel.y, panel.w, panel.h, 10.0f, Surface::Panel);
        const LooperReport report = looperReport();
        const LooperState state = report.state;
        const Color stateColor = looperStateColor(state);
        const bool countInMode = looperInt(kLooperParamMode) == 0;
        const int beats = std::clamp(looperInt(kLooperParamBeats), 1, 12);
        const int measures = std::clamp(looperInt(kLooperParamMeasures), 1, 16);
        const int loops = std::clamp(looperInt(kLooperParamLoops), 1, 8);
        const int countIn = std::clamp(looperInt(kLooperParamCountIn), 0, 16);
        const float bpm = looperValue(kLooperParamBpm);

        // the loop is on the bar grid if it's as long as the Count In settings make one (they may have changed since)
        const float gridSeconds = measures * beats * 60.0f / std::max(1.0f, bpm);
        const bool grid = countInMode && (state == LooperState::Empty || state == LooperState::CountIn
                                          || std::fabs(report.seconds - gridSeconds) < gridSeconds * 0.01f + 0.01f);

        // --- down the left: the transport, the state, Reverse, Half Speed and Save
        // (everything a little smaller in a small window: `t` is 0 at the smallest layout, 1 from the default one on)
        const float t = std::clamp((panel.h - 396.0f) / 160.0f, 0.0f, 1.0f);
        const auto between = [t](float small, float full) { return small + (full - small) * t; };
        const float railX = panel.x + 16.0f, railW = std::clamp(panel.w * 0.163f, 156.0f, 190.0f);
        const float railTop = panel.y + 16.0f, railBottom = panel.y + panel.h - 16.0f;
        const float right = panel.x + panel.w - 16.0f;
        constexpr float gap = 8.0f;

        const bool recording = state == LooperState::Recording || state == LooperState::Overdubbing
                            || state == LooperState::CountIn || state == LooperState::DubCountIn;
        const bool running = state == LooperState::Playing || state == LooperState::Overdubbing
                          || state == LooperState::Recording || state == LooperState::DubCountIn;
        float y = railTop;
        const float recH = between(100.0f, 132.0f), switchH = between(56.0f, 72.0f), half = (railW - gap) / 2;
        drawLooperSwitch({ railX, y, railW, recH }, kLooperParamRecDub, "Rec / Dub", recording, stateColor,
                         between(1.5f, 1.9f), between(14.5f, 16.5f));
        y += recH + gap;
        drawLooperSwitch({ railX, y, half, switchH }, kLooperParamPlayStop, running ? "Stop" : "Play", false,
                         theme::good, 0.9f, 12.0f);
        drawLooperSwitch({ railX + half + gap, y, half, switchH }, kLooperParamClear, "Clear", false, theme::text, 0.9f,
                         12.0f);
        y += switchH + between(20.0f, 38.0f);

        const char* stateName = state == LooperState::Recording   ? "Recording"
                              : state == LooperState::Overdubbing ? "Overdubbing"
                              : state == LooperState::Playing     ? "Playing"
                              : state == LooperState::Stopped     ? "Stopped"
                              : state == LooperState::CountIn     ? "Counting in"
                              : state == LooperState::DubCountIn  ? "Counting in"
                                                                  : "Ready";
        label(railX, y, stateName, stateColor, between(18.0f, 22.0f), ALIGN_LEFT | ALIGN_MIDDLE);
        // where it is: the pass, then the bar and beat on the grid (or the time)
        char buf[128];
        char line1[96] = "", line2[96] = "";
        const float beatsIn = report.position * measures * beats;
        const int bar = std::clamp(static_cast<int>(beatsIn / beats) + 1, 1, measures);
        const int beat = std::clamp(static_cast<int>(beatsIn) % beats + 1, 1, beats);
        const bool counting = state == LooperState::CountIn || (state == LooperState::DubCountIn && report.count > 0);
        const auto place = [&](char* line) {
            if (grid)
                std::snprintf(line, 96, "Bar %d  ·  Beat %d", bar, beat);
            else
                std::snprintf(line, 96, "%s of %s", looperTime(report.position * report.seconds).c_str(),
                              looperTime(report.seconds).c_str());
        };
        if (counting)
            std::snprintf(line1, sizeof(line1), "Click %d of %d", report.count, countIn);
        else if (state == LooperState::DubCountIn)
        {
            std::snprintf(line1, sizeof(line1), "Pass %d is next", report.lanes + 1);
            std::snprintf(line2, sizeof(line2), "When the loop comes round");
        }
        else if (state == LooperState::Recording && !grid)
        {
            std::snprintf(line1, sizeof(line1), "Pass 1");
            std::snprintf(line2, sizeof(line2), "%s", looperTime(report.seconds).c_str());
        }
        else if (state == LooperState::Recording || state == LooperState::Overdubbing)
        {
            if (countInMode && grid)
                std::snprintf(line1, sizeof(line1), "Pass %d of %d", report.pass, std::max(loops, report.pass));
            else
                std::snprintf(line1, sizeof(line1), "Pass %d", report.pass);
            place(line2);
        }
        else if (state == LooperState::Playing || state == LooperState::Stopped)
        {
            std::snprintf(line1, sizeof(line1), "%d pass%s", report.lanes, report.lanes == 1 ? "" : "es");
            place(line2);
        }
        else
        {
            std::snprintf(line1, sizeof(line1), "Records what you hear");
            std::snprintf(line2, sizeof(line2), "Plays on across presets");
        }
        const float lineH = between(20.0f, 23.0f), lineSize = between(12.0f, 13.5f);
        const float y1 = y + between(23.0f, 29.0f), y2 = y1 + lineH;
        label(railX, y1, line1, theme::text, lineSize, ALIGN_LEFT | ALIGN_MIDDLE);
        fontSize(lineSize);
        label(railX, y2, fitText(line2, railW).c_str(), theme::textDim, lineSize, ALIGN_LEFT | ALIGN_MIDDLE);

        // at the foot, from the bottom up: Save, Half Speed, Reverse
        const float buttonH = between(30.0f, 38.0f), buttonGap = between(6.0f, 8.0f);
        const Rect saveButton { railX, railBottom - buttonH, railW, buttonH };
        const Rect halfSpeed { railX, saveButton.y - buttonGap - buttonH, railW, buttonH };
        const Rect reverse { railX, halfSpeed.y - buttonGap - buttonH, railW, buttonH };
        drawButton(reverse, "Reverse", looperValue(kLooperParamReverse) >= 0.5f, theme::accent, Hit::Toggle,
                   static_cast<int>(looperParam(kLooperParamReverse)));
        drawButton(halfSpeed, "Half Speed", looperValue(kLooperParamHalf) >= 0.5f, theme::accent, Hit::Toggle,
                   static_cast<int>(looperParam(kLooperParamHalf)));
        // saving the loop to a file, while it plays or is stopped (not while it's being recorded)
        {
            const bool canSave = (state == LooperState::Playing || state == LooperState::Stopped) && !fLooperSavePending;
            globalAlpha(canSave ? 1.0f : 0.35f);
            drawButton(saveButton, "", false, theme::accent, Hit::LooperSave, 0);
            const float mid = saveButton.x + saveButton.w / 2, cy = saveButton.y + saveButton.h / 2;
            drawIcon(Icon::Export, mid - 27.0f, cy, theme::text);
            label(mid - 12.0f, cy, "Save…", theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            globalAlpha(1.0f);
            if (!canSave)
                fHits.pop_back();
        }

        // the count-in: a dot per click, lit as they're counted, a row per bar or two
        if (counting && countIn > 0)
        {
            const int perRow = beats * std::max(1, 8 / beats);
            const int rows = (countIn + perRow - 1) / perRow;
            const float dx = std::min(18.0f, (railW - 10.0f) / std::max(1, perRow - 1));
            const float dy = std::min(16.0f, (reverse.y - 10.0f - (y2 - 2.0f)) / rows);
            for (int k = 0; k < countIn; ++k)
            {
                beginPath();
                circle(railX + 5.0f + (k % perRow) * dx, y2 + 2.0f + (k / perRow) * dy, k % beats == 0 ? 4.5f : 3.5f);
                fillColor(k == report.count - 1 ? theme::accent
                          : k < report.count    ? theme::accent.withAlpha(0.45f)
                                                : theme::hair(0.12f));
                fill();
            }
        }

        const float px = railX + railW + 34.0f;
        const auto hairline = [&](float x0, float y0, float x1, float y1) {
            beginPath();
            moveTo(x0, y0);
            lineTo(x1, y1);
            strokeColor(theme::border);
            strokeWidth(1.0f);
            stroke();
        };
        hairline(railX + railW + 16.5f, railTop, railX + railW + 16.5f, railBottom);

        // --- the settings, in a row at the bottom
        const float ruleY = std::round(panel.y + panel.h - between(88.0f, 106.0f)) + 0.5f;
        hairline(px, ruleY, right, ruleY);
        drawLooperSettings(px, (ruleY + railBottom) / 2 + 4.0f, right, countInMode);

        // --- the timeline
        const float tlTop = panel.y + 46.0f; // room for the bar numbers
        const float tlBottom = ruleY - 22.0f;
        if (tlBottom - tlTop < 40.0f)
            return;
        const Rect tl { px, tlTop, right - px, tlBottom - tlTop };
        fillRect(tl.x, tl.y, tl.w, tl.h, theme::wellFill, 6.0f);

        // bars and beats (or seconds for a free loop)
        if (grid)
        {
            const int total = measures * beats;
            for (int b = 0; b <= total; ++b)
            {
                const float x = tl.x + tl.w * b / total;
                const bool barLine = b % beats == 0;
                if (b > 0 && b < total && (barLine || total <= 64))
                {
                    beginPath();
                    moveTo(x, tl.y + (barLine ? 0.0f : tl.h * 0.3f));
                    lineTo(x, tl.y + tl.h - (barLine ? 0.0f : tl.h * 0.3f));
                    strokeColor(theme::hair(barLine ? 0.2f : 0.07f));
                    stroke();
                }
                if (barLine && b < total && (measures <= 8 || (b / beats) % 2 == 0))
                {
                    std::snprintf(buf, sizeof(buf), "Bar %d", b / beats + 1);
                    label(x + 6.0f, tl.y - 12.0f, buf, theme::textFaint, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                }
            }
        }
        else if (report.seconds > 0.5f && state != LooperState::Recording)
        {
            const float step = report.seconds > 30.0f ? 5.0f : report.seconds > 10.0f ? 2.0f : 1.0f;
            for (float t = step; t < report.seconds; t += step)
            {
                const float x = tl.x + tl.w * t / report.seconds;
                beginPath();
                moveTo(x, tl.y);
                lineTo(x, tl.y + tl.h);
                strokeColor(theme::hair(0.08f));
                stroke();
                label(x + 4.0f, tl.y - 12.0f, looperTime(t).c_str(), theme::textFaint, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            }
        }

        // what's been played round the loop so far, tinted, and the playhead
        const bool moving = state == LooperState::Playing || state == LooperState::Overdubbing
                         || (state == LooperState::Recording && grid) || state == LooperState::Stopped
                         || state == LooperState::DubCountIn;
        // the start marker: where Play starts the loop (a click on the timeline sets it, a right-click puts it back
        // at the start; owner, 2026-11-01). It goes back to the start with the loop.
        const bool hasLoop = state != LooperState::Empty && state != LooperState::CountIn
                          && state != LooperState::Recording;
        if (!hasLoop)
            fLooperStart = 0.0f;
        else
            fHits.push_back({ tl, Hit::LooperSeek, 0 });
        const float headX = tl.x + tl.w * std::clamp(report.position, 0.0f, 1.0f);
        if (moving && state != LooperState::Stopped)
            fillRect(tl.x, tl.y, headX - tl.x, tl.h, stateColor.withAlpha(0.08f), 6.0f);

        // the lanes: a pass each (as many as Count In will record, or as the loop has)
        int lanes = std::max(report.lanes, report.pass);
        if (countInMode && state == LooperState::Recording)
            lanes = std::max(lanes, loops); // the passes the first recording goes on to
        if (state == LooperState::Empty || state == LooperState::CountIn)
            lanes = countInMode ? loops : 1;
        if (state == LooperState::DubCountIn)
            lanes = report.lanes + loops; // the passes the count-in leads to
        lanes = std::clamp(lanes, 1, kLooperWaveLanes);
        const float laneH = (tl.h - 8.0f) / lanes;
        const float colW = tl.w / kLooperWaveColumns;
        for (int lane = 0; lane < lanes; ++lane)
        {
            const float ly = tl.y + 4.0f + lane * laneH;
            const bool live = report.pass == lane + 1;
            if (laneH >= 24.0f)
            {
                std::snprintf(buf, sizeof(buf), "Pass %d", lane + 1);
                label(tl.x + 8.0f, ly + 9.0f, buf, live ? stateColor : theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            }
            const float waveTop = ly + (laneH >= 24.0f ? 16.0f : 2.0f), waveH = laneH - (laneH >= 24.0f ? 20.0f : 4.0f);
            const float mid = waveTop + waveH / 2;
            bool any = false;
            beginPath();
            for (int c = 0; c < kLooperWaveColumns; ++c)
            {
                const uint8_t peak = fLooperWave[lane][c];
                if (peak == 0)
                    continue;
                any = true;
                const float half = std::max(0.5f, waveH / 2 * peak / 255.0f);
                const float x = tl.x + (c + 0.5f) * colW;
                moveTo(x, mid - half);
                lineTo(x, mid + half);
            }
            if (any)
            {
                strokeColor(live ? stateColor : theme::accent.withAlpha(0.85f));
                strokeWidth(std::max(1.0f, colW * 0.55f));
                lineCap(ROUND);
                stroke();
                lineCap(BUTT);
                strokeWidth(1.0f);
            }
            else if (laneH >= 24.0f && ((state == LooperState::DubCountIn && lane >= report.lanes)
                                         || (state == LooperState::CountIn && lane == 0)))
            {
                label(tl.x + 70.0f, mid, "Records after the count-in", theme::textFaint, 12.0f,
                      ALIGN_LEFT | ALIGN_MIDDLE);
            }
            else if (laneH >= 24.0f && state != LooperState::Empty && !(state == LooperState::Recording && lane == 0))
            {
                if (live)
                    std::snprintf(buf, sizeof(buf), "Recording");
                else if (lane < report.lanes)
                    std::snprintf(buf, sizeof(buf), "Silent");
                else
                    std::snprintf(buf, sizeof(buf), "Starts when pass %d comes round", lane);
                label(tl.x + 70.0f, mid, buf, theme::textFaint, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            }

            // delete the pass (owner, 2026-11-01): any pass but one being recorded; the first click asks. Its × shows on
            // the lane under the mouse only (a touchscreen has none, so there on every lane)
            const bool armed = fLooperDeleteArmed == lane;
            const bool pointed = fSettings.touchMode
                                 || (fDialog == Dialog::None && Rect { tl.x, ly, tl.w, laneH }.contains(fMouseX, fMouseY));
            if (hasLoop && lane < report.lanes && !(state == LooperState::Overdubbing && live) && (armed || pointed))
            {
                const float bh = std::min(28.0f, laneH - 4.0f), bw = armed ? 68.0f : bh;
                const Rect del { tl.x + tl.w - bw - 6.0f, ly + std::max(2.0f, (laneH - bh) / 2 - 2.0f), bw, bh };
                const bool hover = del.contains(fMouseX, fMouseY);
                fillRect(del.x, del.y, del.w, del.h, theme::isLight() ? theme::popupFill : Color(0.0f, 0.0f, 0.0f, 0.8f), 4.0f); // over the waveform
                if (armed)
                    fillRect(del.x, del.y, del.w, del.h, theme::bad.withAlpha(0.25f), 4.0f);
                beginPath();
                roundedRect(del.x + 0.5f, del.y + 0.5f, del.w - 1.0f, del.h - 1.0f, 4.0f);
                strokeColor(armed ? theme::bad : hover ? theme::text : theme::border);
                strokeWidth(1.0f);
                stroke();
                if (armed)
                    label(del.x + del.w / 2, del.y + del.h / 2, "Delete?", theme::text, 11.0f,
                          ALIGN_CENTER | ALIGN_MIDDLE);
                else
                {
                    const float c = del.x + del.w / 2, m = del.y + del.h / 2, arm = std::min(4.0f, bh / 4);
                    beginPath();
                    moveTo(c - arm, m - arm);
                    lineTo(c + arm, m + arm);
                    moveTo(c + arm, m - arm);
                    lineTo(c - arm, m + arm);
                    strokeColor(hover ? theme::text : theme::textDim);
                    strokeWidth(1.4f);
                    stroke();
                    strokeWidth(1.0f);
                }
                fHits.push_back({ del, Hit::LooperDeletePass, lane });
            }
        }
        if (fLooperDeleteArmed >= 0
            && std::chrono::steady_clock::now() - fLooperDeleteArmedAt > std::chrono::seconds(4))
            fLooperDeleteArmed = -1;
        // a free recording's length isn't known yet, so its waveform comes when the loop closes
        if (state == LooperState::Recording && !grid)
        {
            std::snprintf(buf, sizeof(buf), "Recording  %s", looperTime(report.seconds).c_str());
            label(tl.x + tl.w / 2, tl.y + tl.h / 2, buf, stateColor, 16.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
        if (state == LooperState::Empty)
        {
            if (countInMode)
                std::snprintf(buf, sizeof(buf),
                              "Press Rec / Dub: %d click%s count%s you in, then it records %d bar%s%s", countIn,
                              countIn == 1 ? "" : "s", countIn == 1 ? "s" : "", measures, measures == 1 ? "" : "s",
                              loops > 1 ? " and overdubs the passes after it" : " and plays it back");
            else
                std::snprintf(buf, sizeof(buf), "Press Rec / Dub to record, and again to close the loop");
            fontSize(13.0f);
            label(tl.x + tl.w / 2, tl.y + tl.h / 2, fitText(buf, tl.w - 24.0f).c_str(), theme::textDim, 13.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
        }
        if (hasLoop)
        {
            // the start marker: a line and a flag on top
            const float mx = tl.x + tl.w * fLooperStart;
            beginPath();
            moveTo(mx, tl.y);
            lineTo(mx, tl.y + tl.h);
            strokeColor(theme::text.withAlpha(fLooperStart > 0.0f ? 0.55f : 0.25f));
            strokeWidth(1.0f);
            stroke();
            beginPath();
            moveTo(mx, tl.y);
            lineTo(mx + 9.0f, tl.y);
            lineTo(mx, tl.y + 9.0f);
            closePath();
            fillColor(theme::text.withAlpha(fLooperStart > 0.0f ? 0.9f : 0.4f));
            fill();
            if (fLooperStart > 0.0f)
                label(mx + 12.0f, tl.y + 6.0f, "Start", theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        if (moving)
        {
            beginPath();
            moveTo(headX, tl.y - 4.0f);
            lineTo(headX, tl.y + tl.h + 4.0f);
            strokeColor(stateColor);
            strokeWidth(2.0f);
            stroke();
            strokeWidth(1.0f);
        }
    }

    // The looper's settings in one row, centred on cy: Count In or Free, the Count In numbers (dim in Free mode), then how
    // the loop plays back, and the button for the rest
    void drawLooperSettings(float x, float cy, float right, bool countInMode)
    {
        const bool compact = right - x < 800.0f;
        const struct {
            int param;
            Field field;
            const char* name;
            const char* widest;
        } numbers[] = { { kLooperParamBpm, kFieldLooperBpm, "Tempo", "200 BPM" },
                        { kLooperParamBeats, kFieldLooperBeats, "Beats", "12" },
                        { kLooperParamMeasures, kFieldLooperBars, "Bars", "16" },
                        { kLooperParamCountIn, kFieldLooperCountIn, "Count-in", "16" },
                        { kLooperParamLoops, kFieldLooperPasses, "Passes", "8" } };
        constexpr int count = static_cast<int>(std::size(numbers));
        const float modeW = compact ? 122.0f : 146.0f, optionsW = 38.0f;
        const float levelW = compact ? 70.0f : 84.0f, feedbackW = compact ? 80.0f : 104.0f;
        float widths[count], total = modeW + 1.0f + levelW + feedbackW + optionsW;
        for (int i = 0; i < count; ++i)
        {
            Rectangle<float> bounds;
            fontSize(11.5f);
            const float nameW = textBounds(0, 0, numbers[i].name, nullptr, bounds);
            fontSize(16.0f);
            widths[i] = std::max(nameW, textBounds(0, 0, numbers[i].widest, nullptr, bounds)) + 2.0f;
            total += widths[i];
        }
        // evenly apart across the row; in a wide window the numbers stay together on the left, the rest on the right
        const float gap = std::clamp((right - x - total) / (count + 4), 4.0f, 48.0f);

        // Count In | Free, one button in two halves
        const Rect mode { x, cy - 17.0f, modeW, 34.0f };
        const float countInW = std::round(modeW * 0.53f);
        surface(mode.x, mode.y, mode.w, mode.h, 6.0f, Surface::Button, false);
        const Rect halves[] = { { mode.x, mode.y, countInW, mode.h },
                                { mode.x + countInW, mode.y, mode.w - countInW, mode.h } };
        for (int i = 0; i < 2; ++i)
        {
            const bool on = countInMode == (i == 0);
            if (on)
                onSurface(halves[i], theme::accent, 6.0f);
            const bool hover = fDialog == Dialog::None && halves[i].contains(fMouseX, fMouseY);
            label(halves[i].x + halves[i].w / 2, cy, i == 0 ? "Count In" : "Free",
                  on ? theme::accent : hover ? theme::text : theme::textDim, compact ? 11.5f : 12.5f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
            fHits.push_back({ halves[i], Hit::SetValue, static_cast<int>(looperParam(kLooperParamMode)) });
            fHits.back().value = static_cast<float>(i);
        }

        float cx = x + modeW + gap;
        globalAlpha(countInMode ? 1.0f : 0.45f);
        for (int i = 0; i < count; ++i)
        {
            drawLooperNumber(cx + widths[i] / 2, cy, widths[i], numbers[i].param, numbers[i].field, numbers[i].name);
            cx += widths[i] + gap;
        }
        globalAlpha(1.0f);

        cx = std::max(cx, right - optionsW - levelW - feedbackW - 3 * gap - 1.0f);
        beginPath();
        moveTo(std::round(cx) + 0.5f, cy - 18.0f);
        lineTo(std::round(cx) + 0.5f, cy + 18.0f);
        strokeColor(theme::border);
        strokeWidth(1.0f);
        stroke();
        cx += 1.0f + gap;
        drawSideKnob(cx, cy, looperParam(kLooperParamLevel), "Level", compact);
        cx += levelW + gap;
        drawSideKnob(cx, cy, looperParam(kLooperParamFeedback), "Feedback", compact);
        fLooperOptions = { right - optionsW, cy - 17.0f, optionsW, 34.0f };
        drawIconButton(fLooperOptions, Icon::Sliders, fDialog == Dialog::Looper, Hit::LooperOptions, 0);
    }

    // The looper settings you set once, in a popup over their button: Click, Latency and Tap
    void drawLooperOptions()
    {
        if (!fLooperPanel)
        {
            fDialog = Dialog::None;
            return;
        }
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        constexpr float w = 344.0f, h = 76.0f;
        const float x = fLooperOptions.x + fLooperOptions.w - w, y = fLooperOptions.y - h - 10.0f;
        surface(x, y, w, h, 8.0f, Surface::Popup);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });
        const float cy = y + h / 2;
        drawSideKnob(x + 18.0f, cy, looperParam(kLooperParamClick), "Click");
        drawSideKnob(x + 138.0f, cy, looperParam(kLooperParamLatency), "Latency");
        drawButton({ x + w - 86.0f, cy - 17.0f, 68.0f, 34.0f }, "Tap", false, theme::accent, Hit::Momentary,
                   static_cast<int>(looperParam(kLooperParamTap)));
    }

    // The guidance under the note
    const char* tunerStatus(bool active, bool inTune) const
    {
        return !active ? "Play a note" : inTune ? "In tune" : fTunerCents < 0 ? "Tune up ↑" : "Tune down ↓";
    }

    // The note's name in `color` with its octave beside it, centred on (cx, noteY); a dash with no note
    void drawTunerNote(float cx, float noteY, float size, bool active, const Color& color)
    {
        const float k = size / 84.0f;
        if (fTunerNote < 0)
        {
            label(cx, noteY, "—", theme::textDim, size, ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        fontSize(size);
        DGL_NAMESPACE::Rectangle<float> bounds;
        const char* name = kNoteNames[((fTunerNote % 12) + 12) % 12];
        textBounds(0, 0, name, nullptr, bounds);
        const float w = bounds.getWidth();
        label(cx, noteY, name, active ? color : theme::textDim, size, ALIGN_CENTER | ALIGN_MIDDLE);
        char octave[16];
        std::snprintf(octave, sizeof(octave), "%d", fTunerNote / 12 - 1);
        label(cx + w / 2 + 4.0f * k, noteY + 22.0f * k, octave, theme::textDim, 26.0f * k,
              ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // Additive blending, for glows: what's drawn adds light to what's under it (the window's alpha stays)
    void beginAdditive() { nvgGlobalCompositeBlendFuncSeparate(getContext(), NVG_ONE, NVG_ONE, NVG_ZERO, NVG_ONE); }
    void endAdditive() { nvgGlobalCompositeOperation(getContext(), NVG_SOURCE_OVER); }

    // The Arc (owner, 2026-12-26: number 1 of twenty mockups, "simple but a little more slick"): the note in the middle
    // under a ±50 cent arc that's finer near its centre (tunerArc()), a needle that floats at the arc, with no pivot,
    // and a trail along the arc from its centre to the needle, as long as you are off. `color` is the needle's, the
    // trail's and the guidance's: the highlight, amber within 10 cents, green in tune; the note stays in the text colour
    // until it's in tune. Before, a plain needle from a pivot at the bottom, the note in a corner (2026-11-02).
    void drawArc(const Rect& r, bool active, bool inTune, const Color& color)
    {
        constexpr float kUp = -static_cast<float>(M_PI) / 2, kSpan = 0.76f;
        constexpr float kWidth = 520.0f, kHeight = 300.0f; // what's drawn, at scale 1
        const float s = std::clamp(std::min(r.w / kWidth, r.h / kHeight), 0.6f, 1.8f);
        const float px = r.x + r.w / 2, top = r.y + (r.h - kHeight * s) / 2;
        const float R = 300.0f * s, py = top + 36.0f * s + R;
        const float ts = std::clamp(s, 0.8f, 1.35f); // small text grows less than the arc
        const auto angle = [&](float cents) { return kUp + tunerArc(cents) * kSpan; };
        const auto along = [&](float a, float radius) {
            return std::pair { px + std::cos(a) * radius, py + std::sin(a) * radius };
        };

        // the scale: a hairline arc, ticks closer in value near the centre, the centre green
        beginPath();
        arc(px, py, R, angle(-50.0f), angle(50.0f), CW);
        strokeColor(theme::hair(0.14f));
        strokeWidth(1.0f);
        stroke();
        for (const int cents : { 0, 2, 4, 6, 8, 10, 15, 20, 25, 30, 40, 50 })
            for (const int side : { -1, 1 })
            {
                if (cents == 0 && side > 0)
                    continue;
                const bool named = cents == 10 || cents == 25 || cents == 50;
                const float a = angle(static_cast<float>(side * cents));
                const auto [x0, y0] = along(a, R + 4.0f * s);
                const auto [x1, y1] = along(a, R + (cents == 0 ? 20.0f : named ? 14.0f : 9.0f) * s);
                beginPath();
                moveTo(x0, y0);
                lineTo(x1, y1);
                strokeColor(cents == 0 ? theme::good.withAlpha(inTune ? 1.0f : 0.65f)
                                       : theme::hair(named ? 0.4f : 0.2f));
                strokeWidth(cents == 0 ? 2.0f : 1.2f);
                stroke();
                if (named)
                {
                    char text[8];
                    std::snprintf(text, sizeof(text), "%s%d", side < 0 ? "−" : "+", cents);
                    const auto [tx, ty] = along(a, R + 29.0f * s);
                    label(tx, ty, text, theme::textDim, 9.0f * ts, ALIGN_CENTER | ALIGN_MIDDLE);
                }
            }

        if (active)
        {
            const float a = angle(fNeedleCents);
            if (std::fabs(a - kUp) > 0.002f)
            {
                beginPath();
                arc(px, py, R - 5.0f * s, std::min(a, kUp), std::max(a, kUp), CW);
                strokeColor(color.withAlpha(0.75f));
                strokeWidth(3.0f * s);
                stroke();
            }

            // the needle's light on the panel (none in Light: light added to a pale panel hardly shows)
            const auto [gx, gy] = along(a, R - 16.0f * s);
            const float reach = theme::isLight() ? 0.0f : 60.0f * s;
            const auto light = [&](float k) { return Color(color.red * k, color.green * k, color.blue * k, 1.0f); };
            save();
            beginAdditive();
            for (const auto [radius, k] : { std::pair { reach, 0.16f }, std::pair { reach * 0.45f, 0.2f } })
            {
                if (radius <= 0.0f)
                    continue;
                beginPath();
                circle(gx, gy, radius);
                fillPaint(radialGradient(gx, gy, 0.0f, radius, light(k), light(0.0f)));
                fill();
            }
            endAdditive();
            restore();

            // the needle: wide at the arc, to a point towards the note
            const float ca = std::cos(a), sa = std::sin(a), half = 3.2f * s;
            const auto [ox, oy] = along(a, R - 2.0f * s);
            const auto [ix, iy] = along(a, R - 68.0f * s);
            beginPath();
            moveTo(ox - sa * half, oy + ca * half);
            lineTo(ox + sa * half, oy - ca * half);
            lineTo(ix, iy);
            closePath();
            fillColor(color);
            fill();
        }

        drawTunerNote(px, top + 166.0f * s, 66.0f * s, active, inTune ? color : theme::text);
        label(px, top + 249.0f * s, tunerStatus(active, inTune), color, 11.5f * ts, ALIGN_CENTER | ALIGN_MIDDLE);
        if (fTunerNote >= 0)
        {
            char info[64];
            std::snprintf(info, sizeof(info), "%s%.1f ¢     %.2f Hz", fTunerCents >= 0 ? "+" : "−", std::fabs(fTunerCents),
                          fTunerDisplay.frequency());
            label(px, top + 249.0f * s + 25.0f * ts, info, theme::textDim, 10.5f * ts, ALIGN_CENTER | ALIGN_MIDDLE);
        }
    }

    void layoutChain()
    {
        ChainLayout& l = fLayout;
        const bool split = fChain.split.has_value();
        l = ChainLayout {};
        l.tile = !split ? kTileSize : fHeight < kShortWindow ? kShortSplitTileSize : kSplitTileSize;
        l.rowY[0] = kChainTop;
        l.rowY[1] = kChainTop + l.tile + kSplitRowGap;
        l.height = split ? 2 * l.tile + kSplitRowGap : l.tile;
        l.tiles.resize(fChain.blocks.size());

        const float step = l.tile + kTileGap;
        float x = 16.0f - fScrollX;

        // Lays out one section's tiles on a row from `x`, with a drop point before each and one at the end
        auto section = [&](Section s, int row, float x0) {
            const std::vector<int> indices = fChain.sectionIndices(s);
            float sx = x0;
            for (int k = 0; k < static_cast<int>(indices.size()); ++k)
            {
                l.drops.push_back({ s, k, sx, row });
                l.tiles[indices[k]] = { sx, l.rowY[row], l.tile, l.tile };
                l.wires[row].push_back(l.tiles[indices[k]]);
                sx += step;
            }
            l.drops.push_back({ s, static_cast<int>(indices.size()), sx, row });
            return sx;
        };
        auto addTile = [&](Section s, int row, float ax) {
            l.add[static_cast<int>(s)] = { ax, l.rowY[row], l.tile, l.tile };
            l.wires[row].push_back(l.add[static_cast<int>(s)]);
        };

        x = section(Section::Pre, 0, x);
        if (!split)
        {
            addTile(Section::Pre, 0, x);
            return;
        }

        l.forkX = x + kForkWidth / 2 - kTileGap / 2;
        const Rect fork { l.forkX, l.rowY[0], 0.0f, l.tile };
        l.wires[0].push_back(fork);
        l.wires[1].push_back({ l.forkX, l.rowY[1], 0.0f, l.tile });
        x += kForkWidth;

        const float endA = section(Section::A, 0, x);
        const float endB = section(Section::B, 1, x);
        addTile(Section::A, 0, endA);
        addTile(Section::B, 1, endB);
        x = std::max(endA, endB) + step;

        l.merge = { x, l.rowY[0], kMergeWidth, l.height };
        l.wires[0].push_back({ x, l.rowY[0], kMergeWidth, l.tile });
        l.wires[1].push_back({ x, l.rowY[1], kMergeWidth, l.tile });
        x += kMergeWidth + kTileGap;

        x = section(Section::Post, 0, x);
        addTile(Section::Post, 0, x);
    }

    void drawWire(float x0, float x1, float y)
    {
        if (x1 - x0 < 4.0f)
            return;
        beginPath();
        moveTo(x0 + 3.0f, y);
        lineTo(x1 - 3.0f, y);
        strokeColor(theme::border);
        strokeWidth(2.0f);
        stroke();
    }

    void drawChain()
    {
        layoutChain();
        // how far the chain can scroll: its right end (16 px margin) to the window's edge
        fMaxScrollX = std::max(0.0f, chainRight() + fScrollX + 16.0f - fWidth);
        if (fScrollX > fMaxScrollX)
        {
            fScrollX = fMaxScrollX;
            layoutChain();
        }
        const ChainLayout& l = fLayout;
        const int count = static_cast<int>(fChain.blocks.size());

        scissor(0, kTopBarHeight, fWidth, l.height + 48.0f);

        // signal-flow lines between neighbours on each row, and the fork down to branch B
        for (int row = 0; row < 2; ++row)
        {
            for (size_t i = 1; i < l.wires[row].size(); ++i)
                drawWire(l.wires[row][i - 1].x + l.wires[row][i - 1].w, l.wires[row][i].x,
                         l.rowY[row] + l.tile / 2);
        }
        if (fChain.split)
        {
            beginPath();
            moveTo(l.forkX, l.rowY[0] + l.tile / 2);
            lineTo(l.forkX, l.rowY[1] + l.tile / 2);
            strokeColor(theme::border);
            strokeWidth(2.0f);
            stroke();
            beginPath();
            circle(l.forkX, l.rowY[0] + l.tile / 2, 4.0f);
            fillColor(theme::accent);
            fill();
            drawMergeTile();
        }

        for (int i = 0; i < count; ++i)
        {
            if (fDraggingTile && i == fPressTile)
                continue; // drawn last, under the mouse
            drawTile(i, l.tiles[i].x, l.tiles[i].y, l.tile);
        }
        for (int s = 0; s < 4; ++s)
        {
            if (l.add[s].w > 0.0f)
                drawAddTile(l.add[s], static_cast<Section>(s));
        }
        if (!fDraggingTile)
            drawGaps();

        if (fDraggingTile && fPressTile >= 0 && fPressTile < count)
        {
            if (const DropPoint* drop = dropPointAt(fMouseX, fMouseY))
            {
                const float dx = drop->x - kTileGap / 2;
                fillRect(dx - 1.5f, l.rowY[drop->row] - 4.0f, 3.0f, l.tile + 8.0f, theme::accent, 1.5f);
            }
            drawTile(fPressTile, fMouseX - l.tile / 2, fMouseY - l.tile / 2, l.tile);
        }
        resetScissor();
        drawChainScrollBar();

        if (count == 0 && !fChain.split)
            label(l.add[0].x + l.add[0].w + 24.0f, l.rowY[0] + kTileSize / 2, "Click + to add a block",
                  theme::textDim, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        bool anyRunning = false;
        for (const BlockState& block : fChain.blocks)
            anyRunning |= slotRunning(block.slot);
        if (count > 0 && !anyRunning && statusSettled())
            label(16.0f, kChainTop + l.height + 14.0f,
                  audioRunning() ? "The audio engine hasn't started this chain. Remove Lunar Rig in your host and add "
                                   "it again."
                                 : "Lunar Rig isn't processing audio. Check that it's switched on in your host and that "
                                   "the host's audio is running.",
                  theme::bad, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    void drawAddTile(const Rect& r, Section section)
    {
        beginPath();
        roundedRect(r.x, r.y, r.w, r.h, 10.0f);
        strokeColor(theme::border);
        strokeWidth(2.0f);
        stroke();
        label(r.x + r.w / 2, r.y + r.h / 2 - 2, "+", theme::textDim, r.w * 0.37f, ALIGN_CENTER | ALIGN_MIDDLE);
        if (fChain.blocks.size() < static_cast<size_t>(kMaxBlocks))
            fHits.push_back({ r, Hit::AddBlock, static_cast<int>(section) });
    }

    // Small buttons on the signal line between blocks, shown while the mouse is over the gap: insert a block there
    // and, while there's no split, split the chain there (the upper half of the gap inserts, the lower half splits)
    void drawGaps()
    {
        const ChainLayout& l = fLayout;
        const bool canInsert = fChain.blocks.size() < static_cast<size_t>(kMaxBlocks);
        const bool canSplit = !fChain.split;
        for (size_t k = 0; k < l.drops.size(); ++k)
        {
            const DropPoint& drop = l.drops[k];
            const float cx = drop.x - kTileGap / 2;
            const float top = l.rowY[drop.row];
            const float cy = top + l.tile / 2;
            // just the gap, so a click near the edge of a tile still selects the tile
            const Rect zone { cx - kTileGap / 2, top, kTileGap, l.tile };
            const Rect insertZone = canSplit ? Rect { zone.x, zone.y, zone.w, zone.h / 2 } : zone;
            const Rect splitZone { zone.x, cy, zone.w, zone.h / 2 };
            if (canInsert)
                fHits.push_back({ insertZone, Hit::Insert, static_cast<int>(k) });
            if (canSplit)
                fHits.push_back({ splitZone, Hit::Split, drop.position });
            if (!zone.contains(fMouseX, fMouseY) || fDialog != Dialog::None)
                continue;
            if (canInsert)
            {
                const float y = canSplit ? cy - 13.0f : cy;
                drawInsertButton(cx, y, insertZone.contains(fMouseX, fMouseY));
            }
            if (canSplit)
            {
                const float y = canInsert ? cy + 13.0f : cy;
                drawSplitGapButton(cx, y, splitZone.contains(fMouseX, fMouseY));
            }
        }
    }

    // The gap buttons, which the tour shows too: a plus, and a fork, one line in and two out
    void drawInsertButton(float cx, float cy, bool hover)
    {
        gapButton(cx, cy, hover);
        beginPath();
        moveTo(cx - 4.5f, cy);
        lineTo(cx + 4.5f, cy);
        moveTo(cx, cy - 4.5f);
        lineTo(cx, cy + 4.5f);
        strokeColor(theme::accent);
        strokeWidth(1.2f);
        lineCap(ROUND);
        stroke();
        lineCap(BUTT);
    }

    void drawSplitGapButton(float cx, float cy, bool hover)
    {
        gapButton(cx, cy, hover);
        beginPath();
        moveTo(cx - 5.0f, cy);
        lineTo(cx - 1.0f, cy);
        lineTo(cx + 4.5f, cy - 4.0f);
        moveTo(cx - 1.0f, cy);
        lineTo(cx + 4.5f, cy + 4.0f);
        strokeColor(theme::accent);
        strokeWidth(1.2f);
        lineCap(ROUND);
        lineJoin(ROUND);
        stroke();
        lineCap(BUTT);
        lineJoin(MITER);
    }

    // The round button behind a gap icon; the one under the mouse gets a heavier ring
    void gapButton(float cx, float cy, bool hover)
    {
        beginPath();
        circle(cx, cy, 10.0f);
        fillColor(theme::base == ink::Base::Darker ? theme::background : theme::popupFill.withAlpha(1.0f));
        fill();
        strokeColor(theme::accent);
        strokeWidth(hover ? 2.0f : 1.0f);
        stroke();
    }

    // The right end of the chain's last tile, + box or merge, as laid out (scrolled)
    float chainRight() const
    {
        const ChainLayout& l = fLayout;
        float right = 0.0f;
        for (const Rect& r : l.tiles)
            right = std::max(right, r.x + r.w);
        for (const Rect& r : l.add)
            if (r.w > 0.0f)
                right = std::max(right, r.x + r.w);
        if (fChain.split)
            right = std::max(right, l.merge.x + l.merge.w);
        return right;
    }

    void setScrollX(float x)
    {
        fScrollX = std::clamp(x, 0.0f, fMaxScrollX);
        repaint();
    }

    float scrollThumbX() const
    {
        return fScrollTrack.x + (fScrollTrack.w - fScrollThumbW) * (fMaxScrollX > 0.0f ? fScrollX / fMaxScrollX : 0.0f);
    }

    // A thin scroll bar under the chain, when it's wider than the window
    void drawChainScrollBar()
    {
        if (fMaxScrollX <= 0.0f)
        {
            fScrollTrack = Rect {};
            return;
        }
        fScrollTrack = { 16.0f, kChainTop + fLayout.height + 9.0f, fWidth - 32.0f, 5.0f };
        fScrollThumbW = std::max(40.0f, fScrollTrack.w * fWidth / (fWidth + fMaxScrollX));
        const Rect grab { fScrollTrack.x, fScrollTrack.y - 5.0f, fScrollTrack.w, fScrollTrack.h + 10.0f };
        const bool hot = fScrollDragging || fPanning || grab.contains(fMouseX, fMouseY);
        fillRect(fScrollTrack.x, fScrollTrack.y, fScrollTrack.w, fScrollTrack.h, theme::inset, 2.5f);
        fillRect(scrollThumbX(), fScrollTrack.y, fScrollThumbW, fScrollTrack.h, hot ? theme::accent : theme::border,
                 2.5f);
        fHits.push_back({ grab, Hit::ChainScroll, 0 });
    }

    float listThumbY() const
    {
        return fListTrack.y + (fListTrack.h - fListThumbH) * (fListMaxScroll > 0.0f ? fListScroll / fListMaxScroll : 0.0f);
    }

    // The scroll bar of a dialog's list (fListScroll), in the kListBarWidth strip at x, when the content is taller than
    // the list: drag it, or click beside the thumb to jump there, for those without a scroll wheel
    void drawListScrollBar(float x, float y, float h, float contentH)
    {
        fListMaxScroll = std::max(0.0f, contentH - h);
        if (fListMaxScroll <= 0.0f || h <= 0.0f)
        {
            fListTrack = Rect {};
            return;
        }
        fListTrack = { x + (kListBarWidth - 6.0f) / 2, y, 6.0f, h };
        fListThumbH = std::min(h, std::max(30.0f, h * h / contentH));
        const Rect grab { x, y, kListBarWidth, h };
        const bool hot = fListScrollDragging || grab.contains(fMouseX, fMouseY);
        fillRect(fListTrack.x, fListTrack.y, fListTrack.w, fListTrack.h, theme::inset, 3.0f);
        beginPath();
        roundedRect(fListTrack.x + 0.5f, fListTrack.y + 0.5f, fListTrack.w - 1.0f, fListTrack.h - 1.0f, 3.0f);
        strokeColor(theme::border);
        strokeWidth(1.0f);
        stroke();
        fillRect(fListTrack.x, listThumbY(), fListTrack.w, fListThumbH, hot ? theme::accent : theme::textDim.withAlpha(0.5f),
                 3.0f);
        fHits.push_back({ grab, Hit::ListScroll, 0 });
    }

    // ---- The split branches' phase check (owner, 2026-10-31)
    // What it depends on: the NAM and IR blocks in each branch (file, settings, bypass) and Align; "" without a split
    // or without such a block in both branches
    std::string phaseKey() const
    {
        if (!fChain.split)
            return {};
        std::string key;
        int counts[2] = {};
        for (int side = 0; side < 2; ++side)
        {
            key += side == 0 ? "A:" : "|B:";
            for (const int index : fChain.sectionIndices(side == 0 ? Section::A : Section::B))
            {
                const BlockState& block = fChain.blocks[static_cast<size_t>(index)];
                const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
                if (!phaseRelevant(type) || fParams[slotBypassParam(block.slot)] >= 0.5f)
                    continue;
                ++counts[side];
                key += block.typeId + dumpJson(block.config);
                for (int p = 0; p < type->numParams; ++p)
                    key += std::to_string(std::lround(fParams[slotParam(block.slot, p)] * 1000.0f)) + ",";
            }
        }
        if (counts[0] == 0 || counts[1] == 0)
            return {};
        return key + "|align:" + std::to_string(std::lround(fParams[kParamMergeAlign] * 100.0f));
    }

    std::vector<PhaseBlock> phaseBranch(Section section) const
    {
        std::vector<PhaseBlock> branch;
        for (const int index : fChain.sectionIndices(section))
        {
            const BlockState& block = fChain.blocks[static_cast<size_t>(index)];
            const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
            if (!phaseRelevant(type) || fParams[slotBypassParam(block.slot)] >= 0.5f)
                continue;
            PhaseBlock b;
            b.type = type;
            b.config = block.config;
            for (int p = 0; p < type->numParams; ++p)
                b.params[static_cast<size_t>(p)] = fParams[slotParam(block.slot, p)];
            branch.push_back(std::move(b));
        }
        return branch;
    }

    // Starts a check once what it depends on has stayed the same for a moment (not on every step of a knob drag),
    // and takes in finished ones. Cheap when nothing changed: one string built and compared per idle tick.
    void pollPhaseCheck()
    {
        PhaseResult result;
        std::string key;
        if (fPhaseWorker.take(result, key) && key == fPhaseWanted)
        {
            fPhase = result;
            fPhaseKey = key;
            repaint();
        }
        const std::string wanted = phaseKey();
        const auto now = std::chrono::steady_clock::now();
        if (wanted != fPhaseWanted)
        {
            fPhaseWanted = wanted;
            fPhaseChangedAt = now;
            fPhaseStarted.clear();
            fPhaseWorker.cancel();
            repaint();
        }
        if (!fPhaseWanted.empty() && fPhaseWanted != fPhaseKey && fPhaseWanted != fPhaseStarted
            && now - fPhaseChangedAt > std::chrono::milliseconds(600)
            && fPhaseWorker.start(phaseBranch(Section::A), phaseBranch(Section::B), fParams[kParamMergeAlign],
                                  fPhaseWanted))
            fPhaseStarted = fPhaseWanted;
    }

    // What the merge's Invert switches do to the branches' polarity: Opposite when the merged sound cancels its low end
    // (the branches flipped against each other and no switch fixing it, or a switch flipping branches that were fine)
    Polarity mergedPolarity() const
    {
        if (fPhaseKey.empty() || fPhaseKey != fPhaseWanted || fPhase.polarity == Polarity::Unknown)
            return Polarity::Unknown;
        const bool flipped = (fParams[kParamMergeInvertA] >= 0.5f) != (fParams[kParamMergeInvertB] >= 0.5f);
        const bool opposite = fPhase.polarity == Polarity::Opposite;
        return opposite != flipped ? Polarity::Opposite : Polarity::Same;
    }

    // The fix the warning offers: the Invert switch to flip (one that's on, if one is; else Invert B)
    uint32_t phaseFixParam() const
    {
        if (fParams[kParamMergeInvertB] >= 0.5f)
            return kParamMergeInvertB;
        if (fParams[kParamMergeInvertA] >= 0.5f)
            return kParamMergeInvertA;
        return kParamMergeInvertB;
    }

    void drawMergeTile()
    {
        const Rect& r = fLayout.merge;
        const bool hover = r.contains(fMouseX, fMouseY);
        surface(r.x, r.y, r.w, r.h, 10.0f, Surface::Tile, hover);
        if (fMergeSelected)
        {
            beginPath();
            roundedRect(r.x, r.y, r.w, r.h, 10.0f);
            strokeColor(theme::accent);
            strokeWidth(2.0f);
            stroke();
        }
        const float rowA = fLayout.rowY[0] + fLayout.tile / 2;
        const float rowB = fLayout.rowY[1] + fLayout.tile / 2;
        label(r.x + r.w / 2, rowA, "A", theme::text, 15.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(r.x + r.w / 2, rowB, "B", theme::text, 15.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(r.x + r.w / 2, (rowA + rowB) / 2, "MERGE", theme::textDim, 10.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ r, Hit::Merge, 0 });
        if (mergedPolarity() == Polarity::Opposite)
            drawWarningSign(r.x + 13.0f, r.y + 13.0f, 7.0f); // out of phase: the merge panel says more

        const Rect remove { r.x + r.w - 22, r.y + 4, 18, 18 };
        label(remove.x + 9, remove.y + 9, "×", theme::textDim, 18.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ remove, Hit::MergeRemove, 0 });
    }

    // Draws block `i` as a `size` square at (x, y). The tile is designed at kTileSize and scaled.
    void drawTile(int i, float x, float y, float size)
    {
        const float k = size / kTileSize;
        auto hitRect = [&](float rx, float ry, float rw, float rh) {
            return Rect { x + rx * k, y + ry * k, rw * k, rh * k };
        };

        const BlockState& block = fChain.blocks[i];
        const std::string path = block.config.value("path", std::string());
        const bool missing = !path.empty() && !fileExists(path);
        const bool bypassed = fParams[slotBypassParam(block.slot)] >= 0.5f;
        const bool notRunning = !missing && statusSettled() && !slotRunning(block.slot);
        const bool hover = Rect { x, y, size, size }.contains(fMouseX, fMouseY);

        save();
        translate(x, y);
        this->scale(k, k);

        surface(0, 0, kTileSize, kTileSize, 10.0f, Surface::Tile, hover);
        if (i == fSelected && !fMergeSelected)
        {
            beginPath();
            roundedRect(0, 0, kTileSize, kTileSize, 10.0f);
            strokeColor(theme::accent);
            strokeWidth(2.0f / k);
            stroke();
        }

        // thumbnail (placeholder art until real images)
        const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
        globalAlpha(bypassed || missing || notRunning ? 0.35f : 1.0f);
        const Led led = bypassed || missing || notRunning ? Led::Off : Led::On;
        if (NanoImage* img = blockImage(block, true))
            drawBlockImage(*img, type, static_cast<int>(block.slot), 16, 24, kTileSize - 32, 58, 4.0f, false, led, i,
                           imageTitle(block));
        else
            drawBlockArt(type, 16, 24, kTileSize - 32, 58, false, fileLookKey(block), led);
        const std::optional<t3k::BlockOrigin> origin = t3kOrigin(block);
        if (origin)
            drawT3kBadge(kTileSize - 18.0f, 24.0f + 58.0f, 9.0f);
        std::string name = missing ? "Missing file"
                         : notRunning ? "Not running"
                         : path.empty() ? (type ? type->displayName : block.typeId)
                         : blockFileName(block);
        fontSize(12.0f);
        name = fitText(name, kTileSize - 12.0f);
        label(kTileSize / 2, 92, name.c_str(), missing || notRunning ? theme::bad : theme::text, 12.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        globalAlpha(1.0f);

        // under the name: the category, or for a NAM model what it captures and its architecture; in amber with a
        // warning sign when it doesn't fit the cabs after it
        const CabProblem cab = cabProblem(i);
        std::string kind = type ? categoryName(type->category) : "";
        if (type == &kNamBlockDescriptor)
        {
            const NamFileInfo& nam = namFileInfo(block);
            if (const std::string text = namTypeText(nam.gearType, path, nam.arch, " · "); !text.empty())
                kind = text;
        }
        if (origin)
            kind = t3k::gearLabel(origin->gear) + " · " + origin->creatorShown();
        fontSize(9.0f);
        kind = fitText(kind, kTileSize - 12.0f);
        label(kTileSize / 2, 109, kind.c_str(), cab != CabProblem::None ? theme::warn : theme::textFaint, 9.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
        if (cab != CabProblem::None)
            drawWarningSign(kTileSize - 36, 14, 7.0f);
        // a model Normalize can't level: a "dB" badge left of the remove button (and of the cab warning)
        const bool noLoudness = !missing && lacksLoudness(block);
        const float loudnessX = cab != CabProblem::None ? kTileSize - 60.0f : kTileSize - 38.0f;
        if (noLoudness)
            drawNoLoudnessBadge(loudnessX, 14.0f);

        // bypass (top left) and remove (top right)
        const bool powerHover = hitRect(4, 3, 24, 24).contains(fMouseX, fMouseY);
        drawPowerButton(16, 15, 9.0f, !bypassed, powerHover);
        label(kTileSize - 15, 13, "×", theme::textDim, 18.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        restore();

        fHits.push_back({ { x, y, size, size }, Hit::Tile, i });
        fHits.push_back({ hitRect(4, 3, 24, 24), Hit::TileBypass, i });
        fHits.push_back({ hitRect(kTileSize - 24, 4, 18, 18), Hit::TileRemove, i });
        if (cab != CabProblem::None)
            fHits.push_back({ hitRect(kTileSize - 46, 4, 20, 20), Hit::CabWarning, i });
        if (noLoudness)
            fHits.push_back({ hitRect(loudnessX - 11, 4, 22, 20), Hit::NoLoudness, i });
    }

    // A block's power button: a round black button with a hairline bezel and the power symbol, white with a soft glow
    // while the block is on, dim grey while it's bypassed
    void drawPowerButton(float cx, float cy, float r, bool on, bool hover)
    {
        const auto symbol = [&](const Color& color, float ring, float width) {
            const float gap = static_cast<float>(M_PI) * 0.30f; // half the ring's opening, at the top
            beginPath();
            arc(cx, cy, ring, -static_cast<float>(M_PI) / 2 + gap, 3 * static_cast<float>(M_PI) / 2 - gap, CW);
            moveTo(cx, cy - ring * 1.25f);
            lineTo(cx, cy - ring * 0.15f);
            lineCap(ROUND);
            strokeColor(color);
            strokeWidth(width);
            stroke();
            lineCap(BUTT);
        };
        // on tinted and pale glass just the symbol (owner's picks, 2026-12-28), in a faint disc under the mouse
        if (theme::base != ink::Base::Darker)
        {
            if (hover)
            {
                beginPath();
                circle(cx, cy, r * 1.15f);
                fillColor(theme::tileHover);
                fill();
            }
            return symbol(!on ? theme::textDim : theme::isLight() ? theme::accent : Color(1.0f, 1.0f, 1.0f), r * 0.62f, 1.6f);
        }

        // a faint lift off the tile, and the button's face, lit a little from above
        beginPath();
        circle(cx, cy + r * 0.08f, r * 1.25f);
        fillPaint(radialGradient(cx, cy + r * 0.08f, r * 0.9f, r * 1.25f, Color(0.0f, 0.0f, 0.0f, 0.7f),
                                 Color(0.0f, 0.0f, 0.0f, 0.0f)));
        fill();
        beginPath();
        circle(cx, cy, r);
        fillPaint(linearGradient(cx, cy - r, cx, cy + r, Color(0x1c, 0x1c, 0x20), Color(0x06, 0x06, 0x07)));
        fill();
        strokeColor(Color(255, 255, 255, hover ? 0.35f : on ? 0.22f : 0.12f));
        strokeWidth(1.0f);
        stroke();

        const Color ink = on ? Color(1.0f, 1.0f, 1.0f) : Color(0x6a, 0x6a, 0x72);
        const float ir = r * 0.48f; // the symbol's ring
        if (on)
        {
            beginPath();
            circle(cx, cy, r * 0.95f);
            fillPaint(radialGradient(cx, cy, ir * 0.4f, r * 0.95f, Color(1.0f, 1.0f, 1.0f, 0.16f),
                                     Color(1.0f, 1.0f, 1.0f, 0.0f)));
            fill();
            symbol(Color(1.0f, 1.0f, 1.0f, 0.25f), ir, 3.2f); // glow
        }
        symbol(ink, ir, 1.5f);
    }

    void drawSelectedPanel()
    {
        const float top = kChainTop + fLayout.height + 28.0f;
        const float left = 16.0f;
        const float width = fWidth - 32.0f;
        const float height = fHeight - kBottomBarHeight - top - 16.0f;
        if (height < 60.0f)
            return;
        surface(left, top, width, height, 10.0f, Surface::Panel);

        if (fMergeSelected && fChain.split)
        {
            drawMergePanel(top);
            return;
        }

        if (fSelected < 0 || fSelected >= static_cast<int>(fChain.blocks.size()))
        {
            label(fWidth / 2, top + height / 2, "Select a block to edit it", theme::textDim, 14.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }

        const BlockState& block = fChain.blocks[fSelected];
        const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
        if (!type)
            return;

        // The controls: one cell each, plus block-specific extras
        enum class Cell { Param, A2Size, Lookahead, Tracking, Meter };
        struct Control {
            Cell cell;
            int param;
        };
        std::vector<Control> controls;
        if (type == &kNamBlockDescriptor)
        {
            // the order the owner asked for; the slots keep theirs, since they're host parameters
            for (const int p : { kNamParamInput, kNamParamBass, kNamParamMiddle, kNamParamTreble, kNamParamOutput,
                                 kNamParamNormalize })
                controls.push_back({ Cell::Param, p });
            controls.push_back({ Cell::A2Size, 0 });
        }
        else if (type == &kDroneBlockDescriptor)
        {
            // Root first: it's what the drone is; the slots keep their order
            controls.push_back({ Cell::Param, kDroneParamRoot });
            for (int p = 0; p < kDroneParamRoot; ++p)
                controls.push_back({ Cell::Param, p });
        }
        else if (type == &kTrumpetBlockDescriptor || type == &kXylophoneBlockDescriptor || type == &kOrganBlockDescriptor)
        {
            // Type first, as on the other instruments: it came later than their first slots, which keep their order
            const int first = type == &kTrumpetBlockDescriptor ? static_cast<int>(kTrumpetParamType)
                            : type == &kXylophoneBlockDescriptor ? static_cast<int>(kXyloParamType)
                                                                 : static_cast<int>(kOrganParamType);
            controls.push_back({ Cell::Param, first });
            for (int p = 0; p < type->numParams; ++p)
                if (p != first)
                    controls.push_back({ Cell::Param, p });
        }
        else if (type == &kLaserWhammyBlockDescriptor)
        {
            // only what does something with this Mode and Source (all sixteen are a lot), what a move is made of together
            const int mode = laserChoice(block.slot, kLaserWhammyParamMode), source = laserChoice(block.slot, kLaserWhammyParamSource);
            for (const int p : { kLaserWhammyParamMode, kLaserWhammyParamSource, kLaserWhammyParamPosition, kLaserWhammyParamSensitivity,
                                 kLaserWhammyParamAttack, kLaserWhammyParamDecay, kLaserWhammyParamWait, kLaserWhammyParamTime,
                                 kLaserWhammyParamRate, kLaserWhammyParamSync, kLaserWhammyParamShape, kLaserWhammyParamDepth,
                                 kLaserWhammyParamRandom, kLaserWhammyParamDirection, kLaserWhammyParamMix, kLaserWhammyParamLevel })
                if (laserUses(p, mode, source))
                    controls.push_back({ Cell::Param, p });
        }
        else if (type == &kChipSynthBlockDescriptor)
        {
            // what it plays, what moves, then what's done to it; the slots keep their order. What does nothing with this Wave
            // or Arp isn't there
            const auto choice = [&](int p) { return static_cast<int>(type->params[p].toValue(fParams[slotParam(block.slot, p)])); };
            for (const int p : { kChipParamWave, kChipParamDuty, kChipParamSecond, kChipParamEnvelope, kChipParamOctave, kChipParamArp,
                                 kChipParamArpRate, kChipParamSlide, kChipParamVibrato, kChipParamNoise, kChipParamCrush, kChipParamEcho,
                                 kChipParamQuantize, kChipParamMix, kChipParamPickFilter, kChipParamTrack })
                if (chipUses(p, choice(kChipParamWave), choice(kChipParamArp)))
                    controls.push_back({ Cell::Param, p });
        }
        else if (type == &kBassBlockDescriptor)
        {
            // only what does something with this Type: a string has no Glide, and only the wobbling ones a Rate
            const int which = static_cast<int>(type->params[kBassParamType].toValue(fParams[slotParam(block.slot, kBassParamType)]));
            for (int p = 0; p < type->numParams; ++p)
                if (bassUses(p, which))
                    controls.push_back({ Cell::Param, p });
        }
        else if (type == &kLooperBlockDescriptor)
        {
            // Tap sits next to BPM, which it sets (owner, 2026-10-31); the slots keep their order
            for (int p = 0; p < type->numParams; ++p)
            {
                if (p == kLooperParamTap)
                    continue;
                controls.push_back({ Cell::Param, p });
                if (p == kLooperParamBpm)
                    controls.push_back({ Cell::Param, kLooperParamTap });
            }
        }
        else
        {
            for (int p = 0; p < type->numParams; ++p)
                if (!type->params[p].retired)
                    controls.push_back({ Cell::Param, p });
        }
        if (type->poly)
            controls.push_back({ Cell::Tracking, 0 });
        if (type->lookahead)
            controls.push_back({ Cell::Lookahead, 0 });
        if (type->meterName)
            controls.push_back({ Cell::Meter, 0 });
        const int count = static_cast<int>(controls.size());

        // Layout: the block image on the left, the controls right-justified in rows. The image should fill the
        // panel's height, so use fewer columns (more rows) while one row would leave it too narrow for that and
        // there's height for the rows; in a small window, shrink the image, then narrow the cells. Where two rows
        // still don't fit (a split's shorter panel), or the cells and the image don't fit side by side, the controls
        // are drawn a little smaller, down to kMinControlScale (owner, 2026-12-11: every control and the image).
        constexpr float kHeaderHeight = 64.0f, kImagePad = 8.0f, kMinCellWidth = 76.0f;
        NanoImage* const img = blockImage(block);
        float aspect = 1.0f; // the image's width / height (the drawn art is square)
        float wideAspect = 1.0f;
        if (img && img->getSize().getHeight() > 0)
        {
            wideAspect = static_cast<float>(img->getSize().getWidth()) / img->getSize().getHeight();
            aspect = std::clamp(wideAspect, 0.4f, 2.0f);
        }
        // a rack unit (owner, 2026-12-11: the 15-band EQ), far wider than high: the image across the panel under the
        // header and the controls in a row below it (two if one won't fit), rather than a sliver beside them
        const bool banner = wideAspect > 3.0f;
        const float imageMaxH = height - 2 * kPanelMargin;
        const float imageMaxW = (imageMaxH - 2 * kImagePad) * aspect + 2 * kImagePad;
        float rowsSpace = height - kHeaderHeight - kPanelMargin;
        float gridOriginY = top + kHeaderHeight;
        float controlScale = 1.0f;
        // two rows fit in less height with the rows a little tighter (a split's shorter panel: owner, 2026-10-31),
        // and in less still with the controls smaller, closer under the header and the panel's bottom edge
        int rowsAvailable = std::max(1, static_cast<int>(rowsSpace / kCellHeight));
        constexpr float kTightHeader = 58.0f, kTightBottom = 6.0f;
        const float tightSpace = height - kTightHeader - kTightBottom;
        if (rowsAvailable < 2 && rowsSpace >= 2 * kCompactCellHeight)
            rowsAvailable = 2;
        else if (rowsAvailable < 2 && count > 1 && tightSpace >= 2 * kCompactCellHeight * kMinControlScale)
        {
            rowsAvailable = 2;
            rowsSpace = tightSpace;
            gridOriginY = top + kTightHeader;
            controlScale = std::min(1.0f, rowsSpace / (2 * kCompactCellHeight));
        }
        const int minColumns = (count + rowsAvailable - 1) / rowsAvailable;
        const float freeWidth = width - 3 * kPanelMargin;
        int columns = std::max(count, 1);
        while (columns > minColumns && freeWidth - columns * kCellWidth * controlScale < imageMaxW)
            --columns;
        int rows = (count + columns - 1) / columns;
        const float imageWanted = std::min(imageMaxW, 140.0f);
        // the cells narrower, then smaller, so they fit beside the image
        if (columns * kMinCellWidth * controlScale > freeWidth - imageWanted)
            controlScale = std::max(kMinControlScale,
                                    std::min(controlScale, (freeWidth - imageWanted) / (columns * kMinCellWidth)));
        float cellWidth = kCellWidth * controlScale;
        if (freeWidth - columns * cellWidth < imageWanted)
            cellWidth = std::max(kMinCellWidth * controlScale, (freeWidth - imageWanted) / columns);
        float imageW = std::clamp(freeWidth - columns * cellWidth, 0.0f, imageMaxW);
        float imageH = imageW >= imageMaxW ? imageMaxH
                                           : std::max(0.0f, (imageW - 2 * kImagePad) / aspect + 2 * kImagePad);

        // Image area: the block's image, or the drawn art; centred in the panel's height when it can't fill it
        float imageX = left + kPanelMargin, imageY = top + (height - imageH) / 2;
        if (banner)
        {
            const float gridAvail = width - 2 * kPanelMargin;
            rows = count * kMinCellWidth * kMinControlScale <= gridAvail ? 1 : 2;
            columns = (count + rows - 1) / rows;
            controlScale = std::clamp(gridAvail / (columns * kMinCellWidth), kMinControlScale, 1.0f);
            cellWidth = std::min(kCellWidth * controlScale, gridAvail / columns);
            rowsSpace = rows * kCompactCellHeight * controlScale;
            gridOriginY = top + height - kTightBottom - rowsSpace;
            imageX = left + kPanelMargin;
            imageY = top + kHeaderHeight;
            imageW = gridAvail;
            imageH = std::max(0.0f, gridOriginY - imageY - 4.0f);
        }
        const bool showImage = imageW >= 60.0f && imageH >= 60.0f;
        if (showImage)
        {
            surface(imageX, imageY, imageW, imageH, 8.0f, Surface::Inset);
            const bool bypassed = fParams[slotBypassParam(block.slot)] >= 0.5f;
            // right-click the image to pick another (the Image… button's dialog); under the image's footswitch and
            // knobs, which drawBlockImage() adds
            fHits.push_back({ { imageX, imageY, imageW, imageH }, Hit::CabImage, fSelected });
            globalAlpha(bypassed ? 0.35f : 1.0f);
            const Led led = bypassed ? Led::Off : Led::On;
            if (img)
                drawBlockImage(*img, type, static_cast<int>(block.slot), imageX + kImagePad, imageY + kImagePad,
                               imageW - 2 * kImagePad, imageH - 2 * kImagePad, 6.0f, true, led, fSelected,
                               imageTitle(block));
            else
                drawBlockArt(type, imageX + imageW * 0.1f, imageY + imageH * 0.1f, imageW * 0.8f, imageH * 0.8f, true,
                             fileLookKey(block), led);
            globalAlpha(1.0f);
            // a tone from TONE3000: its mark, which opens the tone's details
            if (t3kOrigin(block) && t3kEnabled())
            {
                const float markH = 12.0f, markW = markH * 470.0f / 160.0f;
                const float right = imageX + imageW - kImagePad - 2.0f, bottom = imageY + imageH - kImagePad - 2.0f;
                drawT3kBadge(right, bottom, markH);
                fHits.push_back({ { right - markW - 8.0f, bottom - markH - 6.0f, markW + 8.0f, markH + 6.0f },
                                  Hit::T3kBlock, fSelected });
            }
        }

        // Header: name and file, above the controls, and the Image button (the user's own images) on the right
        const float textX = showImage && !banner ? imageX + imageW + kPanelMargin : left + kPanelMargin;
        const std::string path = block.config.value("path", std::string());
        const Rect imageButton { left + width - kPanelMargin - 92.0f, top + 14.0f, 92.0f, 28.0f };
        drawButton(imageButton, "Image…", userImage(block) != nullptr || sidecarImage(block) != nullptr, theme::accent,
                   Hit::BlockImage, fSelected);
        // the user's own defaults for new blocks of this type (owner, 2026-10-31)
        float buttonsX = imageButton.x;
        if (hasBlockDefaults(type->typeId))
        {
            const Rect clear { buttonsX - 8.0f - 108.0f, imageButton.y, 108.0f, imageButton.h };
            drawButton(clear, "Clear Default", false, theme::accent, Hit::ClearDefaults, fSelected);
            buttonsX = clear.x;
        }
        const Rect setDefault { buttonsX - 8.0f - 112.0f, imageButton.y, 112.0f, imageButton.h };
        drawButton(setDefault, "Set as Default", false, theme::accent, Hit::SetDefaults, fSelected);
        buttonsX = setDefault.x;
        const bool sampler = type == &kSamplerBlockDescriptor;
        if (sampler)
        {
            // the Sampler's sample (owner, 2026-12-09), lit until there's one
            // with arrows for the sample before or after it in its folder, zip or expansion (owner, 2026-12-13)
            const Rect choose { buttonsX - 8.0f - 3.0f - kStepArrowsWidth - 92.0f, imageButton.y, 92.0f, imageButton.h };
            drawButton(choose, "Sample…", path.empty(), theme::accent, Hit::SamplerFile, fSelected);
            drawStepArrows(choose, Hit::SamplerStep, fSelected, !path.empty(), !path.empty());
            buttonsX = choose.x;
        }
        fontSize(16.0f);
        const std::optional<t3k::BlockOrigin> origin = t3kOrigin(block);
        const std::string name = fitText(path.empty() || sampler ? type->displayName : blockFileName(block),
                                         std::max(0.0f, buttonsX - 12.0f - textX));
        label(textX, top + 28.0f, name.c_str(), theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        // the slot names the block's parameters in the DAW ("Slot 05 P2")
        char slotText[32];
        std::snprintf(slotText, sizeof(slotText), "Slot %02d", block.slot + 1);
        std::string detail = path.empty() ? categoryName(type->category) + std::string("  ·  ") + slotText
                                          : slotText + std::string("  ·  ")
                                                + (isBuiltinPath(path) ? std::string(kDefaultsTitle) : shortenHomePath(path));
        if (sampler)
            detail = samplerText(path) + "  ·  " + slotText;
        if (type == &kNamBlockDescriptor)
        {
            const NamFileInfo& nam = namFileInfo(block);
            if (const std::string text = namTypeText(nam.gearType, path, nam.arch); !text.empty())
                detail = text + "  ·  " + detail;
            if (const std::string rate = namRateText(nam); !rate.empty())
                detail = rate + "  ·  " + detail;
        }
        if (origin)
        {
            // where its tone came from: the model, gear, format, creator and licence (TONE3000's guidelines)
            std::string from = origin->modelName.empty() || origin->modelName == origin->title
                                   ? std::string()
                                   : origin->modelName + "  ·  ";
            from += t3k::gearLabel(origin->gear) + "  ·  " + t3k::formatLabel(origin->format) + "  ·  by "
                  + origin->creatorShown();
            if (!origin->license.empty())
                from += "  ·  " + t3k::licenseLabel(origin->license);
            detail = from + "  ·  TONE3000  ·  " + slotText;
        }
        fontSize(11.0f);
        detail = fitText(detail, std::max(0.0f, buttonsX - 12.0f - textX));
        label(textX, top + 54.0f, detail.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        if (const CabProblem cab = path.empty() || !fileExists(path) ? CabProblem::None : cabProblem(fSelected);
            cab != CabProblem::None)
        {
            const char* text = cab == CabProblem::NoCab
                                   ? "This model is an amp without a cab: add an IR block after it."
                                   : "This model includes its cab: bypass or remove the IR after it.";
            drawWarningSign(textX + 7.0f, top + 70.0f, 7.0f);
            label(textX + 20.0f, top + 70.0f, text, theme::warn, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            fHits.push_back({ { textX, top + 61.0f, 420.0f, 18.0f }, Hit::CabWarning, fSelected });
        }
        else if (!path.empty() && fileExists(path) && lacksLoudness(block))
        {
            // one line fits under the header: the cab warning goes first, the tile's badge still says this
            drawNoLoudnessBadge(textX + 9.0f, top + 70.0f);
            label(textX + 24.0f, top + 70.0f, "This model doesn't store its loudness: Normalize leaves it as it is.",
                  theme::warn, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            fHits.push_back({ { textX, top + 61.0f, 440.0f, 18.0f }, Hit::NoLoudness, fSelected });
        }

        if (!path.empty() && !fileExists(path))
        {
            label(textX, top + 70.0f, "File not found. The block passes audio through until it's located.", theme::bad,
                  12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            float bx = textX;
            if (const LibraryEntry* match = libraryMatch(block))
            {
                const std::string text = "Use " + match->name + " from the library";
                drawButton({ bx, top + 86.0f, 260.0f, 28.0f }, text.c_str(), true, theme::accent, Hit::UseLibraryMatch,
                           fSelected);
                bx += 268.0f;
            }
            if (origin && t3k::available())
            {
                drawT3kButton({ bx, top + 86.0f, 190.0f, 28.0f }, "Get from TONE3000", Hit::T3kGet, fSelected);
                bx += 198.0f;
            }
            drawButton({ bx, top + 86.0f, 96.0f, 28.0f }, "Locate…", false, theme::accent, Hit::Locate, fSelected);
        }

        // The controls, centred in the space right of the image and spread out to fill it (up to a point, so they
        // stay a group); the last row centred too. A bypassed block's are dark grey: they still turn, but don't
        // change the sound.
        const float gridLeft = showImage ? textX : left + kPanelMargin;
        // drawn at full size about the grid's top left, then scaled (`controlScale`): the sizes below are unscaled
        const float gridWidth = (left + width - kPanelMargin - gridLeft) / controlScale;
        const float gridRowsSpace = rowsSpace / controlScale;
        const float cellUnscaled = cellWidth / controlScale;
        const float cellW = std::clamp(gridWidth / columns, cellUnscaled, cellUnscaled * 1.6f);
        const float rowH = std::clamp(gridRowsSpace / rows,
                                      rows * kCellHeight > gridRowsSpace ? kCompactCellHeight : kCellHeight,
                                      kCellHeight * 1.35f);
        // where a cell's knob centre is below its top: the content (knob ticks to value text) is about 96 px high
        const float knobDrop = rowH >= kCellHeight ? (rowH - kCellHeight) / 2 + 8.0f + kKnobRadius + 6.0f
                                                   : (rowH - 96.0f) / 2 + 28.0f;
        const float gridTop = gridOriginY + std::max(0.0f, (gridRowsSpace - rows * rowH) / 2);
        const float gridMid = gridLeft + gridWidth / 2;
        // the transform, and the same for what the controls record: their hit areas, and the mouse they look at
        const size_t firstGridHit = fHits.size();
        const float savedMouseX = fMouseX, savedMouseY = fMouseY;
        const bool scaled = controlScale < 0.999f;
        if (scaled)
        {
            save();
            translate(gridLeft, gridOriginY);
            this->scale(controlScale, controlScale);
            translate(-gridLeft, -gridOriginY);
            fMouseX = gridLeft + (fMouseX - gridLeft) / controlScale;
            fMouseY = gridOriginY + (fMouseY - gridOriginY) / controlScale;
        }
        fDimControls = fParams[slotBypassParam(block.slot)] >= 0.5f;
        // a dropdown and its arrows: 104 px, less in a narrow cell so it keeps clear of the next
        const float dropdownWidth = std::min(104.0f, cellW - 6.0f);
        for (int i = 0; i < count; ++i)
        {
            const int row = i / columns;
            const int col = i % columns;
            const int inRow = row == rows - 1 ? count - row * columns : columns;
            const float cx = gridMid + (col - (inRow - 1) / 2.0f) * cellW;
            const float cy = gridTop + row * rowH + knobDrop;
            const Control& control = controls[i];

            if (control.cell == Cell::A2Size)
            {
                const bool lite = block.config.value("a2Size", 1.0) < 0.5;
                drawButton({ cx - 40.0f, cy - 14.0f, 80.0f, 28.0f }, lite ? "A2: Lite" : "A2: Full", lite,
                           theme::accent, Hit::A2Size, fSelected);
                continue;
            }
            if (control.cell == Cell::Tracking)
            {
                const bool poly = polyFromConfig(block.config);
                label(cx, cy - 26.0f, "Tracking", theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                drawButton({ cx - 42.0f, cy - 14.0f, 84.0f, 28.0f }, poly ? "Poly" : "Mono", poly, theme::accent,
                           Hit::Tracking, fSelected);
                continue;
            }
            if (control.cell == Cell::Lookahead)
            {
                const double ms = block.config.value("lookahead", 0.0);
                const std::string text = lookaheadText(ms);
                label(cx, cy - 26.0f, "Lookahead", theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                const Rect button = dropdownButtonRect(cx, cy, dropdownWidth);
                drawButton(button, text.c_str(), ms > 0.0, theme::accent, Hit::Lookahead, fSelected);
                const int current = lookaheadIndex(ms);
                drawStepArrows(button, Hit::LookaheadStep, fSelected, current > 0,
                               current < static_cast<int>(std::size(kLookaheads)) - 1);
                continue;
            }
            if (control.cell == Cell::Meter)
            {
                if (type->meterStyle == MeterStyle::Looper)
                    drawLooperStatus(cx, cy, fParams[slotMeterParam(block.slot)], static_cast<int>(block.slot));
                else if (type->meterStyle == MeterStyle::Percent)
                    drawBlockProgress(cx, cy, fParams[slotMeterParam(block.slot)], type->meterName);
                else if (type->meterStyle == MeterStyle::Note)
                    drawBlockNote(cx, cy, fParams[slotMeterParam(block.slot)], type->meterName);
                else
                    drawBlockMeter(cx, cy, fParams[slotMeterParam(block.slot)], type->meterRange, type->meterName);
                continue;
            }

            const uint32_t index = slotParam(block.slot, control.param);
            const ParamSpec& spec = *slotSpec(index);
            if (spec.scale == ParamScale::Toggle)
                drawButton({ cx - 40.0f, cy - 14.0f, 80.0f, 28.0f }, spec.name, fParams[index] >= 0.5f, theme::accent,
                           Hit::Toggle, static_cast<int>(index));
            else if (spec.scale == ParamScale::Momentary)
                drawButton({ cx - 40.0f, cy - 22.0f, 80.0f, 44.0f }, spec.name,
                           fParams[index] >= 0.5f || ((latchedBits(block.slot) >> control.param) & 1u) != 0,
                           theme::accent, Hit::Momentary, static_cast<int>(index));
            else if (spec.scale == ParamScale::Choice)
                drawChoice(cx, cy, index, spec.name, dropdownWidth);
            else
                drawKnob(cx, cy, index, spec.name);
        }
        fDimControls = false;
        if (scaled)
        {
            restore();
            fMouseX = savedMouseX;
            fMouseY = savedMouseY;
            for (size_t h = firstGridHit; h < fHits.size(); ++h)
            {
                Rect& r = fHits[h].rect;
                r = { gridLeft + (r.x - gridLeft) * controlScale, gridOriginY + (r.y - gridOriginY) * controlScale,
                      r.w * controlScale, r.h * controlScale };
            }
        }
    }

    void drawAddDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(820.0f, fWidth - 64.0f);
        const float h = std::min(520.0f, fHeight - 64.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Popup);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        const bool replacing = (fPreviewing ? fPreviewReplaceSlot : fReplaceSlot) >= 0;
        label(x + 20.0f, y + 26.0f, replacing ? "Replace Block" : "Add Block", theme::text, 16.0f,
              ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        // categories on the left
        const float listX = x + 12.0f, listTop = y + 52.0f, listW = 210.0f;
        const bool searching = !fFields[kFieldSearch].empty();
        drawTextField({ listX + listW + 16.0f, y + 11.0f, close.x - 8.0f - (listX + listW + 16.0f), 30.0f },
                      kFieldSearch, "Search all blocks, models and IRs", true);
        const bool t3kEntry = t3kEnabled();
        const float rowH = std::min(26.0f, (h - 64.0f - (t3kEntry ? 64.0f : 0.0f)) / kCategoryCount);
        for (int c = 0; c < kCategoryCount; ++c)
        {
            const auto category = static_cast<Category>(c);
            const Rect r { listX, listTop + c * rowH, listW, rowH - 2.0f };
            const bool selected = category == fDialogCategory && !searching && !(fT3kPane && t3kEntry);
            const bool available = isLibraryCategory(category) || !addItems(category).empty();
            if (selected)
                fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.25f), 5.0f);
            else if (r.contains(fMouseX, fMouseY))
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
            label(r.x + 10.0f, r.y + r.h / 2, categoryName(category), available ? theme::text : theme::textDim, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            fHits.push_back({ r, Hit::DialogCategory, c });
        }
        if (t3kEntry)
            drawT3kEntry({ listX, listTop + kCategoryCount * rowH + 10.0f, listW, 50.0f });

        // the footer: what's being heard, Cancel and OK (Enter and Esc do the same; a double-click is pick and OK)
        constexpr float kFooterH = 48.0f;
        const float listBottomY = y + h - kFooterH;
        {
            const Rect ok { x + w - 16.0f - 96.0f, y + h - 40.0f, 96.0f, 30.0f };
            const Rect cancel { ok.x - 8.0f - 96.0f, ok.y, 96.0f, 30.0f };
            drawButton(cancel, "Cancel", false, theme::accent, Hit::DialogClose, 0);
            drawButton(ok, replacing ? "Replace" : "Add", fPreviewing, theme::accent, Hit::DialogOk, 0);
            if (!fPreviewing)
                veil(ok);
            fontSize(12.0f);
            const bool note = showsRescanNote();
            const std::string hint = note ? fitText(fRescanNote, std::max(0.0f, cancel.x - 16.0f - (x + 20.0f)))
                : fPreviewing
                ? fitText("Hearing " + fPickLabel + " in the chain", std::max(0.0f, cancel.x - 16.0f - (x + 20.0f)))
                : fitText(fT3kPane && t3kEntry && fT3kPendingModel != 0 ? "Downloading from TONE3000…"
                          : fT3kPane && t3kEntry ? "Pick a tone, then one of its models to hear it in the chain"
                                                 : "Pick a block to hear it in the chain; double-click to add it",
                          std::max(0.0f, cancel.x - 16.0f - (x + 20.0f)));
            label(x + 20.0f, ok.y + ok.h / 2, hint.c_str(), fPreviewing || note ? theme::text : theme::textDim, 12.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
        }

        // the category's blocks on the right, or what matches the search in every category
        const float itemsX = listX + listW + 16.0f, itemsW = x + w - 16.0f - itemsX;
        if (searching)
        {
            drawSearchResults(itemsX, listTop, itemsW, listBottomY - listTop);
            return;
        }
        if (fT3kPane && t3kEntry)
        {
            drawT3kPane(itemsX, listTop, itemsW, listBottomY - listTop);
            return;
        }
        if (isLibraryCategory(fDialogCategory))
        {
            drawLibraryList(itemsX, listTop, itemsW, listBottomY - listTop);
            return;
        }
        const std::vector<AddItem> items = addItems(fDialogCategory);
        if (items.empty())
        {
            label(itemsX + 8.0f, listTop + 16.0f, "No blocks in this category yet.", theme::textDim, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            return;
        }
        // one column of rows while they fit, then two, in reading order; rows keep their height (big enough to see
        // the art) and the list scrolls
        constexpr float itemH = ItemGrid::kItemH, gap = ItemGrid::kGap, thumbW = 92.0f;
        const float itemsH = listBottomY - listTop;
        const int count = static_cast<int>(items.size());
        fItemGrid.layOut(addSections(items), itemsH);
        const int columns = fItemGrid.columns();
        const float contentH = fItemGrid.height();
        if (fScrollToPick)
        {
            fScrollToPick = false;
            for (int i = 0; i < count; ++i)
            {
                if (pickKey(items[static_cast<size_t>(i)]) != fPickKey)
                    continue;
                const float top = fItemGrid.y(i);
                // (the first row's heading with it)
                fListScroll = std::min(std::max(fListScroll, top + itemH - itemsH), top < itemH ? 0.0f : top);
            }
        }
        float gridW = itemsW;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - itemsH));
        if (contentH > itemsH)
        {
            gridW -= kListBarWidth + 4.0f;
            drawListScrollBar(itemsX + gridW + 4.0f, listTop, itemsH, contentH);
        }
        const float itemW = (gridW - (columns - 1) * gap) / columns;
        const float listBottom = listTop + itemsH;
        save();
        scissor(itemsX, listTop, gridW, itemsH);
        for (const ItemGrid::Section& section : fItemGrid.sections())
        {
            const float top = listTop + section.y - fListScroll;
            if (!section.name || top > listBottom || top + ItemGrid::kHeadingH < listTop)
                continue;
            if (section.first > 0)
                drawDivider(itemsX, top - ItemGrid::kDividerH / 2.0f - gap / 2.0f, gridW);
            label(itemsX + 2.0f, top + ItemGrid::kHeadingH / 2.0f - 2.0f, section.name, theme::accent, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        for (int i = 0; i < count; ++i)
        {
            const Rect r { itemsX + fItemGrid.column(i) * (itemW + gap), listTop + fItemGrid.y(i) - fListScroll, itemW, itemH };
            if (r.y + r.h < listTop || r.y > listBottom)
                continue;
            const bool inside = fMouseY >= listTop && fMouseY < listBottom;
            surface(r.x, r.y, r.w, r.h, 8.0f, Surface::PopupItem, inside && r.contains(fMouseX, fMouseY));
            if (pickKey(items[i]) == fPickKey)
                drawPickOutline(r, 8.0f);
            if (NanoImage* img = typeImage(items[i].type, true))
                drawBlockImage(*img, items[i].type, -1, r.x + 10.0f, r.y + 6.0f, thumbW, r.h - 12.0f, 3.0f, false,
                               listLed(*img), -1, items[i].type != nullptr ? items[i].type->displayName : "");
            else
                drawBlockArt(items[i].type, r.x + 10.0f, r.y + 8.0f, thumbW, r.h - 16.0f, false);
            fontSize(14.0f);
            const std::string name = fitText(items[i].label, r.w - thumbW - 30.0f);
            label(r.x + thumbW + 22.0f, r.y + r.h / 2, name.c_str(), theme::text, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            const float top = std::max(r.y, listTop), bottom = std::min(r.y + r.h, listBottom);
            if (bottom > top)
                fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::DialogItem, i });
        }
        restore();
    }

    // The picked row or item in Add Block (the one being heard): a highlight outline over its surface
    void drawPickOutline(const Rect& r, float radius)
    {
        fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.12f), radius);
        beginPath();
        roundedRect(r.x + 1.0f, r.y + 1.0f, r.w - 2.0f, r.h - 2.0f, radius);
        strokeColor(theme::accent);
        strokeWidth(1.5f);
        stroke();
    }

    // A single-line text field. Click to edit; Enter or clicking elsewhere ends editing. A clearable field shows an ×
    // to empty it while it has text.
    void drawTextField(const Rect& r, Field field, const char* placeholder, bool clearable = false)
    {
        fDrawnFields.push_back(field);
        const bool clearButton = clearable && !fFields[field].empty();
        const float textRight = clearButton ? 26.0f : 0.0f; // room for the ×
        const bool focused = fFocusedField == field;
        fillRect(r.x, r.y, r.w, r.h, theme::inset, 6.0f);
        beginPath();
        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 6.0f);
        strokeColor(focused ? theme::accent : theme::border);
        strokeWidth(1.0f);
        stroke();

        save();
        scissor(r.x + 6.0f, r.y, r.w - 12.0f - textRight, r.h);
        const std::string& text = focused ? focusedEdit().text : fFields[field];
        fontSize(13.0f);
        textAlign(ALIGN_LEFT | ALIGN_MIDDLE);

        // where each character starts, relative to the text's left edge
        FieldLayout& layout = fFieldLayout[field];
        std::vector<NanoVG::GlyphPosition> glyphs(text.size() + 1);
        const int count = text.empty() ? 0
            : textGlyphPositions(0, 0, text.c_str(), nullptr, glyphs[0], static_cast<int>(glyphs.size()));
        Rectangle<float> bounds;
        const float textWidth = text.empty() ? 0.0f : textBounds(0, 0, text.c_str(), nullptr, bounds);
        std::vector<float> starts;
        layout.offsets.clear();
        for (int i = 0; i < count; ++i)
        {
            layout.offsets.push_back(static_cast<size_t>(glyphs[i].str - text.c_str()));
            starts.push_back(glyphs[i].x);
        }
        layout.offsets.push_back(text.size());
        starts.push_back(textWidth);
        auto xOf = [&](size_t pos) {
            for (size_t i = 0; i < layout.offsets.size(); ++i)
                if (layout.offsets[i] >= pos)
                    return starts[i];
            return starts.back();
        };

        // scroll to keep the cursor in view while editing; otherwise show the end (the useful part of a path)
        const float visible = r.w - 24.0f - textRight;
        float& scroll = fFieldScroll[field];
        if (textWidth <= visible)
            scroll = 0.0f;
        else if (!focused)
            scroll = textWidth - visible;
        else
        {
            const float cursorX = xOf(fEdit.cursor);
            if (cursorX - scroll > visible)
                scroll = cursorX - visible;
            if (cursorX < scroll)
                scroll = cursorX;
            scroll = std::clamp(scroll, 0.0f, textWidth - visible);
        }
        const float tx = r.x + 10.0f - scroll;
        for (float& start : starts)
            start += tx;
        layout.xs = starts;

        if (focused && fEdit.hasSelection())
        {
            const float x0 = xOf(fEdit.selectionStart()), x1 = xOf(fEdit.selectionEnd());
            fillRect(x0, r.y + 6.0f, x1 - x0, r.h - 12.0f, theme::accent.withAlpha(0.35f));
        }
        if (text.empty() && !focused)
            label(r.x + 10.0f, r.y + r.h / 2, placeholder, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        else
            label(tx, r.y + r.h / 2, text.c_str(), theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        if (focused)
            fillRect(xOf(fEdit.cursor), r.y + 7.0f, 1.5f, r.h - 14.0f, theme::accent);
        restore();

        fHits.push_back({ r, Hit::TextField, field });
        if (clearButton)
        {
            const Rect clear { r.x + r.w - 28.0f, r.y, 28.0f, r.h };
            const bool hover = clear.contains(fMouseX, fMouseY);
            const float cx = clear.x + 13.0f, cy = r.y + r.h / 2, arm = 3.5f;
            beginPath();
            circle(cx, cy, 8.0f);
            fillColor(hover ? theme::tileHover : theme::tile);
            fill();
            beginPath();
            moveTo(cx - arm, cy - arm);
            lineTo(cx + arm, cy + arm);
            moveTo(cx + arm, cy - arm);
            lineTo(cx - arm, cy + arm);
            strokeColor(hover ? theme::text : theme::textDim);
            strokeWidth(1.4f);
            stroke();
            fHits.push_back({ clear, Hit::FieldClear, field });
        }
    }

    // The library list for NAM / IR: favorites filter, browse, and the scanned files
    // The folder the NAM or IR list shows, relative to the library root ("" at the top)
    std::string& libraryDir() { return fLibraryDir[fDialogCategory == Category::Ir ? 1 : 0]; }
    LibraryHistory& libraryHistory() { return fLibraryHistory[fDialogCategory == Category::Ir ? 1 : 0]; }

    // Shows another folder in the library list, remembering where we were for Back
    void openLibraryDir(const std::string& dir)
    {
        std::string& current = libraryDir();
        if (dir == current)
            return;
        LibraryHistory& history = libraryHistory();
        history.back.push_back(std::exchange(current, dir));
        if (history.back.size() > kMaxLibraryHistory)
            history.back.erase(history.back.begin());
        history.forward.clear();
        fListScroll = 0.0f;
        repaint();
    }

    // Back (or forward) to the folder the library list showed before; false when the list isn't shown or there's
    // nowhere to go
    bool stepLibraryHistory(bool forward)
    {
        if (fDialog != Dialog::AddBlock || !isLibraryCategory(fDialogCategory) || fFavoritesOnly
            || !fFields[kFieldSearch].empty())
            return false;
        LibraryHistory& history = libraryHistory();
        std::vector<std::string>& from = forward ? history.forward : history.back;
        if (from.empty())
            return false;
        (forward ? history.back : history.forward).push_back(std::exchange(libraryDir(), from.back()));
        from.pop_back();
        fListScroll = 0.0f;
        repaint();
        return true;
    }

    // The library list for NAM / IR: the current folder's subfolders and files (or every favorite), with Up, the
    // folder, favorites and browse above it
    void drawLibraryList(float x, float y, float w, float h)
    {
        const bool ir = fDialogCategory == Category::Ir;
        const std::vector<LibraryEntry>& library = ir ? fIrLibrary : fNamLibrary;
        const std::string& folder = ir ? fSettings.irDir : fSettings.namDir;
        const BlockDescriptor* type = ir ? &kIrBlockDescriptor : &kNamBlockDescriptor;
        std::string& dir = libraryDir();

        auto inside = [](const std::string& entryFolder, const std::string& parent) {
            return parent.empty() || entryFolder == parent
                || (entryFolder.size() > parent.size() && entryFolder.compare(0, parent.size(), parent) == 0
                    && entryFolder[parent.size()] == '/');
        };
        // a folder that's gone (renamed, or another library folder chosen) goes back to the top
        if (!dir.empty() && !fScanning
            && std::none_of(library.begin(), library.end(),
                            [&](const LibraryEntry& entry) { return inside(entry.folder, dir); }))
            dir.clear();
        const bool browsing = !fFavoritesOnly;
        // the models built into the plugin (owner, 2026-12-23) come first: a folder above the user's own, or, until
        // there are any of those, the models themselves
        const size_t builtins = ir ? 0 : builtinNamEntries().size();
        const bool onlyBuiltins = builtins > 0 && library.size() == builtins;
        const bool listBuiltins = onlyBuiltins && browsing && dir.empty();
        const bool showPath = !folder.empty() || (browsing && !dir.empty());

        // header: up, where we are, favorites, browse
        const float headerH = 30.0f;
        float pathX = x + 2.0f;
        if (browsing && showPath)
        {
            // up a folder, and home: the library folder itself (owner, 2026-10-30); icons only, so the path has
            // the room (their names are in the hover help)
            globalAlpha(dir.empty() ? 0.4f : 1.0f);
            drawIconButton({ x, y, headerH, headerH }, Icon::Up, false, Hit::LibraryUp, 0);
            drawIconButton({ x + headerH + 6.0f, y, headerH, headerH }, Icon::Home, false, Hit::LibraryHome, 0);
            globalAlpha(1.0f);
            pathX = x + 2 * headerH + 16.0f;
        }
        if (showPath)
        {
            // where we are: the library folder (home as ~), then each folder below it; a click on one goes there
            struct Crumb {
                std::string text;
                int level; // folders below the root; -1: not clickable
            };
            std::vector<Crumb> crumbs { { folder.empty() ? std::string("NAM models") : shortenHomePath(folder),
                                           browsing ? 0 : -1 } };
            if (browsing)
            {
                size_t start = 0;
                for (int level = 1; start < dir.size(); ++level)
                {
                    const size_t slash = std::min(dir.find('/', start), dir.size());
                    crumbs.push_back({ libraryFolderName(dir.substr(start, slash - start)), level });
                    start = slash + 1;
                }
            }
            else
                crumbs.push_back({ "favorites in every folder", -1 });
            const char* separator = browsing ? "  ›  " : "  ·  ";
            fontSize(12.0f);
            Rectangle<float> bounds;
            auto width = [&](const std::string& str) { return textBounds(0, 0, str.c_str(), nullptr, bounds); };
            const float sepW = width(separator);
            float total = -sepW;
            for (const Crumb& crumb : crumbs)
                total += width(crumb.text) + sepW;
            // too long: the first folders give way to "…" (which goes to the last of them), keeping where we are
            const float room = x + w - 3 * headerH - 22.0f - pathX;
            size_t first = 0;
            while (total > room && first + 1 < crumbs.size())
            {
                total -= width(crumbs[first].text) + sepW;
                ++first;
            }
            if (first > 0)
            {
                --first;
                crumbs[first].text = "…";
            }
            save();
            scissor(pathX, y, std::max(0.0f, room), headerH);
            float cx = pathX;
            for (size_t i = first; i < crumbs.size(); ++i)
            {
                const Crumb& crumb = crumbs[i];
                const float cw = width(crumb.text);
                const bool here = i + 1 == crumbs.size();
                const Rect r { cx - 3.0f, y, cw + 6.0f, headerH };
                const bool clickable = crumb.level >= 0 && !here;
                const bool hover = clickable && r.contains(fMouseX, fMouseY);
                label(cx, y + headerH / 2, crumb.text.c_str(),
                      hover ? theme::accent : here ? theme::text : theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                if (clickable)
                    fHits.push_back({ r, Hit::LibraryCrumb, crumb.level });
                cx += cw;
                if (!here)
                {
                    label(cx, y + headerH / 2, separator, theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                    cx += sepW;
                }
            }
            restore();
        }
        if (!folder.empty())
            drawIconButton({ x + w - 3 * headerH - 12.0f, y, headerH, headerH }, Icon::Rescan, fScanning,
                           Hit::LibraryRescan, 0);
        drawIconButton({ x + w - 2 * headerH - 6.0f, y, headerH, headerH }, Icon::Star, fFavoritesOnly,
                       Hit::LibraryFavorites, 0);
        drawIconButton({ x + w - headerH, y, headerH, headerH }, Icon::Folder, false, Hit::LibraryBrowse, 0);

        const float listY = y + headerH + 10.0f;
        float listH = h - headerH - 10.0f - kCountHeight;

        fRows.clear();
        size_t files = 0, folders = 0;
        if (browsing)
        {
            // subfolders first (sorted by name, as the scan sorts them), each with how many files it holds
            std::map<std::string, size_t> subfolders;
            for (const LibraryEntry& entry : library)
            {
                if (entry.folder == dir || !inside(entry.folder, dir))
                    continue;
                const size_t start = dir.empty() ? 0 : dir.size() + 1;
                const size_t end = entry.folder.find('/', start);
                ++subfolders[entry.folder.substr(0, end)];
            }
            auto folderRow = [this](const std::string& path, size_t count) {
                AddRow row;
                row.folder = path;
                row.files = count;
                fRows.push_back(std::move(row));
            };
            if (listBuiltins)
            {
                subfolders.clear();
                fRows.push_back({ kDefaultsTitle, nullptr, nullptr });
            }
            else if (const auto it = subfolders.find(kBuiltinFolder); !ir && it != subfolders.end())
            {
                folderRow(it->first, it->second);
                fRows.back().divider = true; // pinned, apart from the user's own (owner, 2026-12-25)
                subfolders.erase(it);
            }
            for (const auto& [path, count] : subfolders)
                folderRow(path, count);
            folders = listBuiltins ? 0 : fRows.size();
            const size_t first = fRows.size();
            for (const LibraryEntry& entry : library)
            {
                if (entry.folder == dir || listBuiltins)
                    fRows.push_back({ nullptr, type, &entry, {}, 0, false });
            }
            files = fRows.size() - first;
        }
        else
        {
            for (const LibraryEntry& entry : library)
            {
                if (fSettings.favorites.count(entry.hash) != 0)
                    fRows.push_back({ nullptr, type, &entry });
            }
            files = fRows.size();
        }

        auto message = [&](const char* text) {
            label(x + 8.0f, listY + 18.0f, text, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        };
        if (listBuiltins)
        {
            // under them, how to get the user's own here
            constexpr float noteH = 40.0f;
            listH -= noteH;
            const float noteY = listY + listH + noteH / 2 + 2.0f;
            drawDivider(x, listY + listH + 1.0f, w);
            const char* const note = folder.empty() ? "Set your NAM folder in Settings to list your own models here."
                                   : fScanning      ? "Scanning your NAM folder…"
                                                    : "No .nam files found in your NAM folder.";
            label(x + 8.0f, noteY, note, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            if (folder.empty())
                drawButton({ x + w - 120.0f, noteY - 14.0f, 120.0f, 28.0f }, "Open Settings", false, theme::accent,
                           Hit::OpenSettings, 0);
        }
        else if (folder.empty() && builtins == 0)
        {
            message("Set your IR folder in Settings to list your cab IRs here.");
            drawButton({ x + 8.0f, listY + 40.0f, 120.0f, 28.0f }, "Open Settings", false, theme::accent,
                       Hit::OpenSettings, 0);
            return;
        }
        if (fRows.empty())
        {
            if (fScanning)
                message("Scanning…");
            else if (library.empty())
                message("No .wav files found in your IR folder."); // (the NAM list always has the built-in models)
            else if (browsing)
                message("This folder is empty.");
            else
                message("No favorites yet: click a file's ☆ to add it.");
            return;
        }
        drawRows(x, listY, w, listH);

        char count[96];
        if (browsing && folders > 0)
            std::snprintf(count, sizeof(count), "%zu folder%s · %zu file%s here · %zu in all", folders,
                          folders == 1 ? "" : "s", files, files == 1 ? "" : "s", library.size());
        else if (browsing)
            std::snprintf(count, sizeof(count), "%zu file%s here · %zu in all", files, files == 1 ? "" : "s",
                          library.size());
        else
            std::snprintf(count, sizeof(count), "%zu of %zu", files, library.size());
        label(x + w, y + h + 2.0f, count, theme::textDim, 10.0f, ALIGN_RIGHT | ALIGN_BOTTOM);
    }

    // What matches the search in every category: built-in blocks, NAM models and IRs, under category headings
    void drawSearchResults(float x, float y, float w, float h)
    {
        const std::string& query = fFields[kFieldSearch];
        fRows.clear();
        size_t matches = 0;
        for (int c = 0; c < kCategoryCount; ++c)
        {
            const auto category = static_cast<Category>(c);
            const size_t heading = fRows.size();
            fRows.push_back({ categoryName(category), nullptr, nullptr });
            if (isLibraryCategory(category))
            {
                const bool ir = category == Category::Ir;
                for (const LibraryEntry& entry : ir ? fIrLibrary : fNamLibrary)
                {
                    if (matchesSearch(entry, query))
                        fRows.push_back({ nullptr, ir ? &kIrBlockDescriptor : &kNamBlockDescriptor, &entry });
                }
            }
            else
            {
                for (const AddItem& item : addItems(category))
                {
                    if (matchesSearch(*item.type, query))
                        fRows.push_back({ nullptr, item.type, nullptr });
                }
            }
            if (fRows.size() == heading + 1)
                fRows.pop_back(); // nothing in this category
            else
                matches += fRows.size() - heading - 1;
        }

        if (fRows.empty())
        {
            label(x + 8.0f, y + 16.0f, fScanning ? "Scanning your library…" : "Nothing matches.", theme::textDim, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            return;
        }
        drawRows(x, y, w, h - kCountHeight);

        char count[64];
        std::snprintf(count, sizeof(count), matches == 1 ? "%zu match" : "%zu matches", matches);
        label(x + w, y + h + 2.0f, count, theme::textDim, 10.0f, ALIGN_RIGHT | ALIGN_BOTTOM);
    }

    // A folder outline (tab and body), fitted into the rect
    void drawFolderIcon(float x, float y, float w, float h, const Color& color)
    {
        const float fw = std::min(w, h * 1.3f) * 0.78f, fh = fw * 0.72f;
        const float fx = x + (w - fw) / 2, fy = y + (h - fh) / 2;
        beginPath();
        moveTo(fx, fy + fh * 0.16f);
        lineTo(fx, fy + 2.0f);
        quadTo(fx, fy, fx + 2.0f, fy);
        lineTo(fx + fw * 0.36f, fy);
        lineTo(fx + fw * 0.46f, fy + fh * 0.16f);
        lineTo(fx + fw - 2.0f, fy + fh * 0.16f);
        quadTo(fx + fw, fy + fh * 0.16f, fx + fw, fy + fh * 0.16f + 2.0f);
        lineTo(fx + fw, fy + fh - 2.0f);
        quadTo(fx + fw, fy + fh, fx + fw - 2.0f, fy + fh);
        lineTo(fx + 2.0f, fy + fh);
        quadTo(fx, fy + fh, fx, fy + fh - 2.0f);
        closePath();
        moveTo(fx, fy + fh * 0.3f);
        lineTo(fx + fw, fy + fh * 0.3f);
        strokeColor(color);
        strokeWidth(1.2f);
        stroke();
    }

    static constexpr float kCountHeight = 12.0f; // under the list: "12 of 40", "5 matches"

    // Draws fRows as a scrolling list: headings, and rows to click (library files with a favorite star)
    void drawRows(float x, float listY, float w, float listH)
    {
        constexpr float rowH = 76.0f, headingH = 28.0f, dividerH = 13.0f, thumbW = 96.0f, textX = thumbW + 20.0f;
        const auto heightOf = [&](const AddRow& row) {
            return row.heading ? headingH : row.divider ? rowH + dividerH : rowH;
        };
        float contentH = 0.0f, pickTop = -1.0f;
        for (const AddRow& row : fRows)
        {
            if (row.heading == nullptr && !fPickKey.empty() && pickKey(row) == fPickKey)
                pickTop = contentH;
            contentH += heightOf(row);
        }
        if (std::exchange(fScrollToPick, false) && pickTop >= 0.0f)
            fListScroll = std::clamp(fListScroll, pickTop + rowH - listH, pickTop);
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
        {
            w -= kListBarWidth + 4.0f;
            drawListScrollBar(x + w + 4.0f, listY, listH, contentH);
        }

        save();
        scissor(x, listY, w, listH);
        float ry = listY - fListScroll;
        for (int i = 0; i < static_cast<int>(fRows.size()) && ry < listY + listH; ++i)
        {
            const AddRow& row = fRows[i];
            const float rh = heightOf(row);
            const float y0 = ry;
            ry += rh;
            if (ry < listY)
                continue;
            if (row.heading)
            {
                label(x + 4.0f, y0 + headingH - 9.0f, row.heading, theme::accent, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                continue;
            }
            if (row.divider)
                drawDivider(x, y0 + rowH - 4.0f + (dividerH + 4.0f) / 2, w);

            const Rect r { x, y0, w, rowH - 4.0f };
            const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Item, hover);
            if (!fPickKey.empty() && pickKey(row) == fPickKey)
                drawPickOutline(r, 6.0f);
            const float top = std::max(r.y, listY), bottom = std::min(r.y + r.h, listY + listH);

            if (!row.folder.empty())
            {
                drawFolderIcon(r.x + 8.0f, r.y + 10.0f, thumbW, r.h - 20.0f, hover ? theme::accent : theme::textDim);
                const size_t slash = row.folder.rfind('/');
                const std::string name = slash == std::string::npos ? libraryFolderName(row.folder) : row.folder.substr(slash + 1);
                label(r.x + textX, r.y + r.h / 2 - 9.0f, name.c_str(), theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                char detail[48];
                std::snprintf(detail, sizeof(detail), "%zu file%s", row.files, row.files == 1 ? "" : "s");
                label(r.x + textX, r.y + r.h / 2 + 9.0f, detail, theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                label(r.x + r.w - 20.0f, r.y + r.h / 2, "›", theme::textDim, 18.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                if (bottom > top)
                    fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::ListRow, i });
                continue;
            }

            // a file's sidecar image (My Amp.png next to My Amp.nam) first, as its blocks show it
            NanoImage* const sidecar = row.entry == nullptr ? nullptr : image(sidecarFor(row.entry->path));
            const bool isAmp = row.entry != nullptr && row.type != &kIrBlockDescriptor
                            && isAmpGear(namGear(row.entry->gearType, row.entry->path));
            const std::string ampId = isAmp ? ampImageFor(row.entry->hash, row.entry->path,
                                                          showsHalfStack(namGear(row.entry->gearType, row.entry->path)))
                                            : std::string();
            NanoImage* img = sidecar != nullptr ? sidecar
                           : row.entry == nullptr ? typeImage(row.type, true)
                           : row.type == &kIrBlockDescriptor
                               ? cabImage(cabImageFor(row.entry->hash, row.entry->path), true)
                           : namGear(row.entry->gearType, row.entry->path) == NamGear::Pedal
                               ? pedalImage(pedalImageFor(row.entry->hash, row.entry->path), true)
                           : isAmp ? ampImage(ampId, true, theme::base, ampTint(ampId, row.entry->hash, row.entry->path))
                                   : nullptr;
            if (img)
                drawBlockImage(*img, row.type, -1, r.x + 8.0f, r.y + 4.0f, thumbW, r.h - 8.0f, 3.0f, false, listLed(*img),
                               -1, row.entry != nullptr ? fileStem(row.entry->path)
                                   : row.type != nullptr ? std::string(row.type->displayName) : std::string(),
                               row.entry != nullptr ? row.entry->path : std::string(),
                               row.entry != nullptr ? row.entry->hash : std::string());
            else
                drawBlockArt(row.type, r.x + 8.0f, r.y + 6.0f, thumbW, r.h - 12.0f, false,
                             row.entry ? row.entry->path : std::string());

            std::string detail;
            if (row.entry)
            {
                if (row.showFolder)
                    detail = libraryFolderName(row.entry->folder);
                if (!row.entry->info.empty())
                    detail += (detail.empty() ? "" : "  ·  ") + row.entry->info;
                if (const std::string kind = namTypeText(row.entry->gearType, row.entry->path, row.entry->arch); !kind.empty())
                    detail += (detail.empty() ? "" : "  ·  ") + kind;
                if (isAmp && sidecar == nullptr) // the amp it shows, by its ID (owner, 2026-12-23)
                    detail += (detail.empty() ? "" : "  ·  ") + ampLabel(ampId);
            }
            else
            {
                detail = categoryName(row.type->category);
            }
            label(r.x + textX, r.y + r.h / 2 - 9.0f, row.entry ? row.entry->name.c_str() : row.type->displayName,
                  theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            label(r.x + textX, r.y + r.h / 2 + 9.0f, detail.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

            // only rows inside the list area are clickable
            if (!row.entry)
            {
                if (bottom > top)
                    fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::ListRow, i });
                continue;
            }
            const bool favorite = fSettings.favorites.count(row.entry->hash) != 0;
            const Rect star { r.x + r.w - 40.0f, r.y, 40.0f, r.h };
            label(star.x + 20.0f, star.y + r.h / 2, favorite ? "★" : "☆", favorite ? theme::accent : theme::textDim,
                  18.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            if (bottom > top)
            {
                fHits.push_back({ { r.x, top, r.w - 40.0f, bottom - top }, Hit::ListRow, i });
                fHits.push_back({ { star.x, top, star.w, bottom - top }, Hit::ListStar, i });
            }
        }
        restore();
    }

    // A hairline between the built-in items at the top of a list and the user's own
    void drawDivider(float x, float y, float w) { fillRect(x, std::round(y), w, 1.0f, theme::textDim.withAlpha(0.35f)); }

    void drawMenu()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fMenuPanels.clear();
        fMenuTip = -1;
        Rect panel = drawMenuPanel(0, std::string(), fMenuX, fMenuY, -1.0f);
        // the open submenus, each beside the row of the folder that opened it (fMenuOpen can grow while drawing:
        // hovering a folder opens its submenu)
        for (size_t level = 0; level < fMenuOpen.size(); ++level)
        {
            const auto [path, rowY] = fMenuOpen[level];
            panel = drawMenuPanel(static_cast<int>(level) + 1, path, panel.x + panel.w - 4.0f, rowY - 4.0f, panel.x);
        }
        // the name of the icon under the mouse, over everything
        if (fMenuTip >= 0)
        {
            const char* name = kPresetActions[fMenuTip].name;
            fontSize(13.0f);
            Rectangle<float> bounds;
            const float w = textBounds(0, 0, name, nullptr, bounds) + 20.0f;
            const Rect r { std::clamp(fMenuTipX - w / 2, 8.0f, fWidth - w - 8.0f), fMenuTipY, w, 28.0f };
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Popup);
            label(r.x + w / 2, r.y + r.h / 2, name, theme::text, 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
    }

    // The preset menu's commands, a row of icons across `r`
    void drawPresetActions(const Rect& r)
    {
        constexpr int n = static_cast<int>(std::size(kPresetActions));
        static constexpr Icon icons[n] = { Icon::New, Icon::Save, Icon::SaveAs, Icon::Folder, Icon::Export, Icon::List };
        constexpr float gap = 6.0f;
        const float w = (r.w - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i)
        {
            const Rect button { r.x + i * (w + gap), r.y, w, r.h };
            drawIconButton(button, icons[i], false, Hit::PresetAction, i);
            if (button.contains(fMouseX, fMouseY))
            {
                fMenuTip = i;
                fMenuTipX = button.x + button.w / 2;
                fMenuTipY = button.y + button.h + 5.0f;
                fMenuOpen.clear(); // the mouse has left the folder that was open
            }
        }
    }

    // One panel of the menu: the entries listed in `parent`, at (x, y), or left of `leftOf` when there's no room to
    // the right (-1: the menu itself). Returns where it was drawn.
    Rect drawMenuPanel(int level, const std::string& parent, float x, float y, float leftOf)
    {
        constexpr float itemH = 30.0f;
        std::vector<size_t> items;
        for (size_t i = 0; i < fMenu.size(); ++i)
            if (fMenu[i].parent == parent)
                items.push_back(i);
        const float menuW = level == 0 ? fMenuW : std::min(fMenuW, 240.0f); // submenus narrower, so a few fit side by side
        // the preset menu's icons stay at the top while the list under them scrolls
        const float barH = level == 0 && fPresetMenu ? 49.0f : 0.0f;
        const float contentH = items.size() * itemH + 8.0f + barH;
        const float h = std::min(contentH, fHeight - 16.0f); // a long list scrolls
        if (leftOf >= 0.0f && x + menuW > fWidth - 8.0f)
            x = leftOf - menuW + 4.0f;
        x = std::clamp(x, 8.0f, std::max(8.0f, fWidth - menuW - 8.0f));
        y = std::clamp(y, 8.0f, std::max(8.0f, fHeight - h - 8.0f));
        if (fMenuScrolls.size() <= static_cast<size_t>(level))
            fMenuScrolls.resize(level + 1, 0.0f);
        float& scroll = level == 0 ? fListScroll : fMenuScrolls[level];
        scroll = std::clamp(scroll, 0.0f, contentH - h);
        const Rect bounds { x, y, menuW, h };
        fMenuPanels.push_back(bounds);
        surface(x, y, menuW, h, 8.0f, Surface::Popup);
        fHits.push_back({ bounds, Hit::DialogPanel, 0 });
        const float itemsW = contentH > h ? menuW - kListBarWidth - 2.0f : menuW;
        if (contentH > h)
        {
            // the list scroll bar drives fListScroll: the menu itself's
            if (level == 0)
                drawListScrollBar(x + itemsW - 2.0f, y + barH + 6.0f, h - barH - 12.0f, contentH - barH - 12.0f);
        }

        if (barH > 0.0f)
        {
            drawPresetActions({ x + 8.0f, y + 8.0f, menuW - 16.0f, 34.0f });
            drawDivider(x + 10.0f, y + barH, menuW - 20.0f);
        }

        const float listTop = y + barH;
        const bool inside = bounds.contains(fMouseX, fMouseY) && fMouseY >= listTop;
        save();
        scissor(x, listTop + 2.0f, menuW, h - barH - 4.0f);
        for (size_t k = 0; k < items.size(); ++k)
        {
            const size_t i = items[k];
            const MenuEntry& entry = fMenu[i];
            const Rect r { x + 4.0f, listTop + 4.0f + k * itemH - scroll, itemsW - 8.0f, itemH };
            if (r.y + r.h < listTop || r.y > y + h)
                continue;
            if (entry.divider)
                drawDivider(r.x + 6.0f, r.y, r.w - 12.0f);
            const bool folder = !entry.submenu.empty();
            const bool heading = entry.action == MenuAction::None && !folder;
            const bool hover = inside && r.contains(fMouseX, fMouseY);
            // hovering a row opens its folder's submenu, or closes the submenus of this panel's other folders
            if (hover)
            {
                const bool alreadyOpen = folder && fMenuOpen.size() > static_cast<size_t>(level)
                                         && fMenuOpen[level].first == entry.submenu;
                if (!alreadyOpen && fMenuOpen.size() > static_cast<size_t>(level))
                    fMenuOpen.resize(level);
                if (folder && !alreadyOpen)
                {
                    fMenuOpen.emplace_back(entry.submenu, r.y);
                    fMenuScrolls.resize(level + 1);
                }
            }
            const bool open = folder && fMenuOpen.size() > static_cast<size_t>(level)
                              && fMenuOpen[level].first == entry.submenu;
            if (!heading && (hover || open))
                fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(open && !hover ? 0.18f : 0.3f), 5.0f);
            float tx = r.x + 10.0f;
            // the open preset in the highlight colour
            const Color color = heading ? theme::textDim : entry.current ? theme::accent : theme::text;
            if (entry.notes >= 0)
            {
                drawSubdivisionNotes(tx, r.y + r.h / 2, entry.notes, color);
                tx += 54.0f; // the names in a column, past the widest figure
            }
            const float size = heading ? 11.0f : 13.0f;
            fontSize(size);
            const std::string text = fitText(entry.label, r.x + r.w - (folder ? 24.0f : 8.0f) - tx);
            label(tx, r.y + r.h / 2, text.c_str(), color, size, ALIGN_LEFT | ALIGN_MIDDLE);
            if (folder)
            {
                // a hairline ">" at the right: it opens a submenu
                beginPath();
                moveTo(r.x + r.w - 14.0f, r.y + r.h / 2 - 4.5f);
                lineTo(r.x + r.w - 9.5f, r.y + r.h / 2);
                lineTo(r.x + r.w - 14.0f, r.y + r.h / 2 + 4.5f);
                strokeColor(theme::textDim);
                strokeWidth(1.2f);
                lineCap(ROUND);
                lineJoin(ROUND);
                stroke();
                lineCap(BUTT);
                lineJoin(MITER);
            }
            if (!heading)
            {
                const float top = std::max(r.y, listTop), bottom = std::min(r.y + r.h, y + h);
                if (bottom > top)
                    fHits.push_back({ { r.x, top, r.w, bottom - top }, folder ? Hit::MenuFolder : Hit::MenuItem,
                                      static_cast<int>(i) });
            }
        }
        restore();
        return bounds;
    }

    void drawToast()
    {
        if (fToast.empty())
            return;
        if (std::chrono::steady_clock::now() - fToastAt > std::chrono::seconds(5))
        {
            fToast.clear();
            return;
        }
        if (fDialog == Dialog::Presets)
            return; // its foot shows it
        fontSize(13.0f);
        Rectangle<float> bounds;
        const float w = textBounds(0, 0, fToast.c_str(), nullptr, bounds) + 32.0f;
        // just under the top bar, over the chain's row (owner, 2026-12-21: over the block panel it hid its knobs)
        const float x = (fWidth - w) / 2, y = kTopBarHeight + 8.0f;
        fillRect(x, y, w, 32.0f, theme::popupFill, 8.0f);
        beginPath();
        roundedRect(x, y, w, 32.0f, 8.0f);
        strokeColor(theme::accent.withAlpha(0.6f));
        strokeWidth(1.0f);
        stroke();
        label(fWidth / 2, y + 16.0f, fToast.c_str(), theme::text, 13.0f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // Save As: a name and a folder inside the preset folder, with the existing folders to pick from
    void drawSavePresetDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(660.0f, fWidth - 64.0f);
        const float h = std::min(420.0f, fHeight - 48.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        label(x + 20.0f, y + 26.0f, "Save Preset", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        const float labelX = x + 24.0f, controlX = x + 110.0f, controlW = x + w - 24.0f - controlX;
        float row = y + 60.0f;
        label(labelX, row + 14.0f, "Name", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawTextField({ controlX, row, controlW, 28.0f }, kFieldPresetName, "Preset name", true);
        row += 40.0f;
        label(labelX, row + 14.0f, "Folder", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawTextField({ controlX, row, controlW, 28.0f }, kFieldPresetFolder, "Top level", true);
        row += 36.0f;
        label(controlX, row + 6.0f, "Pick a folder below, or type a new one (use / for subfolders: Clean/Fender)",
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += 18.0f;

        // the existing folders
        constexpr float folderH = 26.0f;
        const float listY = row, listH = y + h - 92.0f - row;
        const float contentH = (fPresetFolders.size() + 1) * folderH;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        const float folderW = contentH > listH ? controlW - kListBarWidth - 4.0f : controlW;
        if (contentH > listH)
            drawListScrollBar(controlX + folderW + 4.0f, listY, listH, contentH);
        save();
        scissor(controlX, listY, folderW, listH);
        for (int i = -1; i < static_cast<int>(fPresetFolders.size()); ++i)
        {
            const float ry = listY + (i + 1) * folderH - fListScroll;
            if (ry + folderH < listY || ry > listY + listH)
                continue;
            const std::string& folder = i < 0 ? std::string() : fPresetFolders[i];
            const Rect r { controlX, ry, folderW, folderH - 2.0f };
            const bool selected = fFields[kFieldPresetFolder] == folder;
            const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
            if (selected)
                fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.25f), 5.0f);
            else if (hover)
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
            label(r.x + 10.0f, r.y + r.h / 2, i < 0 ? "Top level" : folder.c_str(), i < 0 ? theme::textDim : theme::text,
                  13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            const float top = std::max(r.y, listY), bottom = std::min(r.y + r.h, listY + listH);
            if (bottom > top)
                fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::SaveFolder, i });
        }
        restore();

        // what Save will do
        const std::optional<std::filesystem::path> path =
            presetPath(presetsDir(), fFields[kFieldPresetFolder], fFields[kFieldPresetName]);
        const bool noName = fFields[kFieldPresetName].find_first_not_of(" \t") == std::string::npos;
        std::string status;
        Color statusColor = theme::textDim;
        if (noName)
        {
            status = "Type a name for the preset.";
        }
        else if (!path)
        {
            status = badNameText("Names and folders", fFields[kFieldPresetFolder] + "/" + fFields[kFieldPresetName],
                                 "< > : \" / \\ | ? *") + ".";
            statusColor = theme::bad;
        }
        else if (fileExists(pathToUtf8(*path)))
        {
            status = "There's already a preset with this name here. Save replaces it.";
            statusColor = theme::warn;
        }
        else
        {
            status = "Saved presets don't include their NAM and IR files. Use Export to share one.";
        }
        label(x + 24.0f, y + h - 74.0f, status.c_str(), statusColor, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        const Rect saveButton { x + w - 24.0f - 96.0f, y + h - 52.0f, 96.0f, 30.0f };
        const Rect cancel { saveButton.x - 104.0f, saveButton.y, 96.0f, 30.0f };
        drawButton(cancel, "Cancel", false, theme::accent, Hit::DialogClose, 0);
        if (path)
            drawButton(saveButton, "Save", true, theme::accent, Hit::SaveConfirm, 0);
        else
            label(saveButton.x + saveButton.w / 2, saveButton.y + saveButton.h / 2, "Save", theme::textDim, 13.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // The user's images for the selected block (its kind's library), and its stock image: click one to show it on
    // the block; Delete asks again, and blocks that used the image show their stock one again
    // The Sampler's sample browser
    void drawSamplesDialog()
    {
        if (!samplerAt(fSampleBlock))
        {
            fDialog = Dialog::None;
            return;
        }
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(760.0f, fWidth - 64.0f);
        const float h = std::min(580.0f, fHeight - 48.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        label(x + 20.0f, y + 26.0f, "Samples", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        // the location: up, its name, and the buttons that open another
        const float rowY = y + 48.0f, rowH = 30.0f;
        const Rect folderButton { x + w - 20.0f - 124.0f, rowY, 124.0f, rowH };
        const Rect fileButton { folderButton.x - 8.0f - 112.0f, rowY, 112.0f, rowH };
        drawButton(folderButton, "Open Folder…", false, theme::accent, Hit::SampleOpenFolder, 0);
        drawButton(fileButton, "Open File…", false, theme::accent, Hit::SampleOpenFile, 0);
        const bool builtin = isBuiltinPath(fSampleLocation);
        const Rect builtinButton { fileButton.x - 8.0f - 96.0f, rowY, 96.0f, rowH };
        drawButton(builtinButton, "Included", builtin, theme::accent, Hit::SampleBuiltin, 0);
        float titleX = x + 20.0f;
        if (!fSampleLocation.empty())
        {
            if (!builtin)
            {
                drawIconButton({ x + 20.0f, rowY, rowH, rowH }, Icon::Up, false, Hit::SampleUp, 0);
                titleX += rowH + 10.0f;
            }
            fontSize(14.0f);
            const std::string title = fitText(sampleLocationTitle(fSampleLocation), builtinButton.x - 12.0f - titleX);
            label(titleX, rowY + rowH / 2, title.c_str(), theme::accent, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            fontSize(11.0f);
            // where it is: the folder, or the zip or expansion (the title says where inside it)
            const std::optional<ArchivePath> archive = splitArchivePath(fSampleLocation);
            const std::string where = fitText(builtin ? std::string("Open a folder, a zip or an MPC expansion (.xpn) to browse your own samples")
                                                      : shortenHomePath(archive ? archive->archive : fSampleLocation), w - 40.0f);
            label(x + 20.0f, rowY + rowH + 14.0f, where.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }

        const float listX = x + 16.0f, listY = rowY + rowH + 28.0f, listH = y + h - 64.0f - listY;
        float listW = w - 32.0f;
        const std::string current = fChain.blocks[static_cast<size_t>(fSampleBlock)].config.value("path", std::string());
        const char* empty = fSampleLocation.empty() ? "Open a folder, a zip or an MPC expansion (.xpn) to browse its samples."
                          : !fSampleListed           ? "Can't open this: it's gone, or it isn't a folder or a zip file that can be read."
                          : fSampleItems.empty()     ? "No samples or folders here (WAV, AIFF, FLAC or MP3)."
                                                     : nullptr;
        if (empty)
            label(listX + 4.0f, listY + 18.0f, empty, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        constexpr float itemH = 34.0f;
        const float contentH = itemH * static_cast<float>(fSampleItems.size());
        if (fSampleScrollToCursor && fSampleCursor >= 0)
        {
            const float top = itemH * static_cast<float>(fSampleCursor);
            if (top < fListScroll)
                fListScroll = top;
            else if (top + itemH > fListScroll + listH)
                fListScroll = top + itemH - listH;
        }
        fSampleScrollToCursor = false;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            drawListScrollBar(listX + listW + 4.0f, listY, listH, contentH);
        }

        save();
        scissor(listX, listY, listW, listH);
        const int first = std::max(0, static_cast<int>(fListScroll / itemH));
        for (int i = first; i < static_cast<int>(fSampleItems.size()); ++i)
        {
            const float y0 = listY + itemH * static_cast<float>(i) - fListScroll;
            if (y0 >= listY + listH)
                break;
            const SampleBrowserItem& item = fSampleItems[static_cast<size_t>(i)];
            const Rect r { listX, y0, listW, itemH - 4.0f };
            const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
            const bool picked = item.kind == SampleBrowserItem::Kind::Sample && item.location == current;
            if (picked)
                onSurface(r, theme::accent, 6.0f);
            else
                surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Item, hover || i == fSampleCursor);
            const Color iconColor = picked || hover ? theme::accent : theme::textDim;
            if (item.kind == SampleBrowserItem::Kind::Sample)
                drawSampleIcon(r.x + 18.0f, r.y + r.h / 2, iconColor);
            else
                drawFolderIcon(r.x + 6.0f, r.y + 4.0f, 26.0f, r.h - 8.0f, iconColor);
            fontSize(13.0f);
            const std::string name = fitText(item.name, r.w - 90.0f);
            label(r.x + 40.0f, r.y + r.h / 2, name.c_str(), picked ? theme::accent : theme::text, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            if (item.kind == SampleBrowserItem::Kind::Archive)
            {
                const std::string kind = lowerCase(item.name).ends_with(".xpn") ? "Expansion" : "Zip";
                label(r.x + r.w - 34.0f, r.y + r.h / 2, kind.c_str(), theme::textDim, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            }
            if (item.kind != SampleBrowserItem::Kind::Sample)
                label(r.x + r.w - 16.0f, r.y + r.h / 2, "›", theme::textDim, 18.0f, ALIGN_CENTER | ALIGN_MIDDLE);
            const float top = std::max(r.y, listY), bottom = std::min(r.y + r.h, listY + listH);
            if (bottom > top)
                fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::SampleRow, i });
        }
        restore();

        // the sample picked, and how to use the browser
        if (!current.empty())
        {
            fontSize(12.0f);
            const std::string now = fitText("Playing: " + samplerText(current), w - 40.0f);
            label(x + 20.0f, y + h - 42.0f, now.c_str(), theme::text, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        label(x + 20.0f, y + h - 20.0f,
              "Click a sample to hear it and use it. Up/Down step through them, Left goes up, Esc closes.",
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // A sample in the browser: a few bars of a waveform, centred on (cx, cy)
    void drawSampleIcon(float cx, float cy, const Color& color)
    {
        static constexpr float heights[] = { 0.3f, 0.7f, 1.0f, 0.55f, 0.8f, 0.35f, 0.5f };
        beginPath();
        for (size_t k = 0; k < std::size(heights); ++k)
        {
            const float bx = cx - 9.0f + 3.0f * static_cast<float>(k);
            const float bh = 7.0f * heights[k];
            moveTo(bx, cy - bh);
            lineTo(bx, cy + bh);
        }
        strokeColor(color);
        strokeWidth(1.4f);
        lineCap(ROUND);
        stroke();
        lineCap(BUTT);
    }

    void drawImagesDialog()
    {
        const BlockState* block = imagesBlock();
        const BlockDescriptor* type = block ? BlockRegistry::builtin().find(block->typeId) : nullptr;
        if (type == nullptr)
        {
            closeDialog();
            return;
        }
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(760.0f, fWidth - 64.0f);
        const float h = std::min(540.0f, fHeight - 48.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        const std::string title = std::string(imageKindName(fImageKind)) + " Images";
        label(x + 20.0f, y + 26.0f, title.c_str(), theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });
        const std::string folderText = pathToUtf8(userImagesDir(fImageKind));
        label(x + 20.0f, y + 48.0f, folderText.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        // a grid of tiles: the stock image first, the sidecar image next to the block's file if it has one, then the
        // library's
        const std::string sidecar = sidecarPath(*block);
        const int sidecarTiles = sidecar.empty() ? 0 : 1;
        constexpr float tileW = 120.0f, tileH = 188.0f, gap = 10.0f, thumbH = 140.0f;
        const float listX = x + 16.0f, listY = y + 66.0f, listH = h - 66.0f - 64.0f;
        float listW = w - 32.0f;
        const int count = static_cast<int>(fImageList.size()) + 1 + sidecarTiles;
        const auto columnsFor = [&](float width) { return std::max(1, static_cast<int>((width + gap) / (tileW + gap))); };
        const auto heightFor = [&](int columns) { return ((count + columns - 1) / columns) * (tileH + gap) - gap; };
        int columns = columnsFor(listW);
        float contentH = heightFor(columns);
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            columns = columnsFor(listW);
            contentH = heightFor(columns);
        }
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
            drawListScrollBar(listX + listW + 4.0f, listY, listH, contentH);

        save();
        scissor(listX, listY, listW, listH);
        const bool showsSidecar = userImage(*block) == nullptr && sidecarImage(*block) != nullptr;
        for (int i = 0; i < count; ++i)
        {
            const bool sidecarTile = sidecarTiles > 0 && i == 1;
            const int image = i == 0 ? -1 : sidecarTile ? -2 : i - 1 - sidecarTiles; // -1: stock, -2: the sidecar
            const Rect r { listX + (i % columns) * (tileW + gap), listY + (i / columns) * (tileH + gap) - fListScroll,
                           tileW, tileH };
            if (r.y + r.h < listY || r.y > listY + listH)
                continue;
            const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Item, hover);
            const bool current = image == -1 ? userImage(*block) == nullptr && !showsSidecar
                               : image == -2 ? showsSidecar
                                             : fImageList[image].id == block->image;
            if (current)
            {
                beginPath();
                roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 6.0f);
                strokeColor(theme::accent);
                strokeWidth(1.5f);
                stroke();
            }

            const Rect thumb { r.x + 8.0f, r.y + 8.0f, r.w - 16.0f, thumbH };
            std::string name;
            if (image == -2)
            {
                name = "Next to the file";
                if (NanoImage* img = this->image(sidecar))
                    drawImageFit(*img, thumb.x, thumb.y, thumb.w, thumb.h, 3.0f);
                else
                    label(thumb.x + thumb.w / 2, thumb.y + thumb.h / 2, "Can't show it", theme::bad, 11.0f,
                          ALIGN_CENTER | ALIGN_MIDDLE);
            }
            else if (image < 0)
            {
                name = "Stock";
                if (NanoImage* img = stockImage(*block, true))
                    drawBlockImage(*img, type, -1, thumb.x, thumb.y, thumb.w, thumb.h, 3.0f, false, listLed(*img), -1,
                                   imageTitle(*block), block->config.value("path", std::string()));
                else
                    drawBlockArt(type, thumb.x, thumb.y + 10.0f, thumb.w, thumb.h - 20.0f, false, fileLookKey(*block));
            }
            else
            {
                name = fImageList[image].name;
                if (NanoImage* img = this->image(fImageList[image].path))
                    drawImageFit(*img, thumb.x, thumb.y, thumb.w, thumb.h, 3.0f);
                else
                    label(thumb.x + thumb.w / 2, thumb.y + thumb.h / 2, "Can't show it", theme::bad, 11.0f,
                          ALIGN_CENTER | ALIGN_MIDDLE);
            }
            fontSize(12.0f);
            name = fitText(name, r.w - 12.0f);
            label(r.x + r.w / 2, r.y + r.h - 22.0f, name.c_str(), current ? theme::accent : theme::text, 12.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);

            // only what's inside the list area is clickable
            const auto clipped = [&](const Rect& b) {
                const float top = std::max(b.y, listY), bottom = std::min(b.y + b.h, listY + listH);
                return Rect { b.x, top, b.w, std::max(0.0f, bottom - top) };
            };
            fHits.push_back({ clipped(r), image == -2 ? Hit::SidecarChoose : Hit::ImageChoose, image });
            const bool armed = image >= 0 && fImageList[image].id == fImageDeleteArmed;
            if (image >= 0 && (hover || armed))
            {
                const Rect del { r.x + r.w - 70.0f, r.y + 6.0f, 64.0f, 24.0f };
                drawButton(del, armed ? "Delete?" : "Delete", armed, theme::bad, Hit::ImageDelete, image);
                fHits.back().rect = clipped(del);
            }
        }
        restore();
        if (fImageList.empty())
        {
            label(listX + tileW + gap + 8.0f, listY + 20.0f, "No images of your own here yet. Add one below.",
                  theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }

        const Rect add { x + w - 24.0f - 120.0f, y + h - 48.0f, 120.0f, 30.0f };
        drawButton(add, "Add Image…", false, theme::accent, Hit::ImageAdd, 0);
        // a NAM model or IR on disk: or put the image next to it, as its sidecar (owner, 2026-12-07)
        float notesRight = add.x - 12.0f;
        if (canWriteSidecar(block->config.value("path", std::string())))
        {
            const Rect addSidecar { add.x - 8.0f - 160.0f, add.y, 160.0f, 30.0f };
            drawButton(addSidecar, "Add Next to File…", false, theme::accent, Hit::SidecarAdd, 0);
            notesRight = addSidecar.x - 12.0f;
        }
        fontSize(11.0f);
        const std::string note1 = fitText("Your images are shown as they are: no knobs, power light or footswitch on them.",
                                          notesRight - (x + 20.0f));
        const std::string note2 = fitText("Delete asks again. Blocks that used a deleted image show their stock image.",
                                          notesRight - (x + 20.0f));
        label(x + 20.0f, y + h - 40.0f, note1.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(x + 20.0f, y + h - 24.0f, note2.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // The Cab Image dialog: the built-in cab images by size, in sections to open (bass: 1x10, 2x10, 4x10; guitar:
    // 1x12, 2x12, 4x12). Clicking one shows it for the IR (fCabHash) from then on; Reset to Default undoes that.
    // For a NAM pedal (PhotoKind::Pedal) it's the Pedal Image dialog: the generic pedal images, all in one grid; for a NAM
    // amp (PhotoKind::Amp) the Amp Image dialog, the amp heads likewise.
    void drawCabDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(760.0f, fWidth - 64.0f);
        const float h = std::min(580.0f, fHeight - 48.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        const PhotoKind kind = fCabKind;
        const bool pedal = kind != PhotoKind::Cab; // one grid without size sections (pedals, amps)
        const bool amp = kind == PhotoKind::Amp;
        label(x + 20.0f, y + 26.0f, amp ? "Amp Image" : pedal ? "Pedal Image" : "Cab Image", theme::text, 16.0f,
              ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });
        fontSize(11.0f);
        const BlockDescriptor* typeOfPick = isTypePickKey(fCabHash)
                                              ? BlockRegistry::builtin().find(fCabHash.substr(kTypePickPrefix.size()))
                                              : nullptr;
        const std::string file = fitText(typeOfPick != nullptr ? std::string(typeOfPick->displayName)
                                         : fCabPath.empty()    ? std::string(pedal ? "NAM" : "IR")
                                                               : fileStem(fCabPath),
                                         w - 80.0f);
        label(x + 20.0f, y + 48.0f, file.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        const std::vector<std::string>& ids = photoIds(kind);
        const std::string stem = fCabPath.empty() ? std::string() : fileStem(fCabPath);
        const std::string current = amp ? ampImageFor(fCabHash, fCabPath, fCabStack)
                                  : pedal ? pedalImageFor(fCabHash, fCabPath) : cabImageFor(fCabHash, fCabPath);
        const std::string fallback = amp ? defaultAmpImageFor(fCabHash, fCabPath, fCabStack)
                                   : pedal ? defaultPedalImageFor(fCabHash, fCabPath)
                                           : defaultCabImage(cabKey(fCabHash, fCabPath), stem, ids);
        const bool typePedal = isTypePickKey(fCabHash); // a pedal block type's rendered pedal
        // the sections: a cab size each; for pedals one without a heading; for amps the heads and the half stacks,
        // the kind the model shows by default first, each with a heading
        std::vector<std::vector<std::string>> sizes;
        if (amp)
        {
            // the combos, an amp's 2x12 beside its 1x12
            std::vector<std::string> combos = imagesOfKind(ids, "lcombo");
            for (const std::string& twin : imagesOfKind(ids, "ltwin"))
            {
                const auto at = std::find(combos.begin(), combos.end(), "lcombo" + twin.substr(twin.rfind('-')));
                combos.insert(at == combos.end() ? at : at + 1, twin);
            }
            // the heads, and the amps with their speakers first for an amp with its cab
            if (fCabStack)
                sizes = { imagesOfKind(ids, "lstack"), imagesOfKind(ids, "lfull"), combos, imagesOfKind(ids, "lhead") };
            else
                sizes = { imagesOfKind(ids, "lhead"), combos, imagesOfKind(ids, "lstack"), imagesOfKind(ids, "lfull") };
        }
        else if (pedal)
        {
            // the alien pedals: the block types' then the generic ones
            sizes.push_back(imagesOfKind(ids, "apedal"));
            sizes.push_back(imagesOfKind(ids, "pedal"));
            sizes.erase(std::remove_if(sizes.begin(), sizes.end(), [](const auto& s) { return s.empty(); }),
                        sizes.end());
        }
        const std::vector<std::string> cabSizeNames = pedal ? std::vector<std::string>() : cabSizes();
        const size_t bassSizes = bassCabSizes();
        for (const std::string& size : cabSizeNames)
            sizes.push_back(imagesOfKind(ids, size));
        const auto open = [&](size_t i) { return pedal || fCabOpen[i]; };
        // opened for a block: the user's own images first, then an Add Image… tile (owner, 2026-10-31: one chooser)
        const BlockState* block = imagesBlock();
        const bool own = block != nullptr && !block->image.empty()
                      && std::any_of(fImageList.begin(), fImageList.end(),
                                     [&](const UserImage& image) { return image.id == block->image; });
        // ... with the sidecar image next to its file first, if it has one, and after Add Image… an Add Next to File…
        // tile when the file is one on disk (owner, 2026-12-07)
        const std::string sidecar = block != nullptr ? sidecarPath(*block) : std::string();
        const size_t sidecarTiles = sidecar.empty() ? 0 : 1;
        const bool sidecarAdd = block != nullptr && canWriteSidecar(block->config.value("path", std::string()));
        const size_t ownTiles = block != nullptr ? sidecarTiles + fImageList.size() + 1 + (sidecarAdd ? 1 : 0) : 0;
        const bool showsSidecar = block != nullptr && !own && sidecarImage(*block) != nullptr;

        constexpr float groupH = 30.0f, sectionH = 40.0f, gap = 10.0f;
        const float tile = amp ? 160.0f : 124.0f; // the heads are wide (and the user's images take their shape)
        const float tileH = amp ? tile * 0.62f : tile;
        // a section's built-in tiles: the half stacks are tall
        const auto sectionKind = [&](size_t i) { return sizes[i].empty() ? std::string_view() : imageKind(sizes[i][0]); };
        const auto isStacks = [&](size_t i) { return amp && sectionKind(i) == "lstack"; };
        const auto isFulls = [&](size_t i) { return amp && sectionKind(i) == "lfull"; };
        const auto isCombos = [&](size_t i) { return amp && sectionKind(i) == "lcombo"; };
        const auto tileWOf = [&](size_t i) { return isStacks(i) || isFulls(i) ? 104.0f : tile; };
        const auto tileHOf = [&](size_t i) {
            return isFulls(i) ? 104.0f * 2.4f : isStacks(i) ? 104.0f * 1.555f : isCombos(i) ? tile * 0.82f : amp ? tile * 0.62f : tile;
        };
        const float listTop = amp ? 104.0f : 66.0f; // the amps' colours are above their list
        if (amp)
            drawAmpColours(x + 20.0f, y + 64.0f, w - 40.0f, ampKeepsColour(current));
        const float listX = x + 16.0f, listY = y + listTop, listH = h - listTop - 64.0f;
        float listW = w - 32.0f;
        const auto columnsFor = [&](float width, float tileW) {
            return std::max(1, static_cast<int>((width + gap) / (tileW + gap)));
        };
        const auto ownHeight = [&](int columns) {
            return ownTiles == 0 ? 0.0f
                                 : groupH + ((ownTiles + columns - 1) / columns) * (tileH + gap) + gap
                                       + (pedal && !amp ? groupH : 0.0f);
        };
        const auto contentFor = [&](float width) {
            float total = (pedal ? 0.0f : 2 * groupH) + ownHeight(columnsFor(width, tile));
            for (size_t i = 0; i < sizes.size(); ++i)
            {
                total += amp ? groupH : pedal ? 0.0f : sectionH;
                const int c = columnsFor(width, tileWOf(i));
                if (open(i) && !sizes[i].empty())
                    total += ((sizes[i].size() + c - 1) / c) * (tileHOf(i) + gap) + gap;
            }
            return total;
        };
        float contentH = contentFor(listW);
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            contentH = contentFor(listW);
        }
        const int columns = columnsFor(listW, tile);
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
            drawListScrollBar(listX + listW + 4.0f, listY, listH, contentH);

        // only what's inside the list area is clickable
        const auto clipped = [&](const Rect& b) {
            const float top = std::max(b.y, listY), bottom = std::min(b.y + b.h, listY + listH);
            return Rect { b.x, top, b.w, std::max(0.0f, bottom - top) };
        };
        const auto visible = [&](float top, float height) { return top + height >= listY && top <= listY + listH; };

        save();
        scissor(listX, listY, listW, listH);
        float ry = listY - fListScroll;
        if (ownTiles > 0)
        {
            if (visible(ry, groupH))
                label(listX + 4.0f, ry + groupH - 10.0f, "Your images", theme::accent, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            ry += groupH;
            for (size_t k = 0; k < ownTiles; ++k)
            {
                const Rect r { listX + (k % columns) * (tile + gap), ry + (k / columns) * (tileH + gap), tile, tileH };
                if (!visible(r.y, r.h))
                    continue;
                const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
                surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Item, hover);
                const auto outlineCurrent = [&] {
                    beginPath();
                    roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 6.0f);
                    strokeColor(theme::accent);
                    strokeWidth(2.0f);
                    stroke();
                };
                if (k < sidecarTiles)
                {
                    // the image next to the model or IR
                    if (NanoImage* img = this->image(sidecar))
                        drawImageFit(*img, r.x + 6.0f, r.y + 6.0f, r.w - 12.0f, r.h - 26.0f, 3.0f);
                    else
                        label(r.x + r.w / 2, r.y + r.h / 2 - 10.0f, "Can't show it", theme::bad, 11.0f,
                              ALIGN_CENTER | ALIGN_MIDDLE);
                    label(r.x + r.w / 2, r.y + r.h - 11.0f, "Next to the file",
                          showsSidecar ? theme::accent : theme::textDim, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                    if (showsSidecar)
                        outlineCurrent();
                    fHits.push_back({ clipped(r), Hit::SidecarChoose, 0 });
                    continue;
                }
                if (k >= sidecarTiles + fImageList.size())
                {
                    // the last tiles add one: a plus and its name; into the library, or next to the file
                    const bool next = k > sidecarTiles + fImageList.size();
                    const float cx = r.x + r.w / 2, cy = r.y + r.h / 2 - 8.0f, arm = 12.0f;
                    beginPath();
                    moveTo(cx - arm, cy);
                    lineTo(cx + arm, cy);
                    moveTo(cx, cy - arm);
                    lineTo(cx, cy + arm);
                    strokeColor(hover ? theme::accent : theme::textDim);
                    strokeWidth(1.5f);
                    stroke();
                    label(cx, cy + arm + 14.0f, next ? "Add Next to File…" : "Add Image…",
                          hover ? theme::accent : theme::text, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
                    fHits.push_back({ clipped(r), next ? Hit::SidecarAdd : Hit::ImageAdd, 0 });
                    continue;
                }
                const size_t index = k - sidecarTiles;
                const UserImage& image = fImageList[index];
                if (NanoImage* img = this->image(image.path))
                    drawImageFit(*img, r.x + 6.0f, r.y + 6.0f, r.w - 12.0f, r.h - 26.0f, 3.0f);
                else
                    label(r.x + r.w / 2, r.y + r.h / 2 - 10.0f, "Can't show it", theme::bad, 11.0f,
                          ALIGN_CENTER | ALIGN_MIDDLE);
                const bool current = image.id == block->image;
                fontSize(11.0f);
                const std::string name = fitText(image.name, r.w - 12.0f);
                label(r.x + r.w / 2, r.y + r.h - 11.0f, name.c_str(), current ? theme::accent : theme::textDim, 11.0f,
                      ALIGN_CENTER | ALIGN_MIDDLE);
                if (current)
                    outlineCurrent();
                fHits.push_back({ clipped(r), Hit::ImageChoose, static_cast<int>(index) });
                const bool armed = image.id == fImageDeleteArmed;
                if (hover || armed)
                {
                    const Rect del { r.x + r.w - 70.0f, r.y + 6.0f, 64.0f, 24.0f };
                    drawButton(del, armed ? "Delete?" : "Delete", armed, theme::bad, Hit::ImageDelete,
                               static_cast<int>(index));
                    fHits.back().rect = clipped(del);
                }
            }
            ry += ((ownTiles + columns - 1) / columns) * (tileH + gap) + gap;
            if (pedal && !amp)
            {
                // the built-in ones' heading (the cabs have theirs: Bass and Guitar; the amps one per section)
                if (visible(ry, groupH))
                    label(listX + 4.0f, ry + groupH - 10.0f, "Built-in pedals",
                          theme::accent, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                ry += groupH;
            }
        }
        for (size_t i = 0; i < sizes.size(); ++i)
        {
            const float tileW = tileWOf(i), tileHi = tileHOf(i);
            const int cols = columnsFor(listW, tileW);
            if (amp)
            {
                if (visible(ry, groupH))
                    label(listX + 4.0f, ry + groupH - 10.0f,
                          isCombos(i) ? "Combos" : isStacks(i) ? "Half stacks" : isFulls(i) ? "Full stacks" : "Heads",
                          theme::accent, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                ry += groupH;
            }
            if (!pedal && (i == 0 || i == bassSizes))
            {
                if (visible(ry, groupH))
                    label(listX + 4.0f, ry + groupH - 10.0f, i == 0 ? "Bass" : "Guitar", theme::accent, 12.0f,
                          ALIGN_LEFT | ALIGN_MIDDLE);
                ry += groupH;
            }

            // the section's heading: an arrow, the size, and how many cabs
            const Rect heading { listX, ry, listW, sectionH - 6.0f };
            if (!pedal && visible(heading.y, heading.h))
            {
                const bool hover = heading.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
                surface(heading.x, heading.y, heading.w, heading.h, 6.0f, Surface::Item, hover);
                const float ax = heading.x + 18.0f, ay = heading.y + heading.h / 2;
                beginPath();
                if (fCabOpen[i])
                {
                    moveTo(ax - 5.0f, ay - 3.0f);
                    lineTo(ax + 5.0f, ay - 3.0f);
                    lineTo(ax, ay + 4.0f);
                }
                else
                {
                    moveTo(ax - 3.0f, ay - 5.0f);
                    lineTo(ax + 4.0f, ay);
                    lineTo(ax - 3.0f, ay + 5.0f);
                }
                closePath();
                fillColor(hover ? theme::accent : theme::textDim);
                fill();
                const std::string& size = cabSizeNames[i];
                const std::string name = size.substr(1) + "\"";
                const bool holdsCurrent = !own && !showsSidecar && imageKind(current) == size;
                label(heading.x + 34.0f, ay, name.c_str(), holdsCurrent ? theme::accent : theme::text, 14.0f,
                      ALIGN_LEFT | ALIGN_MIDDLE);
                char count[32];
                std::snprintf(count, sizeof(count), "%zu cab%s", sizes[i].size(), sizes[i].size() == 1 ? "" : "s");
                label(heading.x + heading.w - 14.0f, ay, count, theme::textDim, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
                fHits.push_back({ clipped(heading), Hit::CabSection, static_cast<int>(i) });
            }
            if (!pedal)
                ry += sectionH;
            if (!open(i) || sizes[i].empty())
                continue;

            // its images: the file's current one outlined, the default one labelled
            {
                for (size_t k = 0; k < sizes[i].size(); ++k)
                {
                    const Rect r { listX + (k % cols) * (tileW + gap), ry + (k / cols) * (tileHi + gap), tileW, tileHi };
                    if (!visible(r.y, r.h))
                        continue;
                    const std::string& id = sizes[i][k];
                    const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
                    surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Item, hover);
                    // the amps and pedals with their knobs at the NAM block's defaults (a rendered one's pointers)
                    if (NanoImage* img = amp ? ampImage(id, true, theme::base, ampTint(id, fCabHash, fCabPath)) : pedal ? pedalImage(id, true) : cabImage(id, true))
                        drawBlockImage(*img,
                                       typePedal && block != nullptr ? BlockRegistry::builtin().find(block->typeId)
                                       : pedal                       ? &kNamBlockDescriptor
                                                                     : &kIrBlockDescriptor,
                                       -1, r.x + 6.0f,
                                       r.y + 6.0f, r.w - 12.0f, r.h - 12.0f, 3.0f, false, listLed(*img), -1, {}, fCabPath, fCabHash);
                    if (id == current && !own && !showsSidecar)
                    {
                        beginPath();
                        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 6.0f);
                        strokeColor(theme::accent);
                        strokeWidth(2.0f);
                        stroke();
                    }
                    if (amp) // which amp it is, to tell others (owner, 2026-12-23)
                        label(r.x + 7.0f, r.y + 10.0f, ampLabel(id).c_str(), id == current ? theme::accent : theme::textDim,
                              10.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                    if (id == fallback)
                    {
                        const Rect pill { r.x + r.w / 2 - 30.0f, r.y + r.h - 26.0f, 60.0f, 18.0f };
                        beginPath();
                        roundedRect(pill.x, pill.y, pill.w, pill.h, 9.0f);
                        fillColor(theme::popupFill);
                        fill();
                        label(pill.x + pill.w / 2, pill.y + pill.h / 2, "Default", theme::textDim, 10.0f,
                              ALIGN_CENTER | ALIGN_MIDDLE);
                    }
                    const int index = static_cast<int>(std::find(ids.begin(), ids.end(), id) - ids.begin());
                    fHits.push_back({ clipped(r), Hit::CabChoose, index });
                }
            }
            ry += ((sizes[i].size() + cols - 1) / cols) * (tileHi + gap) + gap;
        }
        restore();

        const std::string fileKey = cabKey(fCabHash, fCabPath);
        const bool picked = amp ? ampImagePicked(fSettings.ampImages, ampKey(fCabHash, fCabPath), fileKey)
                                : (pedal ? fSettings.pedalImages : fSettings.cabImages).count(fileKey) != 0;
        const Rect reset { x + w - 24.0f - 150.0f, y + h - 48.0f, 150.0f, 30.0f };
        const bool stockOverSidecar = block != nullptr && block->image == kStockImageId;
        if (picked || own || stockOverSidecar)
            drawButton(reset, "Reset to Default", false, theme::accent, Hit::CabChoose, -1);
        label(x + 20.0f, y + h - 40.0f,
              own ? "This block shows one of your images, as it is: no knobs, power light or footswitch on it."
              : showsSidecar ? "This block shows the image next to its file, as it is: no knobs, power light or footswitch."
              : amp ? (picked ? "You picked this amp. Its other channels and settings, files named alike, show it too."
                       : fCabStack ? "This model includes its cab, so it shows a half stack or combo, picked from the file's name."
                                   : "This model shows its default head, picked from the file's name.")
              : typePedal ? (picked ? "You picked this pedal's look. Every block of its kind shows it."
                                  : "This pedal shows its own look. Pick another for every block of its kind.")
              : pedal ? (picked ? "You picked this capture's pedal. It follows the file into every chain and preset."
                              : "This capture shows its default pedal, picked from the file's content.")
                    : (picked ? "You picked this IR's cab. It follows the file into every chain and preset."
                              : "This IR shows its default cab, picked from the file's content."),
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(x + 20.0f, y + h - 24.0f,
              amp ? "Click an amp to show it for this model and the others of the same amp, by their names."
              : typePedal ? "Click a pedal to show it for this kind of pedal from now on."
              : pedal ? "Click a pedal to show it for this capture from now on."
                    : "Click a cab to show it for this IR from now on.",
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // The Amp Image dialog's row of colours the amp's face can light in (owner, 2026-12-24)
    void drawAmpColours(float x, float y, float w, bool keepsOwn)
    {
        constexpr float rowH = 28.0f;
        const std::string pick = ampColourPick(fCabHash, fCabPath);
        const auto picked = std::find_if(kAmpColours.begin(), kAmpColours.end(), [&](const AmpColour& c) { return pick == c.name; });
        const bool own = pick == kAmpColourOwn;
        label(x, y + rowH / 2, "Light", theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        if (keepsOwn)
        {
            label(x + 44.0f, y + rowH / 2, "Orange amps always keep their own light color.", theme::textDim, 11.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            return;
        }
        drawButton({ x + 44.0f, y, 64.0f, rowH }, "Auto", !own && picked == kAmpColours.end(), theme::accent, Hit::AmpColourPick, -2);
        drawButton({ x + 116.0f, y, 84.0f, rowH }, "Original", own, theme::accent, Hit::AmpColourPick, -1);
        const float left = x + 212.0f, cell = std::min(36.0f, (x + w - left) / kAmpColours.size());
        for (size_t i = 0; i < kAmpColours.size(); ++i)
        {
            const Rect r { left + i * cell, y, cell, rowH };
            const float cx = r.x + cell / 2, cy = y + rowH / 2;
            const bool current = picked == kAmpColours.begin() + i;
            beginPath();
            circle(cx, cy, 8.0f);
            fillColor(rgbColor(kAmpColours[i].rgb));
            fill();
            if (theme::isLight()) // the white one shows on white too
            {
                strokeColor(theme::hair(0.16f));
                strokeWidth(1.0f);
                stroke();
            }
            if (current || r.contains(fMouseX, fMouseY))
            {
                beginPath();
                circle(cx, cy, 11.5f);
                strokeColor(current ? theme::accent : theme::textDim);
                strokeWidth(current ? 2.0f : 1.0f);
                stroke();
            }
            fHits.push_back({ r, Hit::AmpColourPick, static_cast<int>(i) });
        }
    }

    // Hum Profiles: the saved profiles (click one to load it into the block; Delete asks again), and a name to save
    // what the block has learnt under
    void drawHumProfilesDialog()
    {
        const std::string current = humProfile();

        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);
        const float w = std::min(600.0f, fWidth - 64.0f);
        const float h = std::min(460.0f, fHeight - 48.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        label(x + 20.0f, y + 26.0f, "Hum Profiles", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });
        const std::string folderText = shortenHomePath(pathToUtf8(humProfilesDir()));
        label(x + 20.0f, y + 48.0f, folderText.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        // the profiles
        constexpr float rowH = 38.0f;
        const float listX = x + 16.0f, listY = y + 66.0f, listH = h - 66.0f - 150.0f;
        float listW = w - 32.0f;
        if (fHumProfiles.empty())
            label(listX + 4.0f, listY + 16.0f, "No profiles yet. Name what the Hum Eliminator has learned below and Save it.",
                  theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const float contentH = fHumProfiles.size() * rowH;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            drawListScrollBar(listX + listW + 4.0f, listY, listH, contentH);
        }
        save();
        scissor(listX, listY, listW, listH);
        for (int i = 0; i < static_cast<int>(fHumProfiles.size()); ++i)
        {
            const HumProfileEntry& entry = fHumProfiles[static_cast<size_t>(i)];
            const float ry = listY + i * rowH - fListScroll;
            if (ry + rowH < listY || ry > listY + listH)
                continue;
            const Rect r { listX, ry, listW, rowH - 4.0f };
            const bool hover = r.contains(fMouseX, fMouseY) && fMouseY >= listY && fMouseY < listY + listH;
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Tile, hover);
            label(r.x + 14.0f, r.y + r.h / 2, entry.name.c_str(), entry.name == current ? theme::accent : theme::text,
                  13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            const bool armed = entry.path == fHumDeleteArmed;
            const bool isDefault = entry.name == fSettings.defaultHumProfile;
            const Rect def { r.x + r.w - 92.0f, r.y + 5.0f, 84.0f, r.h - 10.0f };
            const Rect del { def.x - 92.0f, def.y, 84.0f, def.h };
            const Rect stack { del.x - 92.0f, del.y, 84.0f, del.h };
            const int layers = i < static_cast<int>(fHumProfileLayers.size()) ? fHumProfileLayers[static_cast<size_t>(i)] : 0;
            if (layers > 1)
            {
                const std::string count = std::to_string(layers) + " hums";
                label(stack.x - 10.0f, r.y + r.h / 2, count.c_str(), theme::textDim, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            }
            if (isDefault || hover)
                drawButton(def, "Default", isDefault, theme::accent, Hit::HumProfileDefault, i);
            if (armed || hover)
            {
                drawButton(stack, "Stack", false, theme::accent, Hit::HumProfileStack, i);
                drawButton(del, armed ? "Delete?" : "Delete", armed, theme::bad, Hit::HumProfileDelete, i);
            }
            const float top = std::max(r.y, listY), bottom = std::min(r.y + r.h, listY + listH);
            if (bottom > top)
            {
                fHits.push_back({ { r.x, top, r.w - 284.0f, bottom - top }, Hit::HumProfileRow, i });
                const float y0 = std::max(del.y, listY), y1 = std::min(del.y + del.h, listY + listH);
                if (isDefault || hover)
                    fHits.push_back({ { def.x, y0, def.w, y1 - y0 }, Hit::HumProfileDefault, i });
                if (armed || hover)
                {
                    fHits.push_back({ { stack.x, y0, stack.w, y1 - y0 }, Hit::HumProfileStack, i });
                    fHits.push_back({ { del.x, y0, del.w, y1 - y0 }, Hit::HumProfileDelete, i });
                }
            }
        }
        restore();

        // saving: a name, and what Save will do
        float row = y + h - 132.0f;
        label(x + 24.0f, row + 14.0f, "Name", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const float controlX = x + 90.0f;
        const Rect saveButton { x + w - 24.0f - 96.0f, row, 96.0f, 28.0f };
        drawTextField({ controlX, row, saveButton.x - 10.0f - controlX, 28.0f }, kFieldHumProfileName,
                      "The guitar or the room, like Boden 7", true);
        const std::optional<std::filesystem::path> path = humProfilePath(humProfilesDir(), fFields[kFieldHumProfileName]);
        if (path)
            drawButton(saveButton, "Save", true, theme::accent, Hit::HumProfileSave, 0);
        else
            label(saveButton.x + saveButton.w / 2, saveButton.y + saveButton.h / 2, "Save", theme::textDim, 13.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
        row += 44.0f;
        const float learnt = fParams[slotMeterParam(pedalSlot(kHumPedal))];
        const bool noName = fFields[kFieldHumProfileName].find_first_not_of(" \t") == std::string::npos;
        std::string status;
        Color statusColor = theme::textDim;
        if (noName)
            status = "Type a name for what the Hum Eliminator has learned: the guitar it's for, or the room.";
        else if (!path)
        {
            status = badNameText("Names", fFields[kFieldHumProfileName], "< > : \" / \\ | ? *") + ".";
            statusColor = theme::bad;
        }
        else if (learnt < 99.5f)
        {
            char text[160];
            std::snprintf(text, sizeof(text), "Still learning (%d%%): turn the guitar every way, strings muted, until it's full, then Save.",
                          static_cast<int>(learnt));
            status = text;
            statusColor = theme::warn;
        }
        else if (fileExists(pathToUtf8(*path)))
        {
            status = "There's already a profile with this name: Save replaces it with what it has learned now.";
            statusColor = theme::warn;
        }
        else
            status = "Save keeps what the Hum Eliminator has learned now, to load again later (on another computer too, from the hum-profiles folder).";
        fontSize(12.0f);
        status = fitText(status, w - 48.0f);
        label(x + 24.0f, row, status.c_str(), statusColor, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(x + 24.0f, row + 22.0f,
              fitText("To retrain: press Learn, turn the guitar every way until the meter's full, and Save it again.", w - 48.0f).c_str(),
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(x + 24.0f, y + h - 42.0f,
              fitText("Default: loaded whenever the Hum Eliminator is switched on, in every project.",
                      w - 48.0f).c_str(),
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(x + 24.0f, y + h - 20.0f,
              fitText("Click a profile to load it. Stack adds what it has learned now: another pickup or room.",
                      w - 48.0f).c_str(),
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // An icon at another size than drawIcon()'s 18 px
    void drawSmallIcon(Icon icon, float cx, float cy, float scaleBy, const Color& color)
    {
        save();
        translate(cx, cy);
        scale(scaleBy, scaleBy);
        drawIcon(icon, 0.0f, 0.0f, color);
        restore();
    }

    // A button with an icon before its label
    void drawIconTextButton(const Rect& r, Icon icon, const char* str, bool on, const Color& onColor, Hit kind)
    {
        if (on)
            onSurface(r, onColor, 6.0f);
        else
            surface(r.x, r.y, r.w, r.h, 6.0f, Surface::Button, r.contains(fMouseX, fMouseY));
        const Color color = on ? onColor : theme::text;
        fontSize(13.0f);
        Rectangle<float> bounds;
        constexpr float iconW = 14.0f, gap = 8.0f;
        const float x = r.x + (r.w - iconW - gap - textBounds(0, 0, str, nullptr, bounds)) / 2;
        drawSmallIcon(icon, x + iconW / 2, r.y + r.h / 2, 0.8f, color);
        label(x + iconW + gap, r.y + r.h / 2, str, color, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        fHits.push_back({ r, kind, 0 });
    }

    void drawPaneOutline(const Rect& r)
    {
        beginPath();
        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 8.0f);
        strokeColor(theme::border);
        strokeWidth(1.0f);
        stroke();
    }

    // Manage Presets (owner, 2026-12-25, mockup 3): the folders, the presets of the one shown, and the picked preset
    void drawPresetsDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(800.0f, fWidth - 64.0f);
        const float h = std::min(520.0f, fHeight - 40.0f);
        const float x = std::round((fWidth - w) / 2), y = std::round((fHeight - h) / 2);
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        label(x + 20.0f, y + 29.0f, "Presets", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 14.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });
        const Rect search { close.x - 218.0f, y + 15.0f, 210.0f, 28.0f };
        drawTextField(search, kFieldPresetSearch, "Search all presets", true);
        fontSize(11.0f);
        label(x + 106.0f, y + 31.0f, fitText(shortenHomePath(pathToUtf8(presetsDir())), search.x - x - 124.0f).c_str(),
              theme::textFaint, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        const float top = y + 56.0f, paneH = h - 56.0f - 38.0f;
        const Rect folders { x + 16.0f, top, 184.0f, paneH };
        const Rect list { folders.x + folders.w + 12.0f, top, 212.0f, paneH };
        const Rect detail { list.x + list.w + 12.0f, top, x + w - 16.0f - list.x - list.w - 12.0f, paneH };

        // what's listed: the shown folder's presets, or what the search finds in all of them
        const std::string& query = fFields[kFieldPresetSearch];
        const bool searching = query.find_first_not_of(" \t") != std::string::npos;
        fPresetRows.clear();
        for (const bool builtin : { true, false })
            for (const PresetEntry& entry : builtin ? builtinPresets() : fPresetList)
                if (searching ? matchesWords(entry.name + " " + entry.folder, query)
                              : fPresetPlace == PresetPlace { builtin, entry.folder })
                    fPresetRows.push_back(entry);
        const auto listed = [&](const std::string& path) {
            return std::any_of(fPresetRows.begin(), fPresetRows.end(), [&](const PresetEntry& p) { return p.path == path; });
        };
        if (!listed(fPresetPick))
        {
            fPresetPick = fPresetRows.empty() ? std::string()
                        : listed(fChain.preset) ? fChain.preset : fPresetRows.front().path;
            fPresetShowPick = true;
        }

        drawPresetFolders(folders, searching);
        drawPresetList(list, searching);
        drawPresetDetail(detail);

        const std::string hint =
            !fLearnPreset.empty()
                ? "Press the footswitch that should load " + fileStem(fLearnPreset)
                      + " (a MIDI Program Change). Click again for none; Esc cancels."
            : !fPresetRenaming.empty() ? std::string("Type the new name and press Enter. Esc keeps the old one.")
            : fPresetNewFolder ? std::string("Type the folder's name and press Enter. Esc cancels.")
            : fPresetMoving ? "Click the folder to move " + fileStem(fPresetPick) + " to. Esc cancels."
            : !fToast.empty() ? fToast // (drawToast() leaves it to this dialog, which would cover it)
            : fSettings.touchMode ? std::string("Tap twice to load. Drag a preset sideways onto a folder to move it.")
                                  : std::string("Double-click loads. Drag a preset onto a folder to move it.");
        fontSize(11.0f);
        label(x + 20.0f, y + h - 19.0f, fitText(hint, w - 40.0f).c_str(),
              fPresetMoving || !fLearnPreset.empty() || hint == fToast ? theme::accent : theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        if (fDraggingPreset)
        {
            fontSize(13.0f);
            const std::string name = fitText(fileStem(fPressPreset), 200.0f);
            Rectangle<float> bounds;
            const Rect r { fMouseX + 12.0f, fMouseY + 6.0f, textBounds(0, 0, name.c_str(), nullptr, bounds) + 24.0f, 28.0f };
            fillRect(r.x, r.y, r.w, r.h, theme::popupFill, 6.0f);
            onSurface(r, theme::accent, 6.0f);
            label(r.x + 12.0f, r.y + r.h / 2, name.c_str(), theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
    }

    // The folders: the built-in presets' under Defaults, the user's under My presets, each with how many it holds
    void drawPresetFolders(const Rect& pane, bool searching)
    {
        drawPaneOutline(pane);
        fPresetFolderPane = pane;

        const auto count = [&](const PresetPlace& place) {
            const std::vector<PresetEntry>& presets = place.builtin ? builtinPresets() : fPresetList;
            return std::count_if(presets.begin(), presets.end(), [&](const PresetEntry& p) { return p.folder == place.folder; });
        };
        fPresetPlaces.clear();
        for (const PresetEntry& entry : builtinPresets())
            if (fPresetPlaces.empty() || fPresetPlaces.back().folder != entry.folder)
                fPresetPlaces.push_back({ true, entry.folder });
        const size_t own = fPresetPlaces.size();
        fPresetPlaces.push_back({ false, std::string() });
        for (const std::string& folder : fPresetFolders)
            fPresetPlaces.push_back({ false, folder });
        if (std::find(fPresetPlaces.begin(), fPresetPlaces.end(), fPresetPlace) == fPresetPlaces.end())
            fPresetPlace = fPresetPlaces[own]; // its folder is gone

        constexpr float rowH = 30.0f, headingH = 28.0f, dividerH = 11.0f, footH = 40.0f;
        const float listY = pane.y + 6.0f, listH = pane.h - 6.0f - footH;
        const auto rowTop = [&](size_t i) {
            return headingH + static_cast<float>(i) * rowH + (i >= own ? dividerH + headingH : 0.0f);
        };
        fPresetFolderMaxScroll = std::max(0.0f, rowTop(fPresetPlaces.size()) - listH);
        if (std::exchange(fPresetShowPlace, false))
        {
            const size_t at = std::find(fPresetPlaces.begin(), fPresetPlaces.end(), fPresetPlace) - fPresetPlaces.begin();
            if (rowTop(at) + rowH > fPresetFolderScroll + listH)
                fPresetFolderScroll = rowTop(at) + rowH - listH;
            else if (rowTop(at) < fPresetFolderScroll)
                fPresetFolderScroll = rowTop(at);
        }
        fPresetFolderScroll = std::clamp(fPresetFolderScroll, 0.0f, fPresetFolderMaxScroll);

        const bool scrolls = fPresetFolderMaxScroll > 0.0f;
        const float y0 = listY - fPresetFolderScroll;
        const bool inside = fMouseY >= listY && fMouseY < listY + listH;
        save();
        scissor(pane.x + 1.0f, listY, pane.w - 2.0f, listH);
        label(pane.x + 14.0f, y0 + headingH / 2 + 1.0f, kDefaultsTitle, theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawDivider(pane.x + 12.0f, y0 + rowTop(own) - headingH - dividerH / 2, pane.w - 24.0f);
        label(pane.x + 14.0f, y0 + rowTop(own) - headingH / 2 + 1.0f, "My presets", theme::textDim, 11.0f,
              ALIGN_LEFT | ALIGN_MIDDLE);
        for (size_t i = 0; i < fPresetPlaces.size(); ++i)
        {
            const PresetPlace& place = fPresetPlaces[i];
            const Rect r { pane.x + 6.0f, y0 + rowTop(i), pane.w - (scrolls ? 18.0f : 12.0f), rowH - 2.0f };
            if (r.y + r.h < listY || r.y > listY + listH)
                continue;
            const bool hover = inside && r.contains(fMouseX, fMouseY);
            const bool target = fDraggingPreset || fPresetMoving; // a preset is on its way to one of them
            const bool takes = !target || !place.builtin;
            if (place == fPresetPlace && !searching)
                fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.3f), 5.0f);
            else if (hover && takes)
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
            if (target && takes && hover)
                onSurface(r, theme::accent, 5.0f);
            const size_t slash = place.folder.rfind('/');
            const float depth = static_cast<float>(std::min<std::ptrdiff_t>(
                4, std::count(place.folder.begin(), place.folder.end(), '/')));
            const float ix = r.x + 8.0f + depth * 14.0f;
            const Color color = !takes ? theme::textFaint : theme::text;
            drawFolderIcon(ix, r.y, 16.0f, r.h, takes ? theme::textDim : theme::textFaint);
            const std::string n = std::to_string(count(place));
            label(r.x + r.w - 8.0f, r.y + r.h / 2, n.c_str(), theme::textDim, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            fontSize(13.0f);
            const std::string name = place.folder.empty() ? std::string(kPresetTopLevel)
                                   : slash == std::string::npos ? place.folder : place.folder.substr(slash + 1);
            label(ix + 23.0f, r.y + r.h / 2, fitText(name, r.x + r.w - 32.0f - ix - 23.0f).c_str(), color, 13.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            const float hitTop = std::max(r.y, listY), hitBottom = std::min(r.y + r.h, listY + listH);
            if (hitBottom > hitTop)
                fHits.push_back({ { r.x, hitTop, r.w, hitBottom - hitTop }, Hit::PresetPlace, static_cast<int>(i) });
        }
        restore();
        if (scrolls) // how far down it is (the wheel or a finger scrolls it)
        {
            const float thumb = std::max(24.0f, listH * listH / (listH + fPresetFolderMaxScroll));
            fillRect(pane.x + pane.w - 8.0f, listY + (listH - thumb) * fPresetFolderScroll / fPresetFolderMaxScroll, 3.0f,
                     thumb, theme::textDim.withAlpha(0.5f), 1.5f);
        }

        const Rect foot { pane.x + 6.0f, pane.y + pane.h - 34.0f, pane.w - 12.0f, 28.0f };
        if (fPresetNewFolder)
        {
            drawTextField(foot, kFieldPresetNewFolder, "Folder name");
        }
        else
        {
            const bool hover = foot.contains(fMouseX, fMouseY);
            if (hover)
                fillRect(foot.x, foot.y, foot.w, foot.h, theme::tileHover, 5.0f);
            const Color color = hover ? theme::text : theme::textDim;
            drawSmallIcon(Icon::NewFolder, foot.x + 16.0f, foot.y + foot.h / 2, 0.8f, color);
            label(foot.x + 31.0f, foot.y + foot.h / 2, "New folder", color, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            fHits.push_back({ foot, Hit::PresetNewFolder, 0 });
        }
    }

    // The presets: the open one in the highlight colour, a star on the default, the Program Change that loads one
    void drawPresetList(const Rect& pane, bool searching)
    {
        drawPaneOutline(pane);
        const float listX = pane.x + 6.0f, listY = pane.y + 6.0f, listH = pane.h - 12.0f;
        if (fPresetRows.empty())
        {
            const char* text = searching ? "No preset has that in its name or folder."
                             : fPresetList.empty() ? "No saved presets yet. Choose Save in the preset menu to keep a sound here."
                                                   : "Nothing in this folder yet. Drag presets onto it, or save one here.";
            fontSize(12.0f);
            textLineHeight(1.3f);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            fillColor(theme::textDim);
            textBox(pane.x + 14.0f, pane.y + 14.0f, pane.w - 28.0f, text, nullptr);
            textLineHeight(1.0f);
            drawListScrollBar(0.0f, 0.0f, 0.0f, 0.0f); // none
            // an empty folder can go
            const std::string& folder = fPresetPlace.folder;
            if (!searching && !fPresetPlace.builtin && !folder.empty()
                && std::none_of(fPresetFolders.begin(), fPresetFolders.end(),
                                [&](const std::string& f) { return f.starts_with(folder + "/"); }))
                drawIconTextButton({ pane.x + 14.0f, pane.y + pane.h - 44.0f, pane.w - 28.0f, 30.0f }, Icon::Trash,
                                   "Delete Folder", false, theme::bad, Hit::PresetDeleteFolder);
            return;
        }
        // a search says which folder each is in
        const float rowH = searching ? 46.0f : 34.0f;
        const float contentH = static_cast<float>(fPresetRows.size()) * rowH;
        if (std::exchange(fPresetShowPick, false))
        {
            const size_t at = std::find_if(fPresetRows.begin(), fPresetRows.end(),
                                           [&](const PresetEntry& row) { return row.path == fPresetPick; }) - fPresetRows.begin();
            const float rowTop = static_cast<float>(at) * rowH;
            if (rowTop < fListScroll)
                fListScroll = rowTop;
            else if (rowTop + rowH > fListScroll + listH)
                fListScroll = rowTop + rowH - listH;
        }
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        const bool scrolls = contentH > listH;
        const float listW = pane.w - 12.0f - (scrolls ? kListBarWidth : 0.0f);
        drawListScrollBar(listX + listW + 2.0f, listY, listH, contentH);

        const std::string startup = startupPreset(fSettings.defaultPreset);
        const bool inside = fMouseY >= listY && fMouseY < listY + listH;
        save();
        scissor(listX, listY, listW, listH);
        for (size_t i = 0; i < fPresetRows.size(); ++i)
        {
            const PresetEntry& row = fPresetRows[i];
            const Rect r { listX, listY + static_cast<float>(i) * rowH - fListScroll, listW, rowH - 2.0f };
            if (r.y + r.h < listY || r.y > listY + listH)
                continue;
            if (row.path == fPresetPick)
                fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.3f), 5.0f);
            else if (inside && r.contains(fMouseX, fMouseY) && !fDraggingPreset)
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
            const float cy = searching ? r.y + 15.0f : r.y + r.h / 2;
            float right = r.x + r.w - 9.0f;
            if (const int program = fSettings.programFor(row.path); program >= 0)
            {
                const std::string text = "PC " + std::to_string(program);
                fontSize(11.0f);
                Rectangle<float> bounds;
                label(right, cy, text.c_str(), theme::accent, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
                right -= textBounds(0, 0, text.c_str(), nullptr, bounds) + 8.0f;
            }
            if (row.path == startup)
            {
                drawFilledStar(right - 6.0f, cy, 6.5f, theme::accent);
                right -= 20.0f;
            }
            fontSize(13.0f);
            label(r.x + 10.0f, cy, fitText(row.name, right - r.x - 12.0f).c_str(),
                  row.path == fChain.preset ? theme::accent : theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            if (searching)
            {
                const std::string where = isBuiltinPreset(row.path) ? std::string(kDefaultsTitle) + "/" + row.folder
                                        : row.folder.empty() ? std::string(kPresetTopLevel) : row.folder;
                fontSize(10.0f);
                label(r.x + 10.0f, r.y + 33.0f, fitText(where, r.w - 20.0f).c_str(), theme::textDim, 10.0f,
                      ALIGN_LEFT | ALIGN_MIDDLE);
            }
            const float hitTop = std::max(r.y, listY), hitBottom = std::min(r.y + r.h, listY + listH);
            if (hitBottom > hitTop)
                fHits.push_back({ { r.x, hitTop, r.w, hitBottom - hitTop }, Hit::PresetRow, static_cast<int>(i) });
        }
        restore();
    }

    void drawFilledStar(float cx, float cy, float radius, const Color& color)
    {
        beginPath();
        for (int k = 0; k < 10; ++k)
        {
            const float a = static_cast<float>(M_PI) * (-0.5f + static_cast<float>(k) / 5.0f);
            const float r = k % 2 == 0 ? radius : radius * 0.42f;
            if (k == 0)
                moveTo(cx + r * std::cos(a), cy + r * std::sin(a));
            else
                lineTo(cx + r * std::cos(a), cy + r * std::sin(a));
        }
        closePath();
        fillColor(color);
        fill();
    }

    // The picked preset: its amp, its pedals and what can be done to it. Only its chain is read (readPresetFile()):
    // nothing is loaded, extracted or added to the user's libraries by looking
    void drawPresetDetail(const Rect& pane)
    {
        drawPaneOutline(pane);
        if (fPresetPick.empty())
        {
            label(pane.x + pane.w / 2, pane.y + pane.h / 2, "No preset picked", theme::textDim, 12.0f,
                  ALIGN_CENTER | ALIGN_MIDDLE);
            return;
        }
        if (fPresetPreviewPath != fPresetPick)
        {
            fPresetPreviewPath = fPresetPick;
            fPresetPreview = readPresetFile(fPresetPick);
        }
        const float left = pane.x + 14.0f, width = pane.w - 28.0f;
        const bool builtin = isBuiltinPreset(fPresetPick);

        // from the bottom up: what stays the same height; the amp's picture gets the rest
        const float footY = pane.y + pane.h - 36.0f;
        const float defaultY = footY - 29.0f;
        const float buttonsY = defaultY - 74.0f;
        const float pedalsY = buttonsY - 68.0f;
        const float nameY = pedalsY - 48.0f;
        const Rect picture { left, pane.y + 10.0f, width, nameY - pane.y - 16.0f };

        const std::vector<BlockState> none;
        const std::vector<BlockState>& blocks = fPresetPreview ? fPresetPreview->chain.blocks : none;
        const int amp = ampIn(blocks);
        const int main = amp >= 0 || blocks.empty() ? amp : 0;
        const auto drawGear = [&](const BlockState& block, const Rect& r) {
            const BlockDescriptor* type = BlockRegistry::builtin().find(block.typeId);
            const Led led = block.bypass ? Led::Off : Led::On;
            globalAlpha(block.bypass ? 0.35f : 1.0f);
            if (NanoImage* img = blockImage(block, true))
                drawBlockImage(*img, type, -1, r.x, r.y, r.w, r.h, 4.0f, false, led, -1, imageTitle(block),
                               block.config.value("path", std::string()), block.config.value("hash", std::string()));
            else
                drawBlockArt(type, r.x, r.y, r.w, r.h, false, fileLookKey(block), led);
            globalAlpha(1.0f);
        };
        if (main >= 0)
            drawGear(blocks[static_cast<size_t>(main)], picture);

        if (fPresetPick == fPresetRenaming)
        {
            drawTextField({ left - 4.0f, nameY - 3.0f, width + 8.0f, 27.0f }, kFieldPresetRename, "Preset name");
        }
        else
        {
            fontSize(15.0f);
            label(left, nameY + 10.0f, fitText(fileStem(fPresetPick), width).c_str(),
                  fPresetPick == fChain.preset ? theme::accent : theme::text, 15.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        // "5 pedals · Magnetar 5420 Combo Red II": the amp by its file's name, cabs not counted
        std::string about = "This file can't be read as a preset";
        if (fPresetPreview)
        {
            const auto pedals = std::count_if(blocks.begin(), blocks.end(), [&](const BlockState& block) {
                return block.typeId != kIrBlockDescriptor.typeId;
            }) - (amp >= 0 ? 1 : 0);
            about = blocks.empty() ? std::string("Empty")
                  : pedals == 0 ? std::string("No pedals") : std::to_string(pedals) + (pedals == 1 ? " pedal" : " pedals");
            if (amp >= 0)
                if (const std::string name = blockFileName(blocks[static_cast<size_t>(amp)]); !name.empty())
                    about += " · " + name;
        }
        fontSize(11.0f);
        label(left, nameY + 32.0f, fitText(about, width).c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        // the rest of the chain, in order, what's switched on first; the last place says how many don't fit
        std::vector<int> rest;
        for (int i = 0; i < static_cast<int>(blocks.size()); ++i)
            if (i != main)
                rest.push_back(i);
        std::stable_partition(rest.begin(), rest.end(), [&](int i) { return !blocks[static_cast<size_t>(i)].bypass; });
        constexpr float gap = 6.0f, cellH = 60.0f;
        constexpr int kCells = 6;
        const float cellW = (width - gap * (kCells - 1)) / kCells;
        const int shown = static_cast<int>(rest.size()) > kCells ? kCells - 1 : static_cast<int>(rest.size());
        for (int k = 0; k < shown + (shown < static_cast<int>(rest.size()) ? 1 : 0); ++k)
        {
            const Rect cell { left + static_cast<float>(k) * (cellW + gap), pedalsY, cellW, cellH };
            beginPath();
            roundedRect(cell.x + 0.5f, cell.y + 0.5f, cell.w - 1.0f, cell.h - 1.0f, 5.0f);
            strokeColor(theme::border);
            strokeWidth(1.0f);
            stroke();
            if (k < shown)
                drawGear(blocks[static_cast<size_t>(rest[static_cast<size_t>(k)])],
                         { cell.x + 4.0f, cell.y + 4.0f, cell.w - 8.0f, cell.h - 8.0f });
            else
                label(cell.x + cell.w / 2, cell.y + cell.h / 2,
                      ("+" + std::to_string(static_cast<int>(rest.size()) - shown)).c_str(), theme::textDim, 13.0f,
                      ALIGN_CENTER | ALIGN_MIDDLE);
        }

        const float half = (width - 8.0f) / 2;
        drawButton({ left, buttonsY, builtin ? width : half, 30.0f }, "Load", true, theme::accent, Hit::PresetLoad, 0);
        if (builtin)
        {
            fontSize(11.0f);
            label(left, buttonsY + 51.0f, fitText("Comes with Lunar Rig. Save As keeps your own copy.", width).c_str(),
                  theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        }
        else
        {
            const bool renaming = fPresetPick == fPresetRenaming, armed = fPresetPick == fPresetDeleteArmed;
            drawIconTextButton({ left + half + 8.0f, buttonsY, half, 30.0f }, Icon::Pencil, "Rename", renaming,
                               theme::accent, Hit::PresetRename);
            drawIconTextButton({ left, buttonsY + 36.0f, half, 30.0f }, Icon::Move, "Move…", fPresetMoving, theme::accent,
                               Hit::PresetMove);
            drawIconTextButton({ left + half + 8.0f, buttonsY + 36.0f, half, 30.0f }, Icon::Trash,
                               armed ? "Delete?" : "Delete", armed, theme::bad, Hit::PresetDelete);
        }

        // the default, a checkbox; the footswitch, what loads it
        const bool isDefault = fPresetPick == startupPreset(fSettings.defaultPreset);
        const Rect defaultRow { left - 4.0f, defaultY, width + 8.0f, 27.0f }, footRow { left - 4.0f, footY, width + 8.0f, 27.0f };
        for (const Rect& r : { defaultRow, footRow })
            if (r.contains(fMouseX, fMouseY))
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
        const float cy = defaultY + 13.5f, right = left + width;
        drawSmallIcon(Icon::Star, left + 8.0f, cy - 0.5f, 0.8f, theme::textDim);
        label(left + 24.0f, cy, "Start new instances with it", theme::text, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        beginPath();
        roundedRect(right - 16.5f, cy - 8.0f, 16.0f, 16.0f, 4.0f);
        if (isDefault)
        {
            fillColor(theme::accent.withAlpha(0.25f));
            fill();
        }
        strokeColor(isDefault ? theme::accent : theme::textDim);
        strokeWidth(1.0f);
        stroke();
        if (isDefault)
        {
            strokeColor(theme::accent);
            strokeWidth(1.6f);
            drawIconLines(right - 8.5f, cy, { { -4, 0 }, { -1.2f, 3 }, { 4, -3.2f } });
        }
        fHits.push_back({ defaultRow, Hit::PresetDefault, 0 });

        const int program = fSettings.programFor(fPresetPick);
        const bool learning = fPresetPick == fLearnPreset;
        const std::string pc = learning ? "Press it now…" : program >= 0 ? "PC " + std::to_string(program) : "None";
        drawSmallIcon(Icon::Footswitch, left + 8.0f, footY + 13.5f, 0.8f, theme::textDim);
        label(left + 24.0f, footY + 13.5f, "Footswitch", theme::text, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(right, footY + 13.5f, pc.c_str(), learning || program >= 0 ? theme::accent : theme::textDim, 12.0f,
              ALIGN_RIGHT | ALIGN_MIDDLE);
        fHits.push_back({ footRow, Hit::PresetProgram, 0 });
    }

    // ---- TONE3000 (owner, 2026-12-07; docs/Architecture.md, "TONE3000"). Their API terms and design guidelines,
    // followed: the entry where a block gets its tone (Add Block), a page saying what TONE3000 is before signing in,
    // the user's lists first after signing in, each tone with its image, title, gear, format and creator, the full
    // logo first and the T3K mark only in compact places, "Powered by TONE3000" with a link, downloads only when the
    // user picks a model, nothing of the catalogue kept but the models of blocks and their tone images.

    // Whether TONE3000 is shown: this build has a key, and it's on in Settings
    bool t3kEnabled() const { return t3k::available() && fSettings.tone3000; }

    // The service, made the first time it's needed: reading the sign-in may ask the system's keychain
    t3k::Service& t3kService()
    {
        if (!fT3k)
            fT3k = std::make_unique<t3k::Service>(makeTone3000Platform());
        return *fT3k;
    }

    // Where a block's tone came from, if it was loaded from TONE3000
    static std::optional<t3k::BlockOrigin> t3kOrigin(const BlockState& block)
    {
        return t3k::blockOrigin(block.config);
    }

    // A loaded block's tone image: kept beside its model when it was downloaded, else fetched again (memory only)
    // while the service is up
    NanoImage* toneImage(const BlockState& block)
    {
        const std::optional<t3k::BlockOrigin> origin = t3kOrigin(block);
        if (!origin || origin->imageUrl.empty())
            return nullptr;
        const std::filesystem::path file = t3k::toneImageFile(origin->modelId, origin->imageUrl);
        if (fImages.count(pathToUtf8(file)) != 0 || fileExists(pathToUtf8(file)))
            return image(pathToUtf8(file));
        return fT3k ? t3kImage(origin->imageUrl, file) : nullptr;
    }

    // An image from TONE3000 (a tone's, an avatar) by URL, decoded once it has come; kept in memory only
    NanoImage* t3kImage(const std::string& url, const std::filesystem::path& keepAs = {})
    {
        if (url.empty() || !fT3k)
            return nullptr;
        if (const auto it = fT3kImages.find(url); it != fT3kImages.end())
            return it->second->isValid() ? it->second.get() : nullptr;
        const std::string* bytes = fT3k->image(url, keepAs);
        if (bytes == nullptr)
            return nullptr;
        if (fT3kImages.size() >= t3k::Service::kMaxImages)
            fT3kImages.clear(); // they come back from the service's own cache, or the network
        auto img = std::make_unique<NanoImage>();
        loadImage(*img, reinterpret_cast<const uchar*>(bytes->data()), static_cast<uint>(bytes->size()));
        NanoImage* const result = img->isValid() ? img.get() : nullptr;
        fT3kImages.emplace(url, std::move(img));
        return result;
    }

    // TONE3000's full logo (or its T3K mark), unaltered, `h` high with its left edge at x and centred on cy; returns
    // its width
    float drawT3kLogo(float x, float cy, float h, bool mark)
    {
        if (!fT3kLogosTried)
        {
            fT3kLogosTried = true;
            loadImage(fT3kLogo, kTone3000Logo, kTone3000LogoSize);
            loadImage(fT3kMark, kTone3000Mark, kTone3000MarkSize);
        }
        NanoImage& img = mark ? fT3kMark : fT3kLogo;
        const Size<uint> size = img.getSize();
        if (!img.isValid() || size.getHeight() == 0)
        {
            label(x, cy, mark ? "T3K" : "TONE3000", theme::text, h, ALIGN_LEFT | ALIGN_MIDDLE);
            return h * (mark ? 2.0f : 5.0f);
        }
        const float w = h * static_cast<float>(size.getWidth()) / static_cast<float>(size.getHeight());
        beginPath();
        rect(x, cy - h / 2, w, h);
        fillPaint(imagePattern(x, cy - h / 2, w, h, 0.0f, img, 1.0f));
        fill();
        return w;
    }

    // An image filling a rounded rectangle (cropped to cover it)
    void drawCoverImage(NanoImage& img, float x, float y, float w, float h, float radius)
    {
        const Size<uint> size = img.getSize();
        if (size.getWidth() == 0 || size.getHeight() == 0)
            return;
        const float scale = std::max(w / size.getWidth(), h / size.getHeight());
        const float iw = size.getWidth() * scale, ih = size.getHeight() * scale;
        beginPath();
        roundedRect(x, y, w, h, radius);
        fillPaint(imagePattern(x + (w - iw) / 2, y + (h - ih) / 2, iw, ih, 0.0f, img, 1.0f));
        fill();
    }

    // A creator's avatar in a circle, or their initial while it loads (or if they have none)
    void drawAvatar(const std::string& url, const std::string& name, float cx, float cy, float r)
    {
        if (NanoImage* img = t3kImage(url))
        {
            const Size<uint> size = img->getSize();
            const float scale = 2 * r / std::max(1u, std::min(size.getWidth(), size.getHeight()));
            const float iw = size.getWidth() * scale, ih = size.getHeight() * scale;
            beginPath();
            circle(cx, cy, r);
            fillPaint(imagePattern(cx - iw / 2, cy - ih / 2, iw, ih, 0.0f, *img, 1.0f));
            fill();
            return;
        }
        beginPath();
        circle(cx, cy, r);
        NanoVG::fillColor(theme::tileHover);
        fill();
        const std::string initial = name.empty() ? std::string("?")
                                                 : std::string(1, static_cast<char>(std::toupper(
                                                       static_cast<unsigned char>(name[0]))));
        label(cx, cy, initial.c_str(), theme::textDim, r * 1.1f, ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // A link to a TONE3000 page (only https), drawn as text; returns its width
    float drawT3kLink(float x, float y, const std::string& text, const std::string& url, float size, int align)
    {
        fontSize(size);
        Rectangle<float> bounds;
        const float w = textBounds(0, 0, text.c_str(), nullptr, bounds);
        const float left = (align & ALIGN_RIGHT) ? x - w : (align & ALIGN_CENTER) ? x - w / 2 : x;
        const Rect r { left - 2.0f, y - size * 0.8f, w + 4.0f, size * 1.6f };
        const bool hover = r.contains(fMouseX, fMouseY);
        label(x, y, text.c_str(), hover ? theme::text : theme::accent.withAlpha(0.85f), size, align);
        fillRect(left, y + size * 0.62f, w, 1.0f, (hover ? theme::text : theme::accent).withAlpha(0.45f));
        if (url.starts_with("https://"))
        {
            fT3kLinks.push_back(url);
            fHits.push_back({ r, Hit::T3kLink, static_cast<int>(fT3kLinks.size()) - 1 });
        }
        return w;
    }

    // A button with the T3K mark before its text (the buttons that open TONE3000's library)
    void drawT3kButton(const Rect& r, const char* text, Hit hit, int index)
    {
        drawButton(r, "", false, theme::accent, hit, index);
        fontSize(13.0f);
        Rectangle<float> bounds;
        const float textW = textBounds(0, 0, text, nullptr, bounds);
        const float markH = 11.0f, markW = markH * 470.0f / 160.0f;
        const float left = r.x + (r.w - markW - 8.0f - textW) / 2;
        drawT3kLogo(left, r.y + r.h / 2, markH, true);
        label(left + markW + 8.0f, r.y + r.h / 2, text, theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
    }

    // Add Block's TONE3000 pane: the page before signing in, else the user's lists or a tone's details
    void openT3kPane()
    {
        t3k::Service& service = t3kService();
        fT3kPane = true;
        fT3kView = T3kView::List;
        fListScroll = 0.0f;
        fFields[kFieldSearch].clear();
        const BlockState* replaced = blockInSlot(fPreviewing ? fPreviewReplaceSlot : fReplaceSlot);
        if (replaced != nullptr && replaced->typeId == kIrBlockDescriptor.typeId)
            fT3kFormat = "ir";
        if (service.authState() == t3k::Service::AuthState::SignedIn && service.list(fT3kList).page == 0)
            service.loadList(fT3kList);
        repaint();
    }

    void openT3kTone(int64_t id)
    {
        fT3kPane = true;
        fT3kView = T3kView::Details;
        fT3kTone = id;
        fListScroll = 0.0f;
        fFields[kFieldSearch].clear();
        repaint();
    }

    // A block's tone, in Add Block (Replace Block), from its tile's or panel's TONE3000 mark
    void openBlockTone(int index)
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return;
        const std::optional<t3k::BlockOrigin> origin = t3kOrigin(fChain.blocks[index]);
        if (!origin)
            return;
        t3kService();
        openReplaceDialog(index);
        if (origin->format == "ir")
            fT3kFormat = "ir";
        openT3kTone(origin->toneId);
    }

    // A model picked in a tone's details: downloaded (unless it's here already), then heard in the chain
    void pickT3kModel(const t3k::Tone& tone, const t3k::Model& model, bool doubleClick)
    {
        const std::string key = "t3k:" + std::to_string(model.id);
        if (fPreviewing && fPickKey == key)
        {
            if (doubleClick)
                commitPreview();
            return;
        }
        if (fT3kPendingModel == model.id)
        {
            fT3kCommitPending = fT3kCommitPending || doubleClick;
            return;
        }
        fPickKey = key;
        fPickLabel = tone.title + (model.name.empty() || model.name == tone.title ? "" : " · " + model.name);
        fT3kPendingModel = model.id;
        fT3kCommitPending = doubleClick;
        t3kService().download(tone, model);
        repaint();
    }

    // Gets a block's model again (a preset or project from another computer, or a cleared cache): signing in first
    // through TONE3000's Load Tone page if needed
    void getT3kModel(int index)
    {
        if (index < 0 || index >= static_cast<int>(fChain.blocks.size()))
            return;
        const std::optional<t3k::BlockOrigin> origin = t3kOrigin(fChain.blocks[index]);
        if (!origin)
            return;
        t3k::Service& service = t3kService();
        if (service.authState() == t3k::Service::AuthState::SignedIn)
        {
            service.redownload(*origin);
            showToast("Getting " + origin->title + " from TONE3000…");
        }
        else
        {
            fT3kRedownload = origin;
            service.startFlow(t3k::Prompt::LoadTone, origin->format, origin->toneId);
            showToast("Sign in to TONE3000 in your browser to get " + origin->title + " again.");
        }
    }

    // What the service's jobs finished (uiIdle())
    void pollT3k()
    {
        if (!fT3k)
            return;
        if (fT3k->poll())
            repaint();
        for (t3k::Service::Event& event : fT3k->takeEvents())
        {
            using Kind = t3k::Service::Event::Kind;
            switch (event.kind)
            {
            case Kind::SignedIn:
                if (fT3kRedownload)
                {
                    fT3k->redownload(*std::exchange(fT3kRedownload, std::nullopt));
                    break;
                }
                fT3k->loadList(fT3kList);
                break;
            case Kind::Selected:
                if (fT3kRedownload && fT3kRedownload->toneId == event.toneId)
                {
                    fT3k->redownload(*std::exchange(fT3kRedownload, std::nullopt));
                    break;
                }
                if (fDialog != Dialog::AddBlock)
                    openDialog(Dialog::AddBlock);
                openT3kTone(event.toneId);
                break;
            case Kind::Downloaded:
                t3kDownloaded(event);
                break;
            case Kind::Failed:
                if (event.modelId == fT3kPendingModel)
                {
                    fT3kPendingModel = 0;
                    fT3kCommitPending = false;
                    fPickKey.clear();
                }
                showToast(event.message.empty() ? "TONE3000 didn't answer." : event.message);
                break;
            case Kind::SignedOut:
            case Kind::Message:
                fT3kRedownload.reset();
                if (!event.message.empty())
                    showToast(event.message);
                break;
            }
            repaint();
        }
    }

    // A model is here: the one picked in Add Block is heard in the chain; blocks missing it get it back
    void t3kDownloaded(const t3k::Service::Event& event)
    {
        nlohmann::json config = { { "path", event.path }, { "hash", event.hash },
                                  { t3k::kConfigKey, event.origin.toJson() } };
        const BlockDescriptor* type = event.origin.format == "ir" ? &kIrBlockDescriptor : &kNamBlockDescriptor;
        if (event.modelId == fT3kPendingModel)
        {
            fT3kPendingModel = 0;
            const bool commit = std::exchange(fT3kCommitPending, false);
            if (fDialog == Dialog::AddBlock && fPickKey == "t3k:" + std::to_string(event.modelId))
            {
                previewBlock(type, std::move(config));
                if (commit)
                    commitPreview();
                return;
            }
        }
        bool repaired = false;
        for (size_t i = 0; i < fChain.blocks.size(); ++i)
        {
            const BlockState& block = fChain.blocks[i];
            const std::optional<t3k::BlockOrigin> origin = t3kOrigin(block);
            const std::string path = block.config.value("path", std::string());
            if (!origin || origin->modelId != event.modelId || (!path.empty() && fileExists(path)))
                continue;
            if (!repaired)
                beginEdit();
            repaired = true;
            nlohmann::json& blockConfig = fChain.blocks[i].config;
            blockConfig["path"] = event.path;
            blockConfig["hash"] = event.hash;
        }
        if (repaired)
        {
            sendChain();
            showToast("Got " + event.origin.title + " from TONE3000");
        }
    }

    // Add Block's entry under the categories: TONE3000's full logo and "Browse tones"
    void drawT3kEntry(const Rect& r)
    {
        const bool searching = !fFields[kFieldSearch].empty();
        if (fT3kPane && !searching)
            fillRect(r.x, r.y, r.w, r.h, theme::accent.withAlpha(0.25f), 5.0f);
        else if (r.contains(fMouseX, fMouseY))
            fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
        beginPath();
        roundedRect(r.x + 0.5f, r.y + 0.5f, r.w - 1.0f, r.h - 1.0f, 5.0f);
        strokeColor(theme::border);
        strokeWidth(1.0f);
        stroke();
        drawT3kLogo(r.x + 10.0f, r.y + r.h * 0.36f, 17.0f, false);
        label(r.x + 10.0f, r.y + r.h * 0.74f, "Browse tones", theme::text, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        fHits.push_back({ r, Hit::T3kOpen, 0 });
    }

    void drawT3kPane(float x, float y, float w, float h)
    {
        t3k::Service& service = t3kService();
        if (service.authState() == t3k::Service::AuthState::Waiting)
            drawT3kWaiting(x, y, w, h);
        else if (service.authState() == t3k::Service::AuthState::SignedOut)
            drawT3kSplash(x, y, w, h);
        else if (fT3kView == T3kView::Details)
            drawT3kDetails(x, y, w, h);
        else
            drawT3kList(x, y, w, h);
    }

    // Before signing in: what TONE3000 is, and Continue (their guidelines' partner page; worded so it implies no
    // partnership, which their API terms rule out without their written approval)
    void drawT3kSplash(float x, float y, float w, float h)
    {
        surface(x, y, w, h, 8.0f, Surface::Item);
        const float cx = x + w / 2;
        float row = y + std::max(36.0f, h * 0.16f);
        const float logoH = 30.0f, logoW = logoH * 1050.0f / 160.0f;
        drawT3kLogo(cx - logoW / 2, row, logoH, false);
        row += 44.0f;
        const float textW = std::min(w - 48.0f, 460.0f);
        fontSize(14.0f);
        fillColor(theme::text);
        textAlign(ALIGN_CENTER | ALIGN_TOP);
        textBox(cx - textW / 2, row, textW,
                "Lunar Rig works with TONE3000 to give you access to a massive library of Neural Amp Modeler (NAM) "
                "captures and IRs of real analog gear, created by a global community of musicians.");
        row += 92.0f;
        drawButton({ cx - 70.0f, row, 140.0f, 32.0f }, "Continue", true, theme::accent, Hit::T3kContinue, 0);
        row += 56.0f;
        fontSize(11.0f);
        fillColor(theme::textDim);
        textAlign(ALIGN_CENTER | ALIGN_TOP);
        textBox(cx - textW / 2, row, textW,
                "TONE3000 opens in your browser: sign in or create a free account there and pick a tone. Lunar Rig keeps "
                "your sign-in in your system's keychain; sign out in Settings.");
        drawT3kPoweredBy(x, y, w, h);
    }

    // "Powered by TONE3000", with a link to it, along the pane's bottom edge
    void drawT3kPoweredBy(float x, float y, float w, float h)
    {
        drawT3kLink(x + w - 12.0f, y + h - 14.0f, "Powered by TONE3000", "https://www.tone3000.com", 11.0f,
                    ALIGN_RIGHT | ALIGN_MIDDLE);
    }

    void drawT3kWaiting(float x, float y, float w, float h)
    {
        surface(x, y, w, h, 8.0f, Surface::Item);
        const float cx = x + w / 2;
        float row = y + std::max(36.0f, h * 0.2f);
        const float logoH = 24.0f, logoW = logoH * 1050.0f / 160.0f;
        drawT3kLogo(cx - logoW / 2, row, logoH, false);
        row += 40.0f;
        label(cx, row, "Continue in your browser", theme::text, 16.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        row += 22.0f;
        const float textW = std::min(w - 48.0f, 460.0f);
        fontSize(12.0f);
        fillColor(theme::textDim);
        textAlign(ALIGN_CENTER | ALIGN_TOP);
        textBox(cx - textW / 2, row, textW,
                "TONE3000 has opened in your browser. Sign in there if it asks, and pick a tone: it comes back here "
                "by itself.");
        row += 56.0f;
        const bool hasUrl = !t3kService().flowUrl().empty();
        if (hasUrl)
            drawButton({ cx - 150.0f, row, 180.0f, 30.0f }, "Open the Page Again", false, theme::accent,
                       Hit::T3kOpenPage, 0);
        drawButton({ hasUrl ? cx + 38.0f : cx - 56.0f, row, 112.0f, 30.0f }, "Cancel", false, theme::accent,
                   Hit::T3kCancel, 0);
        drawT3kPoweredBy(x, y, w, h);
    }

    // The signed-in user's lists: their avatar and name, Browse TONE3000, the tabs, then the tones
    void drawT3kList(float x, float y, float w, float h)
    {
        t3k::Service& service = t3kService();
        // the header: the full logo, Browse TONE3000 (the Select flow, for NAM or IR), the user
        const float logoW = drawT3kLogo(x + 4.0f, y + 14.0f, 18.0f, false);
        float userW = 0.0f;
        if (const std::optional<t3k::User>& user = service.user())
        {
            fontSize(12.0f);
            Rectangle<float> bounds;
            const std::string name = "@" + user->username;
            const float nameW = textBounds(0, 0, name.c_str(), nullptr, bounds);
            const float right = x + w - 4.0f;
            drawAvatar(user->avatarUrl, user->username, right - nameW - 20.0f, y + 14.0f, 11.0f);
            drawT3kLink(right, y + 14.0f, name, user->url, 12.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            userW = nameW + 36.0f;
        }
        const float groupW = 44.0f + 4.0f + 40.0f + 8.0f + 164.0f;
        const float groupX = std::max(x + logoW + 16.0f, x + w - userW - 12.0f - groupW);
        const Rect formatNam { groupX, y, 44.0f, 28.0f };
        const Rect formatIr { formatNam.x + 48.0f, y, 40.0f, 28.0f };
        const Rect browse { formatIr.x + 48.0f, y, 164.0f, 28.0f };
        drawButton(formatNam, "NAM", fT3kFormat == "nam", theme::accent, Hit::T3kFormat, 0);
        drawButton(formatIr, "IR", fT3kFormat == "ir", theme::accent, Hit::T3kFormat, 1);
        drawT3kButton(browse, "Browse TONE3000", Hit::T3kBrowse, 0);

        // the tabs: the user's lists, then TONE3000's top ten
        const float tabsY = y + 38.0f;
        const float tabW = std::min(110.0f, (w + 4.0f) / t3k::kListCount - 4.0f);
        for (int i = 0; i < t3k::kListCount; ++i)
        {
            const auto list = static_cast<t3k::List>(i);
            drawButton({ x + i * (tabW + 4.0f), tabsY, tabW, 28.0f }, t3k::listLabel(list), list == fT3kList,
                       theme::accent, Hit::T3kTab, i);
        }

        // the tones
        const float listY = tabsY + 36.0f, listH = y + h - 24.0f - listY;
        const t3k::Service::ListState& state = service.list(fT3kList);
        if (state.page == 0 && !state.loading && state.error.empty())
            service.loadList(fT3kList);
        constexpr float rowH = 64.0f, gap = 6.0f;
        const int count = static_cast<int>(state.tones.size());
        const bool more = t3k::listPaged(fT3kList) && state.page < state.totalPages;
        const float contentH = count * (rowH + gap) + 40.0f;
        float listW = w;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            drawListScrollBar(x + listW + 4.0f, listY, listH, contentH);
        }
        save();
        scissor(x, listY, listW, listH);
        const bool inside = fMouseY >= listY && fMouseY < listY + listH;
        for (int i = 0; i < count; ++i)
        {
            const Rect r { x, listY + i * (rowH + gap) - fListScroll, listW, rowH };
            if (r.y + r.h < listY || r.y > listY + listH)
                continue;
            const t3k::Tone& tone = state.tones[static_cast<size_t>(i)];
            drawT3kToneRow(r, tone, inside && r.contains(fMouseX, fMouseY));
            const float top = std::max(r.y, listY), bottom = std::min(r.y + r.h, listY + listH);
            if (bottom > top)
                fHits.push_back({ { r.x, top, r.w, bottom - top }, Hit::T3kTone, i });
        }
        // under the tones: loading, the error, More, or a nudge to find more on TONE3000
        const float endY = listY + count * (rowH + gap) - fListScroll + 16.0f;
        if (state.loading)
            label(x + 8.0f, endY, "Loading…", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        else if (!state.error.empty())
        {
            fontSize(12.0f);
            const std::string error = fitText(state.error, listW - 120.0f);
            label(x + 8.0f, endY, error.c_str(), theme::bad, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            drawButton({ x + listW - 96.0f, endY - 14.0f, 96.0f, 28.0f }, "Try Again", false, theme::accent,
                       Hit::T3kRetry, 0);
        }
        else if (more)
            drawButton({ x, endY - 14.0f, 140.0f, 28.0f }, "More", false, theme::accent, Hit::T3kMore, 0);
        else
        {
            const char* empty = fT3kList == t3k::List::Favorited ? "No favorites yet."
                              : fT3kList == t3k::List::Created   ? "You haven't uploaded any tones."
                              : fT3kList == t3k::List::Downloaded ? "Nothing downloaded yet."
                                                                   : "Nothing here right now.";
            float lx = x + 8.0f;
            if (count == 0)
            {
                label(lx, endY, empty, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                fontSize(13.0f);
                Rectangle<float> bounds;
                lx += textBounds(0, 0, empty, nullptr, bounds) + 8.0f;
            }
            drawT3kLink(lx, endY, "Discover more tones on TONE3000", "https://www.tone3000.com", 13.0f,
                        ALIGN_LEFT | ALIGN_MIDDLE);
        }
        restore();
        drawT3kPoweredBy(x, y, w, h + 6.0f);
    }

    // A tone in a list: its image, title, gear and format, and its creator with their avatar; the T3K mark on the
    // right says where it's from. Formats Lunar Rig can't play are dimmed.
    void drawT3kToneRow(const Rect& r, const t3k::Tone& tone, bool hover)
    {
        surface(r.x, r.y, r.w, r.h, 8.0f, Surface::Item, hover);
        const bool playable = t3k::playableFormat(tone.format);
        if (!playable)
            globalAlpha(0.45f);
        const float thumb = r.h - 12.0f;
        if (NanoImage* img = t3kImage(tone.image()))
            drawCoverImage(*img, r.x + 6.0f, r.y + 6.0f, thumb, thumb, 5.0f);
        else
            fillRect(r.x + 6.0f, r.y + 6.0f, thumb, thumb, theme::tile, 5.0f);
        const float textX = r.x + thumb + 18.0f;
        const float markW = 12.0f * 470.0f / 160.0f;
        const float textW = r.x + r.w - textX - markW - 24.0f;
        fontSize(14.0f);
        const std::string title = fitText(tone.title, textW);
        label(textX, r.y + 15.0f, title.c_str(), theme::text, 14.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        std::string kind = t3k::gearLabel(tone.gear) + "  ·  " + t3k::formatLabel(tone.format);
        if (!playable)
            kind += "  ·  Lunar Rig plays NAM and IR";
        fontSize(11.0f);
        kind = fitText(kind, textW);
        label(textX, r.y + 32.0f, kind.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawAvatar(tone.user.avatarUrl, tone.user.username, textX + 7.0f, r.y + 49.0f, 7.0f);
        fontSize(11.0f);
        const std::string creator = fitText(tone.user.name(), textW - 20.0f);
        label(textX + 20.0f, r.y + 49.0f, creator.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        globalAlpha(1.0f);
        drawT3kLogo(r.x + r.w - 12.0f - markW, r.y + r.h / 2, 12.0f, true);
    }

    // A tone's details: image, title, gear, format, creator, licence, description, and its models to pick from
    void drawT3kDetails(float x, float y, float w, float h)
    {
        t3k::Service& service = t3kService();
        const t3k::Service::ToneState& state = service.tone(fT3kTone);
        drawButton({ x, y, 80.0f, 28.0f }, "‹ Back", false, theme::accent, Hit::T3kBack, 0);
        const float markW = 14.0f * 470.0f / 160.0f;
        drawT3kLogo(x + w - 4.0f - markW, y + 14.0f, 14.0f, true);
        if (!state.tone)
        {
            if (!state.error.empty())
            {
                const char* why = state.status == 404 ? "This tone isn't on TONE3000 any more."
                                : state.status == 403 ? "This tone is private on TONE3000."
                                                      : state.error.c_str();
                label(x + 4.0f, y + 56.0f, why, theme::bad, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                drawButton({ x, y + 74.0f, 96.0f, 28.0f }, "Try Again", false, theme::accent, Hit::T3kRetry, 0);
            }
            else
                label(x + 4.0f, y + 56.0f, "Loading…", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            drawT3kPoweredBy(x, y, w, h);
            return;
        }
        const t3k::Tone& tone = *state.tone;

        // the image and what the tone is
        const float top = y + 40.0f, imageS = std::min(150.0f, h * 0.36f);
        if (NanoImage* img = t3kImage(tone.image()))
            drawCoverImage(*img, x, top, imageS, imageS, 8.0f);
        else
            fillRect(x, top, imageS, imageS, theme::tile, 8.0f);
        const float textX = x + imageS + 16.0f, textW = x + w - textX;
        fontSize(18.0f);
        const std::string title = fitText(tone.title, textW);
        label(textX, top + 12.0f, title.c_str(), theme::text, 18.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        std::string kind = t3k::gearLabel(tone.gear) + "  ·  " + t3k::formatLabel(tone.format);
        if (!tone.makes.empty())
            kind += "  ·  " + tone.makes.front();
        fontSize(12.0f);
        kind = fitText(kind, textW);
        label(textX, top + 36.0f, kind.c_str(), theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawAvatar(tone.user.avatarUrl, tone.user.username, textX + 9.0f, top + 60.0f, 9.0f);
        const float creatorW = drawT3kLink(textX + 24.0f, top + 60.0f, tone.user.name(), tone.user.url, 12.0f,
                                           ALIGN_LEFT | ALIGN_MIDDLE);
        if (!tone.license.empty())
        {
            const std::string license = "License: " + t3k::licenseLabel(tone.license);
            label(textX + 24.0f + creatorW + 16.0f, top + 60.0f, license.c_str(), theme::textDim, 11.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
        }
        drawT3kLink(textX, top + 84.0f, "View on TONE3000", tone.url, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        if (!tone.description.empty())
        {
            // as much of it as fits beside the image
            save();
            scissor(textX, top + 98.0f, textW, std::max(0.0f, imageS - 98.0f));
            fontSize(11.0f);
            fillColor(theme::textDim);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            textBox(textX, top + 100.0f, textW, tone.description.c_str());
            restore();
        }

        // the models: which architecture (NAM), then the list
        float row = top + imageS + 14.0f;
        if (!t3k::playableFormat(tone.format))
        {
            label(x + 4.0f, row + 14.0f, (t3k::formatLabel(tone.format) + " tones don't play in Lunar Rig: it plays NAM "
                                          "models and IRs.").c_str(),
                  theme::warn, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            drawT3kPoweredBy(x, y, w, h);
            return;
        }
        const std::vector<std::string> architectures = t3k::architecturesOf(tone);
        if (architectures.size() > 1)
        {
            float ax = x;
            for (size_t i = 0; i < architectures.size(); ++i)
            {
                drawButton({ ax, row, 76.0f, 26.0f }, t3k::architectureLabel(architectures[i]).c_str(),
                           architectures[i] == state.architecture, theme::accent, Hit::T3kArch, static_cast<int>(i));
                ax += 82.0f;
            }
            label(ax + 6.0f, row + 13.0f, "Pick a model to hear it; double-click to add it", theme::textDim, 11.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            row += 34.0f;
        }
        const float listY = row, listH = y + h - 24.0f - listY;
        constexpr float modelH = 30.0f;
        const int count = static_cast<int>(state.models.size());
        const float contentH = count * modelH;
        float listW = w;
        fListScroll = std::clamp(fListScroll, 0.0f, std::max(0.0f, contentH - listH));
        if (contentH > listH)
        {
            listW -= kListBarWidth + 4.0f;
            drawListScrollBar(x + listW + 4.0f, listY, listH, contentH);
        }
        if (count == 0)
            label(x + 4.0f, listY + 14.0f,
                  state.modelsLoading ? "Loading…" : !state.error.empty() ? state.error.c_str() : "No models.",
                  state.error.empty() ? theme::textDim : theme::bad, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        save();
        scissor(x, listY, listW, std::max(0.0f, listH));
        for (int i = 0; i < count; ++i)
        {
            const t3k::Model& model = state.models[static_cast<size_t>(i)];
            const Rect r { x, listY + i * modelH - fListScroll, listW, modelH - 2.0f };
            if (r.y + r.h < listY || r.y > listY + listH)
                continue;
            const bool hover = fMouseY >= listY && fMouseY < listY + listH && r.contains(fMouseX, fMouseY);
            if (fPickKey == "t3k:" + std::to_string(model.id))
                drawPickOutline(r, 5.0f);
            else if (hover)
                fillRect(r.x, r.y, r.w, r.h, theme::tileHover, 5.0f);
            std::string right = service.downloading(model.id) ? "Downloading…"
                              : model.size.empty() || model.size == "custom" ? std::string()
                                                                              : model.size;
            if (!right.empty() && right != "Downloading…")
                right[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(right[0])));
            fontSize(13.0f);
            const std::string name = fitText(model.name.empty() ? tone.title : model.name, r.w - 130.0f);
            label(r.x + 10.0f, r.y + r.h / 2, name.c_str(), theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            label(r.x + r.w - 10.0f, r.y + r.h / 2, right.c_str(), theme::textDim, 11.0f, ALIGN_RIGHT | ALIGN_MIDDLE);
            const float hitTop = std::max(r.y, listY), hitBottom = std::min(r.y + r.h, listY + listH);
            if (hitBottom > hitTop)
                fHits.push_back({ { r.x, hitTop, r.w, hitBottom - hitTop }, Hit::T3kModel, i });
        }
        restore();
        drawT3kPoweredBy(x, y, w, h + 6.0f);
    }

    // A small T3K mark on a dark backing, bottom right of a block's image: where its tone came from
    void drawT3kBadge(float right, float bottom, float h)
    {
        const float w = h * 470.0f / 160.0f;
        fillRect(right - w - 8.0f, bottom - h - 6.0f, w + 8.0f, h + 6.0f, Color(0, 0, 0, 0.75f), 3.0f);
        drawT3kLogo(right - w - 4.0f, bottom - h / 2 - 3.0f, h, true);
    }

    void drawSettingsDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = std::min(800.0f, fWidth - 64.0f);
        const float h = std::min(t3k::available() ? 696.0f : 656.0f, fHeight - 24.0f);
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        surface(x, y, w, h, 12.0f, Surface::Popup);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        label(x + 20.0f, y + 26.0f, "Settings", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        const float labelX = x + 24.0f;
        const float controlX = x + 220.0f;
        const float controlW = x + w - 24.0f - controlX;
        float row = y + 64.0f;
        // closer together in a low window, so the last row stays above the buttons at the foot
        const float rowH = std::min(40.0f, (h - 64.0f - 28.0f - 44.0f) / (t3k::available() ? 13.0f : 12.0f));
        auto rowLabel = [&](const char* text) {
            label(labelX, row + 14.0f, text, theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        };

        rowLabel("NAM folder");
        drawTextField({ controlX, row, controlW - 96.0f, 28.0f }, kFieldNamDir, "Not set");
        drawButton({ controlX + controlW - 88.0f, row, 88.0f, 28.0f }, "Choose…", false, theme::accent,
                   Hit::SettingsChoose, kFieldNamDir);
        row += rowH;

        rowLabel("IR folder");
        drawTextField({ controlX, row, controlW - 96.0f, 28.0f }, kFieldIrDir, "Not set");
        drawButton({ controlX + controlW - 88.0f, row, 88.0f, 28.0f }, "Choose…", false, theme::accent,
                   Hit::SettingsChoose, kFieldIrDir);
        row += rowH;

        rowLabel("Library");
        drawButton({ controlX, row, 88.0f, 28.0f }, "Rescan", false, theme::accent, Hit::LibraryRescan, 0);
        char status[96];
        if (fScanning)
            std::snprintf(status, sizeof(status), "Scanning…");
        else if (showsRescanNote())
            std::snprintf(status, sizeof(status), "%s", fRescanNote.c_str());
        else if (const size_t models = fNamLibrary.size() - std::min(fNamLibrary.size(), builtinNamEntries().size()); true)
            std::snprintf(status, sizeof(status), "%zu NAM model%s, %zu IR%s, %zu favorite%s", models,
                          models == 1 ? "" : "s", fIrLibrary.size(), fIrLibrary.size() == 1 ? "" : "s",
                          fSettings.favorites.size(), fSettings.favorites.size() == 1 ? "" : "s");
        label(controlX + 100.0f, row + 14.0f, status, theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        // What the fretboard shows: the instrument, then its tuning, from the list or string by string
        rowLabel("Instrument");
        const Instrument& played = instrumentNamed(fSettings.instrument);
        for (size_t i = 0; i < instruments().size(); ++i)
            drawButton({ controlX + static_cast<float>(i) * 114.0f, row, 108.0f, 28.0f }, instruments()[i].name,
                       &instruments()[i] == &played, theme::accent, Hit::SettingsInstrument, static_cast<int>(i));
        row += rowH;

        rowLabel("Tuning");
        const OpenStrings& strings = fSettings.openStrings();
        drawDropdown({ controlX, row, 142.0f, 28.0f }, tuningName(played, strings).c_str(), Hit::SettingsTuning, 0);
        const float stringStep = std::min(64.0f, (controlW - 150.0f + 4.0f) / static_cast<float>(strings.size()));
        for (size_t s = 0; s < strings.size(); ++s)
            drawStepper({ controlX + 150.0f + static_cast<float>(s) * stringStep, row, stringStep - 4.0f, 28.0f },
                        noteClass(strings[s]), Hit::SettingsString, static_cast<int>(2 * s), 17.0f);
        row += rowH;

        rowLabel("Default A2 size");
        drawButton({ controlX, row, 72.0f, 28.0f }, "Full", !fSettings.a2Lite, theme::accent, Hit::SettingsA2, 0);
        drawButton({ controlX + 78.0f, row, 72.0f, 28.0f }, "Lite", fSettings.a2Lite, theme::accent,
                   Hit::SettingsA2, 1);
        label(controlX + 166.0f, row + 14.0f, "for new NAM blocks; each block can override it", theme::textDim,
              11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        rowLabel("Normalize new blocks");
        drawButton({ controlX, row, 72.0f, 28.0f }, fSettings.normalize ? "On" : "Off", fSettings.normalize,
                   theme::accent, Hit::SettingsNormalize, 0);
        label(controlX + 88.0f, row + 14.0f, "loudness normalization for new NAM and IR blocks", theme::textDim, 11.0f,
              ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        // The levels normalized blocks are brought to (owner, 2026-11-25), 1 dB a click: each name right beside its own
        // stepper, and the defaults spelled out (owner, 2026-12-25: hard to read at a glance)
        rowLabel("Normalized levels");
        const auto levelText = [](float value) {
            char text[16];
            std::snprintf(text, sizeof(text), value > 0.0f ? "+%.0f dB" : value < 0.0f ? "−%.0f dB" : "%.0f dB",
                          static_cast<double>(std::abs(value)));
            return std::string(text);
        };
        label(controlX, row + 14.0f, "NAM", theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawStepper({ controlX + 42.0f, row, 124.0f, 28.0f }, levelText(fSettings.namLevel).c_str(),
                    Hit::SettingsLevel, 0);
        label(controlX + 194.0f, row + 14.0f, "IR", theme::text, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        drawStepper({ controlX + 216.0f, row, 124.0f, 28.0f }, levelText(fSettings.irLevel).c_str(),
                    Hit::SettingsLevel, 2);
        const Settings defaults;
        label(controlX + 356.0f, row + 14.0f,
              ("defaults: NAM " + levelText(defaults.namLevel) + ", IR " + levelText(defaults.irLevel)).c_str(),
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        rowLabel("Multi-core splits");
        drawButton({ controlX, row, 72.0f, 28.0f }, fSettings.parallel ? "On" : "Off", fSettings.parallel,
                   theme::accent, Hit::SettingsParallel, 0);
        label(controlX + 88.0f, row + 14.0f, "run the second branch of a split on another core", theme::textDim,
              11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        rowLabel("Export with files");
        drawButton({ controlX, row, 72.0f, 28.0f }, fSettings.embedFiles ? "On" : "Off", fSettings.embedFiles,
                   theme::accent, Hit::SettingsEmbed, 0);
        label(controlX + 88.0f, row + 14.0f, "exported presets carry their models, IRs and images", theme::textDim,
              11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        rowLabel("Touch mode");
        drawButton({ controlX, row, 72.0f, 28.0f }, fSettings.touchMode ? "On" : "Off", fSettings.touchMode,
                   theme::accent, Hit::SettingsTouch, 0);
        label(controlX + 88.0f, row + 14.0f, "for touchscreens: hold for right-click or help, drag to scroll",
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        row += rowH;

        // TONE3000 (owner, 2026-12-07): on or off, the account, and "Powered by TONE3000"
        if (t3k::available())
        {
            rowLabel("TONE3000");
            drawButton({ controlX, row, 72.0f, 28.0f }, fSettings.tone3000 ? "On" : "Off", fSettings.tone3000,
                       theme::accent, Hit::SettingsTone3000, 0);
            float cx = controlX + 88.0f;
            if (fSettings.tone3000)
            {
                t3k::Service& service = t3kService();
                if (service.authState() == t3k::Service::AuthState::SignedIn)
                {
                    const std::optional<t3k::User>& user = service.user();
                    const std::string who = user ? "Signed in as @" + user->username : std::string("Signed in");
                    if (user)
                    {
                        drawAvatar(user->avatarUrl, user->username, cx + 10.0f, row + 14.0f, 10.0f);
                        cx += 26.0f;
                    }
                    label(cx, row + 14.0f, who.c_str(), theme::text, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                    fontSize(12.0f);
                    Rectangle<float> bounds;
                    cx += textBounds(0, 0, who.c_str(), nullptr, bounds) + 12.0f;
                    drawButton({ cx, row, 92.0f, 28.0f }, "Sign Out", false, theme::accent, Hit::T3kSignOut, 0);
                }
                else if (service.authState() == t3k::Service::AuthState::Waiting)
                {
                    label(cx, row + 14.0f, "Waiting for your browser…", theme::textDim, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                    drawButton({ cx + 180.0f, row, 80.0f, 28.0f }, "Cancel", false, theme::accent, Hit::T3kCancel, 0);
                }
                else
                    drawButton({ cx, row, 92.0f, 28.0f }, "Sign In…", false, theme::accent, Hit::T3kSignIn, 0);
            }
            else
                label(cx, row + 14.0f, "tones from TONE3000 in Add Block", theme::textDim, 11.0f,
                      ALIGN_LEFT | ALIGN_MIDDLE);
            drawT3kLink(x + w - 24.0f, row + 14.0f, "Powered by TONE3000", "https://www.tone3000.com", 11.0f,
                        ALIGN_RIGHT | ALIGN_MIDDLE);
            row += rowH;
        }

        // The base (owner, 2026-12-28), then a colour theme: six to a row, each with its colours in that base along the
        // bottom edge (owner, 2026-11-08)
        rowLabel("Theme");
        const ink::Base shownBase = ink::baseNamed(fSettings.themeBase);
        for (size_t b = 0; b < ink::kBaseNames.size(); ++b)
            drawButton({ controlX + static_cast<float>(b) * 94.0f, row, 88.0f, 28.0f }, ink::kBaseNames[b].data(),
                       shownBase == static_cast<ink::Base>(b), theme::accent, Hit::SettingsBase, static_cast<int>(b));
        row += rowH;
        rowLabel("Color");
        const auto& looks = ink::themes();
        constexpr int perRow = 6;
        const float chipStep = std::floor(std::min(100.0f, controlW / perRow));
        for (size_t t = 0; t < looks.size(); ++t)
        {
            const int column = static_cast<int>(t) % perRow;
            if (t > 0 && column == 0)
                row += 36.0f;
            const std::string name(looks[t].name);
            const Rect chip { controlX + column * chipStep, row, chipStep - 6.0f, 28.0f };
            drawButton(chip, name.c_str(), name == ink::themeNamed(fSettings.theme).name, theme::accent,
                       Hit::SettingsTheme, static_cast<int>(t));
            const std::vector<ink::Rgb> colors = ink::lookOf(looks[t], shownBase).colors;
            const float segment = (chip.w - 12.0f) / static_cast<float>(colors.size());
            for (size_t c = 0; c < colors.size(); ++c)
            {
                beginPath();
                rect(chip.x + 6.0f + segment * static_cast<float>(c), chip.y + chip.h - 5.0f, segment, 2.0f);
                NanoVG::fillColor(toColor(theme::isLight() ? colors[c] : ink::lighten(colors[c]))); // the plain colour, even the highlight's
                fill();
            }
        }
        row += rowH;

        label(x + 24.0f, y + h - 18.0f, shortenHomePath(pathToUtf8(Settings::defaultPath())).c_str(), theme::textDim, 10.0f,
              ALIGN_LEFT | ALIGN_MIDDLE);
        drawButton({ x + w - 24.0f - 128.0f, y + h - 34.0f, 128.0f, 24.0f }, "About Lunar Rig", false, theme::accent,
                   Hit::OpenAbout, 0);
        drawButton({ x + w - 24.0f - 128.0f - 8.0f - 96.0f, y + h - 34.0f, 96.0f, 24.0f }, "Take the Tour", false,
                   theme::accent, Hit::OpenTour, 0);
    }

    // The tour (owner, 2026-12-26: "very basic and quick"): one card a step, beside what it's about, which stays lit
    // while the rest of the window is darkened. Nothing under it can be clicked. Keep it short: one card, no scrolling,
    // in the smallest window too.
    void drawTour()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });

        // what the step points at (none for the folders)
        Rect target {};
        if (fTourStep == kTourPresets)
            target = fTourPresetArea;
        else if (fTourStep == kTourTools)
            target = fTourToolsArea;
        else if (fTourStep == kTourPedals)
            target = fTourPedalsArea;
        else if (fTourStep == kTourChain)
        {
            const float right = std::min(chainRight(), fWidth - 16.0f);
            target = { 16.0f, kChainTop, std::max(kTileSize, right - 16.0f), fLayout.height };
        }
        const bool pointing = target.w > 0.0f;
        if (pointing)
            target = { target.x - 6.0f, target.y - 6.0f, target.w + 12.0f, target.h + 12.0f };

        beginPath();
        rect(0, 0, fWidth, fHeight);
        if (pointing)
        {
            roundedRect(target.x, target.y, target.w, target.h, 10.0f);
            pathWinding(CW); // a hole
        }
        fillColor(theme::overlay);
        fill();
        if (pointing)
        {
            beginPath();
            roundedRect(target.x, target.y, target.w, target.h, 10.0f);
            strokeColor(theme::accent);
            strokeWidth(1.5f);
            stroke();
        }

        constexpr float kHeights[kTourSteps] = { 344.0f, 272.0f, 390.0f, 234.0f, 314.0f };
        const float w = 560.0f, h = kHeights[fTourStep];
        float x = (fWidth - w) / 2, y = (fHeight - h) / 2;
        if (pointing)
        {
            // under what it points at, or over it (the bottom bar)
            x = std::clamp(target.x + target.w / 2 - w / 2, 16.0f, fWidth - w - 16.0f);
            y = target.y + target.h + 14.0f;
            if (y + h > fHeight - 8.0f)
                y = target.y > fHeight / 2 ? target.y - 14.0f - h : fHeight - 8.0f - h;
        }
        surface(x, y, w, h, 12.0f, Surface::Popup);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });

        const float left = x + 24.0f, textW = w - 48.0f;
        static constexpr const char* kTitles[kTourSteps] = { "Welcome to Lunar Rig", "Presets", "Build your signal chain",
                                                             "Tuner, looper and metronome", "Always there: Hum Eliminator and Retune" };
        label(left, y + 30.0f, kTitles[fTourStep], theme::accent, 17.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        float row = y + 54.0f;
        // a paragraph from `row`, which moves below it
        auto paragraph = [&](const char* str, const Color& color, float indent = 0.0f) {
            fontSize(12.5f);
            textLineHeight(1.3f);
            textAlign(ALIGN_LEFT | ALIGN_TOP);
            fillColor(color);
            textBox(left + indent, row, textW - indent, str);
            float bounds[4] = {};
            textBoxBounds(left + indent, row, textW - indent, str, nullptr, bounds);
            textLineHeight(1.0f);
            row = bounds[3] + 10.0f;
        };
        // one with an icon before it
        auto item = [&](Icon icon, const char* str) {
            drawIcon(icon, left + 12.0f, row + 11.0f, theme::accent);
            paragraph(str, theme::text, 38.0f);
        };

        switch (fTourStep)
        {
        case kTourFolders:
            paragraph("Lunar Rig plays NAM models, captures of real amps and pedals, and IRs, captures of speaker cabinets. "
                      "Where do you keep yours?", theme::text);
            row += 4.0f;
            for (const bool nam : { true, false })
            {
                const Field field = nam ? kFieldNamDir : kFieldIrDir;
                label(left, row + 14.0f, nam ? "NAM folder" : "IR folder", theme::textDim, 13.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                drawTextField({ left + 96.0f, row, textW - 96.0f - 96.0f, 28.0f }, field, "Not set");
                const bool set = !(nam ? fSettings.namDir : fSettings.irDir).empty();
                drawButton({ left + textW - 88.0f, row, 88.0f, 28.0f }, "Choose…", !set, theme::accent,
                           Hit::SettingsChoose, field);
                row += 30.0f;
                const size_t own = nam ? fNamLibrary.size() - std::min(fNamLibrary.size(), builtinNamEntries().size())
                                       : fIrLibrary.size();
                const std::string found = !set ? "" : fScanning ? "Scanning…"
                    : std::to_string(own) + (nam ? " NAM model" : " IR") + (own == 1 ? "" : "s") + " found";
                label(left + 96.0f, row + 9.0f, found.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
                row += 22.0f;
            }
            row += 4.0f;
            paragraph("Folders inside them and zip files are listed too. None yet? A few amps are built in, and you can "
                      "set these later in Settings.", theme::textDim);
            break;
        case kTourPresets:
            paragraph("A preset is a whole sound: every block in the chain and how it's set. Click the name to open one, "
                      "save your own or manage them; the arrows step to the next or previous one.", theme::text);
            paragraph("The ones under Defaults are ready to play. Change one as you like: it's saved as a new preset, so "
                      "the original stays as it is.", theme::textDim);
            break;
        case kTourChain:
            paragraph("Your guitar goes through these blocks from left to right. A usual order:", theme::text);
            drawTourOrder(left, row, textW);
            row += 42.0f;
            paragraph("The + at the end adds a block. Click a block to see its controls, drag it to move it. Point "
                      "between two blocks for two more buttons:", theme::text);
            drawInsertButton(left + 12.0f, row + 11.0f, false);
            paragraph("Insert a block right there.", theme::text, 38.0f);
            drawSplitGapButton(left + 12.0f, row + 11.0f, false);
            paragraph("Split the path in two, to run two amps side by side, for example.", theme::text, 38.0f);
            drawWarningSign(left + 12.0f, row + 11.0f, 8.0f);
            paragraph("Some NAM models capture the amp and its speaker, others only the amp, which needs an IR after it. "
                      "This sign on a model warns you when one is missing. The built-in amps need no IR.", theme::text, 38.0f);
            break;
        case kTourTools:
            item(Icon::Metronome, "Metronome: the icon turns it on and off, the arrow beside it opens its page.");
            item(Icon::Loop, "Looper: record a loop and layer over it. It keeps playing when you change presets.");
            item(Icon::TuningFork, "Tuner: opens in place of the chain. Click it again to go back to playing.");
            break;
        case kTourPedals:
            paragraph("These two pedals aren't part of a preset. They're here whatever you load, and stay as you set "
                      "them.", theme::text);
            item(Icon::Hum, "Hum Eliminator: learns the hum and buzz of your pickups and takes it out. Click its icon to "
                            "turn it on, then mute the strings and turn the guitar about while it learns.");
            item(Icon::Retune, "Retune: shifts your guitar up or down in semitones, so you can play in another tuning "
                               "without touching the pegs.");
            break;
        default:
            break;
        }

        // the steps as dots, and the buttons
        const float by = y + h - 46.0f;
        const bool last = fTourStep + 1 == kTourSteps;
        if (!last)
            drawButton({ left, by, 96.0f, 30.0f }, "Skip Tour", false, theme::accent, Hit::DialogClose, 0);
        for (int i = 0; i < kTourSteps; ++i)
        {
            const float cx = x + w / 2 + (static_cast<float>(i) - (kTourSteps - 1) / 2.0f) * 18.0f;
            beginPath();
            circle(cx, by + 15.0f, i == fTourStep ? 4.0f : 3.0f);
            fillColor(i == fTourStep ? theme::accent : theme::textDim.withAlpha(0.5f));
            fill();
            fHits.push_back({ { cx - 9.0f, by, 18.0f, 30.0f }, Hit::TourStep, i });
        }
        if (fTourStep > 0)
            drawButton({ x + w - 24.0f - 88.0f - 8.0f - 72.0f, by, 72.0f, 30.0f }, "Back", false, theme::accent, Hit::TourStep,
                       fTourStep - 1);
        drawButton({ x + w - 24.0f - 88.0f, by, 88.0f, 30.0f }, last ? "Done" : "Next", true, theme::accent, Hit::TourStep,
                   fTourStep + 1);
    }

    // The tour's usual order of blocks: boxes joined by the chain's wire
    void drawTourOrder(float x, float y, float w)
    {
        constexpr const char* kOrder[] = { "Pedals", "NAM amp", "IR cabinet", "Delay, reverb" };
        constexpr int count = static_cast<int>(std::size(kOrder));
        constexpr float gap = 18.0f;
        const float boxW = (w - gap * (count - 1)) / count;
        for (int i = 0; i < count; ++i)
        {
            const float bx = x + static_cast<float>(i) * (boxW + gap);
            if (i > 0)
                drawWire(bx - gap, bx, y + 15.0f);
            surface(bx, y, boxW, 30.0f, 6.0f, Surface::PopupItem);
            label(bx + boxW / 2, y + 15.0f, kOrder[i], theme::text, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
    }

    // What Lunar Rig is, its version, who makes it (Lunar Magma) and its license (owner, 2026-12-21); from Settings, and
    // closing it goes back there
    void drawAboutDialog()
    {
        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);

        const float w = 400.0f, h = 448.0f;
        const float x = (fWidth - w) / 2, y = (fHeight - h) / 2, cx = x + w / 2;
        surface(x, y, w, h, 12.0f, Surface::Popup);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        // the logo at its smallest, 47.9 px high; it returns where it ends, less the image's margin
        const Size<uint> logo = fLogoWordmark.getSize();
        const float logoW = logo.getHeight() > 0 ? 47.88f * logo.getWidth() / logo.getHeight() : 100.0f;
        drawLogo(cx - logoW / 2, y + 48.0f, 0.0f);
        const std::string version = aboutVersion(kAppVersion, kAppBuild, kAppChannel);
        label(cx, y + 88.0f, version.c_str(), theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, y + 110.0f, "A guitar rig in a plugin", theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);

        beginPath();
        moveTo(x + 24.0f, std::round(y + 134.0f) + 0.5f);
        lineTo(x + w - 24.0f, std::round(y + 134.0f) + 0.5f);
        strokeColor(theme::hair(0.16f));
        strokeWidth(1.0f);
        stroke();

        label(cx, y + 160.0f, "Free software by", theme::textDim, 12.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        constexpr float kMakerW = 230.0f;
        drawLunarMagma(cx - kMakerW / 2, y + 182.0f, kMakerW);
        drawUpdateControls(cx, y + 296.0f);
        label(cx, y + h - 44.0f, "Under the MIT license.", theme::textDim, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        label(cx, y + h - 24.0f, "Built with DPF and Neural Amp Modeler Core.", theme::textDim, 11.0f,
              ALIGN_CENTER | ALIGN_MIDDLE);
    }

    // The update check, in About (owner, 2026-12-25): on or off and which builds, then how the last check went with
    // Check Now and a later build's page (one whose notice was hidden too). Centred on cx from top.
    void drawUpdateControls(float cx, float top)
    {
        const bool checking = updateCheckOn(fSettings.updateCheck, kAppChannel);
        float left = cx - (130.0f + 6.0f + 82.0f + 6.0f + 92.0f) / 2;
        drawButton({ left, top, 130.0f, 28.0f }, checking ? "Update check: on" : "Update check: off", false,
                   theme::accent, Hit::SettingsUpdates, 0);
        drawButton({ left + 136.0f, top, 82.0f, 28.0f }, "Releases", updateChannel() == Channel::Release, theme::accent,
                   Hit::SettingsChannel, 0);
        drawButton({ left + 224.0f, top, 92.0f, 28.0f }, "Dev builds", updateChannel() == Channel::Dev, theme::accent,
                   Hit::SettingsChannel, 1);

        const std::optional<PublishedBuild> newer = updateChannel() == fUpdateCacheChannel
            ? updateToShow(fUpdateCache, kAppVersion, kAppBuild, 0) : std::nullopt;
        std::string status = checking ? "Also once a day by itself" : "Only when you ask";
        Color color = theme::textDim;
        bool get = false;
        if (fUpdateAsked || fUpdateChecking)
            status = "Checking…";
        else if (fUpdateAnswer == UpdateAnswer::Failed)
        {
            status = "No answer, or no build there yet";
            color = theme::warn;
        }
        else if (newer)
        {
            status = "Build " + std::to_string(newer->build) + " is out";
            color = theme::text;
            get = true;
        }
        else if (fUpdateAnswer == UpdateAnswer::Checked)
        {
            status = kAppBuild > 0 ? "You have the latest build"
                                   : "The latest is build " + std::to_string(fUpdateCache.latest.build);
            color = theme::text;
        }
        top += 36.0f;
        label(cx, top + 8.0f, status.c_str(), color, 11.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        top += 22.0f;
        left = cx - (get ? 92.0f + 6.0f + 72.0f : 92.0f) / 2;
        drawButton({ left, top, 92.0f, 28.0f }, "Check Now", false, theme::accent, Hit::SettingsCheckNow, 0);
        if (get)
            drawButton({ left + 98.0f, top, 72.0f, 28.0f }, "Get it", true, theme::accent, Hit::UpdateOpen, 0);
    }

    // Lunar Magma's logo, w wide from its top left corner, in the theme's colours: the moon from top to bottom, "Magma"
    // from left to right, "Lunar" in the text's colour
    void drawLunarMagma(float x, float y, float w)
    {
        const float k = w / kLunarMagmaWidth, h = kLunarMagmaHeight * k;
        const float left = x - kLunarMagmaLeft * k, top = y - kLunarMagmaTop * k;
        auto path = [&](const LogoCommand* commands, unsigned int count) {
            const float s = k / 100.0f;
            beginPath();
            for (unsigned int i = 0; i < count; ++i)
            {
                const LogoCommand& c = commands[i];
                const float a = left + c.a * s, b = top + c.b * s;
                switch (c.type)
                {
                case 'M': moveTo(a, b); break;
                case 'L': lineTo(a, b); break;
                case 'Q': quadTo(a, b, left + c.c * s, top + c.d * s); break;
                case 'A': arc(a, b, c.c * s, c.d ? static_cast<float>(M_PI) : 0.0f, c.d ? 2.0f * static_cast<float>(M_PI) : static_cast<float>(M_PI), CW); break;
                case 'Z': closePath(); pathWinding(CCW); break;
                case 'H': closePath(); pathWinding(CW); break;
                }
            }
        };

        // NanoVG's gradients have two colours, so the theme's three take a slice each, split on whole pixels: a
        // scissor's edge is soft anywhere else
        std::vector<ink::Rgb> colors = currentLook().colors;
        if (!theme::isLight())
            for (ink::Rgb& color : colors)
                color = ink::lighten(color);
        const float scale = static_cast<float>(uiScale());
        auto gradient = [&](const LogoCommand* commands, unsigned int count, bool across, float from, float to) {
            const int slices = std::max(1, static_cast<int>(colors.size()) - 1);
            for (int i = 0; i < slices; ++i)
            {
                const auto at = [&](int stop) {
                    return std::round((from + (to - from) * stop / slices) * scale) / scale;
                };
                const float a = at(i), b = at(i + 1);
                const Color start = toColor(colors[static_cast<size_t>(i)]);
                const Color end = toColor(colors[std::min(colors.size() - 1, static_cast<size_t>(i) + 1)]);
                // the outer slices reach past the artwork, whose edges are soft too
                const float first = i == 0 ? a - 8.0f : a, last = i == slices - 1 ? b + 8.0f : b;
                if (across)
                    scissor(first, y - 8.0f, last - first, h + 16.0f);
                else
                    scissor(x - 8.0f, first, w + 16.0f, last - first);
                path(commands, count);
                fillPaint(across ? linearGradient(a, 0, b, 0, start, end) : linearGradient(0, a, 0, b, start, end));
                fill();
                resetScissor();
            }
        };
        gradient(kLunarMagmaMoon, kLunarMagmaMoonSize, false, y, y + h);
        gradient(kLunarMagmaMagma, kLunarMagmaMagmaSize, true, left + kLunarMagmaWordLeft * k, left + kLunarMagmaWordRight * k);
        path(kLunarMagmaLunar, kLunarMagmaLunarSize);
        NanoVG::fillColor(theme::text);
        fill();
    }

    static Color toColor(ink::Rgb color) { return Color(color.r, color.g, color.b); }
    static Color rgbColor(uint32_t rgb)
    {
        return Color(static_cast<int>(rgb >> 16 & 0xff), static_cast<int>(rgb >> 8 & 0xff), static_cast<int>(rgb & 0xff));
    }

    void drawMergePanel(float top)
    {
        label(32.0f, top + 22.0f, "Merge", theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        label(32.0f, top + 42.0f,
              "Mixes branch A (top row) and branch B (bottom row) back together, in stereo (in Mono mode too)",
              theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        float x = 32.0f + kKnobRadius + 8.0f;
        const float cy = top + 42.0f + 24.0f + kKnobRadius + 14.0f;
        static constexpr std::pair<uint32_t, const char*> knobs[] = {
            { kParamMergeBalance, "A / B" }, { kParamMergeLevelA, "Level A" }, { kParamMergeLevelB, "Level B" },
            { kParamMergePanA, "Pan A" },    { kParamMergePanB, "Pan B" },     { kParamMergeAlign, "Align" },
        };
        for (const auto& [index, name] : knobs)
        {
            drawKnob(x, cy, index, name);
            x += 100.0f;
        }
        drawButton({ x - 40.0f, cy - 14.0f, 80.0f, 28.0f }, "Invert A", fParams[kParamMergeInvertA] >= 0.5f,
                   theme::accent, Hit::Toggle, kParamMergeInvertA);
        x += 100.0f;
        drawButton({ x - 40.0f, cy - 14.0f, 80.0f, 28.0f }, "Invert B", fParams[kParamMergeInvertB] >= 0.5f,
                   theme::accent, Hit::Toggle, kParamMergeInvertB);

        // the phase check's warning, under the controls: click it to flip the switch it names
        if (mergedPolarity() == Polarity::Opposite)
        {
            const uint32_t fix = phaseFixParam();
            const bool on = fParams[fix] >= 0.5f;
            const std::string text = std::string("The branches are out of phase, so their low end cancels. Click to turn ")
                                   + (on ? "off " : "on ") + (fix == kParamMergeInvertA ? "Invert A." : "Invert B.");
            const float wy = cy + kKnobRadius + 64.0f;
            drawWarningSign(39.0f, wy, 7.0f);
            label(52.0f, wy, text.c_str(), theme::warn, 12.0f, ALIGN_LEFT | ALIGN_MIDDLE);
            fontSize(12.0f);
            Rectangle<float> bounds;
            const float w = textBounds(0, 0, text.c_str(), nullptr, bounds);
            fHits.push_back({ { 30.0f, wy - 10.0f, w + 30.0f, 20.0f }, Hit::PhaseFix, static_cast<int>(fix) });
        }
    }

    // The global controls in one row (owner, 2026-10-31: idea A of the mockups): Mono/Stereo, the input meter, then
    // in the order the signal meets them, each group with a divider between (owner, 2026-12-21): Input; the Hum
    // Eliminator (on/off, Learn and its popup); Retune (its knob and popup); Output; then the output meter and Limiter
    // (and its gain reduction). The global Bass, Middle and Treble went on 2026-12-21 (owner: redundant).
    void drawBottomBar()
    {
        const float top = fHeight - kBottomBarHeight;
        surface(0, top, fWidth, kBottomBarHeight, 0.0f, Surface::Bar);

        const float cy = top + kBottomBarHeight / 2;
        const bool stereo = fParams[kParamInputMode] >= 0.5f;
        drawButton({ 20.0f, cy - 14.0f, 80.0f, 28.0f }, stereo ? "Stereo" : "Mono", stereo, theme::accent,
                   Hit::Toggle, kParamInputMode);
        // narrower meters and smaller knobs in a narrow window (900 px at the least)
        const float meterW = std::clamp(58.0f + (fWidth - 900.0f) * 0.4f, 58.0f, 110.0f), limiterW = 80.0f;
        drawMeterH(116.0f, cy, meterW, kParamInPeakL, kParamInPeakR, fInClipLatched, Hit::InClip, "IN");

        // the groups share what's between the meters, evenly, with a divider halfway between each two
        const float limiterX = fWidth - 20.0f - limiterW;
        const float outX = limiterX - 16.0f - meterW;
        const float left = 116.0f + meterW + 16.0f, right = outX - 16.0f;
        const bool compact = right - left < 640.0f;
        const float knobW = compact ? 77.0f : 104.0f; // drawSideKnob()'s width
        // the global pedals (owner, 2026-12-21: made alike): a knob with the pedal's name over its value, and a button
        // with its icon and a chevron. The Hum Eliminator's knob is its Amount ("Not learned yet" until it has
        // learned the hum), its button split: the icon switches it on and off (on, it learns afresh), the chevron opens its
        // popup. Retune's button opens its popup, lit while it shifts.
        constexpr float kRetuneButtonW = 46.0f, kHumButtonW = 56.0f, kHumIconW = 30.0f;
        const char* const humName = "Hum Eliminator";
        float humTextW = 0.0f;
        {
            fontSize(compact ? 10.0f : 12.0f);
            Rectangle<float> bounds;
            humTextW = std::max(textBounds(0, 0, humName, nullptr, bounds), textBounds(0, 0, "Not learned yet", nullptr, bounds))
                       + 6.0f;
        }
        const float humKnobW = (compact ? 2 * 11.0f + 9.0f : 2 * 14.0f + 14.0f)
                               + std::max(humTextW, compact ? 46.0f : 62.0f);
        const float widths[4] = { knobW, humKnobW + 3.0f + kHumButtonW, knobW + 3.0f + kRetuneButtonW, knobW };
        const float space = std::max(0.0f, (right - left - (widths[0] + widths[1] + widths[2] + widths[3])) / 4);
        float x = left + space / 2;
        auto divider = [&](int group) {
            const float dx = std::round(x + widths[group] + space / 2) + 0.5f;
            beginPath();
            moveTo(dx, cy - 18.0f);
            lineTo(dx, cy + 18.0f);
            strokeColor(theme::hair(0.16f));
            strokeWidth(1.0f);
            stroke();
            x += widths[group] + space;
        };

        drawSideKnob(x, cy, kParamInput, "Input", compact);
        divider(0);

        const int hum = pedalSlot(kHumPedal);
        const bool humOn = fParams[slotBypassParam(hum)] < 0.5f;
        const uint32_t humAmount = slotParam(hum, kHumParamAmount);
        // its Amount (owner, 2026-12-21: was On/Off, the whole group dimmed while off), or, until it has learned the
        // hum, "Not learned yet" in gray (not with a default profile, which it takes when it's switched on); its
        // button shows whether it's on
        const bool humLearned = humDefaultComing() || fParams[slotMeterParam(hum)] >= 99.5f;
        const bool showAmount = humLearned || fDragParam == static_cast<int>(humAmount);
        const std::string humValue = showAmount ? valueText(humAmount) : std::string("Not learned yet");
        drawSideKnob(x, cy, humAmount, humName, compact, humValue.c_str(), humTextW,
                     showAmount ? theme::text : theme::textDim);
        const Rect humButton { x + humKnobW + 3.0f, cy - 14.0f, kHumButtonW, 28.0f };
        drawSplitButton(humButton, kHumIconW, Icon::Hum, humOn, fDialog == Dialog::Pedal && fPedalPopup == kHumPedal,
                        Hit::PedalPower, kHumPedal, Hit::PedalPopup, kHumPedal);
        fHumLearnAnchor = humButton;
        divider(1);

        // Retune: its knob, and its popup
        const int retune = pedalSlot(kRetunePedal);
        const float humLeft = x - widths[1] - space;
        fTourPedalsArea = { humLeft, cy - 20.0f, x + widths[2] - humLeft, 40.0f };
        fDimControls = fParams[slotBypassParam(retune)] >= 0.5f;
        drawSideKnob(x, cy, slotParam(retune, kRetuneParamShift), "Retune", compact);
        fDimControls = false;
        drawPedalChevron({ x + knobW + 3.0f, cy - 14.0f, kRetuneButtonW, 28.0f }, kRetunePedal, Icon::Retune,
                         retuneShifting());
        divider(2);

        drawSideKnob(x, cy, kParamOutput, "Output", compact);

        drawMeterH(outX, cy, meterW, kParamOutPeakL, kParamOutPeakR, fOutClipLatched, Hit::OutClip, "OUT");

        const bool limiter = fParams[kParamLimiter] >= 0.5f;
        drawButton({ limiterX, cy - 14.0f, limiterW, 28.0f }, "Limiter", limiter, theme::accent, Hit::Toggle,
                   kParamLimiter);
        if (limiter && fParams[kParamLimiterReduction] > 0.5f)
        {
            char gr[24];
            std::snprintf(gr, sizeof(gr), "-%.1f dB", fParams[kParamLimiterReduction]);
            label(limiterX + limiterW / 2, cy + 22.0f, gr, theme::warn, 10.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        }
    }

    // Retune is on and shifting: a semitone or more, or half a cent of Fine
    bool retuneShifting() const { return std::fabs(retuneSemitones()) >= 0.005; }

    // How far Retune shifts the guitar, in semitones; 0 while it's off
    double retuneSemitones() const
    {
        const int retune = pedalSlot(kRetunePedal);
        if (fParams[slotBypassParam(retune)] >= 0.5f)
            return 0.0;
        auto real = [&](int param) {
            const uint32_t index = slotParam(retune, param);
            const ParamSpec* spec = slotSpec(index);
            return spec ? spec->toValue(fParams[index]) : 0.0f;
        };
        return std::round(real(kRetuneParamShift)) + std::round(real(kRetuneParamFine)) / 100.0;
    }

    // The button beside a global pedal's controls that opens its popup (like the metronome's)
    // (with an icon before the chevron when given one: Retune's)
    // (lit while `lit`, like the tuner's and looper's buttons: Retune while it shifts)
    void drawPedalChevron(const Rect& r, int pedal, std::optional<Icon> icon = std::nullopt, bool lit = false)
    {
        const bool open = fDialog == Dialog::Pedal && fPedalPopup == pedal;
        const Color ink = open || lit ? theme::accent : theme::text;
        drawButton(r, "", open || lit, theme::accent, Hit::PedalPopup, pedal);
        if (icon)
        {
            drawIcon(*icon, r.x + 16.0f, r.y + r.h / 2, ink);
            drawChevron(r.x + r.w - 11.0f, r.y + r.h / 2, ink);
        }
        else
            drawChevron(r.x + r.w / 2, r.y + r.h / 2, ink);
    }

    // The Hum Eliminator learning (owner, 2026-12-21): a bar that pops up over its bottom bar button while it learns, fills to 100%,
    // and goes a moment after
    void drawHumLearning()
    {
        const int hum = pedalSlot(kHumPedal);
        const bool on = fParams[slotBypassParam(hum)] < 0.5f;
        const float percent = std::clamp(fParams[slotMeterParam(hum)], 0.0f, 100.0f);
        const auto now = std::chrono::steady_clock::now();
        if (on && percent < 99.5f)
            fHumLearning = !humDefaultComing(); // (the default profile leaves nothing to learn)
        else if (fHumLearning)
        {
            fHumLearning = false;
            fHumLearnedAt = on ? now : std::chrono::steady_clock::time_point {};
        }
        const bool lingering = fHumLearnedAt != std::chrono::steady_clock::time_point {}
                               && now - fHumLearnedAt < kHumLearnedLinger;
        if (!fHumLearning && !lingering)
            return;
        if (fHumLearning)
            fHumRelearned = true; // whatever profile it had
        // (owner, 2026-12-24: it tells you to turn the guitar about, "kind of like how we calibrate a compass")
        const float w = fHumLearning ? 330.0f : 190.0f, h = fHumLearning ? 74.0f : 40.0f;
        const float x = std::clamp(fHumLearnAnchor.x + fHumLearnAnchor.w / 2 - w / 2, 8.0f, fWidth - w - 8.0f);
        const float y = fHeight - kBottomBarHeight - h - 8.0f;
        surface(x, y, w, h, 8.0f, Surface::Popup);
        const float shown = fHumLearning ? percent : 100.0f;
        if (percent != fHumLearnShown)
        {
            fHumLearnShown = percent;
            fHumLearnMovedAt = now;
        }
        const bool waiting = fHumLearning && now - fHumLearnMovedAt > kHumLearnPause; // something's being played
        char text[64];
        if (waiting)
            std::snprintf(text, sizeof(text), "Learning the hum… %.0f%%, waiting for quiet strings", shown);
        else if (fHumLearning)
            std::snprintf(text, sizeof(text), "Learning the hum… %.0f%%", shown);
        else
            std::snprintf(text, sizeof(text), "Hum learned");
        label(x + 12.0f, y + 13.0f, text, waiting ? theme::warn : theme::text, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        if (fHumLearning)
        {
            label(x + 12.0f, y + 45.0f, "Mute the strings and turn the guitar every way,", theme::textDim, 11.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
            label(x + 12.0f, y + 60.0f, "like calibrating a phone's compass", theme::textDim, 11.0f,
                  ALIGN_LEFT | ALIGN_MIDDLE);
        }
        const Rect bar { x + 12.0f, y + 25.0f, w - 24.0f, 6.0f };
        fillRect(bar.x, bar.y, bar.w, bar.h, theme::hair(0.10f), 3.0f);
        fillRect(bar.x, bar.y, bar.w * shown / 100.0f, bar.h, theme::accent, 3.0f);
    }

    // A global pedal's popup (owner, 2026-12-21): the whole pedal, its rendered image (whose knobs and footswitch
    // work) and every control, like the block panel's
    void drawPedalPopup()
    {
        if (fPedalPopup < 0 || fPedalPopup >= kPedalCount)
        {
            fDialog = Dialog::None;
            return;
        }
        const int pedal = fPedalPopup;
        const BlockState& block = fPedalBlocks[static_cast<size_t>(pedal)];
        const BlockDescriptor& type = globalPedalType(pedal);
        const int slot = block.slot;
        const bool bypassed = fParams[slotBypassParam(slot)] >= 0.5f;

        fHits.push_back({ { 0, 0, fWidth, fHeight }, Hit::DialogBackdrop, 0 });
        fillRect(0, 0, fWidth, fHeight, theme::overlay);
        const float w = std::min(860.0f, fWidth - 64.0f);
        const float h = std::min(440.0f, fHeight - kBottomBarHeight - 40.0f);
        const float x = (fWidth - w) / 2, y = std::max(16.0f, (fHeight - kBottomBarHeight - h) / 2);
        surface(x, y, w, h, 12.0f, Surface::Dialog);
        fHits.push_back({ { x, y, w, h }, Hit::DialogPanel, 0 });
        const Rect close { x + w - 40.0f, y + 10.0f, 30.0f, 30.0f };
        label(close.x + 15.0f, close.y + 15.0f, "×", theme::textDim, 22.0f, ALIGN_CENTER | ALIGN_MIDDLE);
        fHits.push_back({ close, Hit::DialogClose, 0 });

        // the pedal, on the left
        const float imageH = h - 32.0f;
        NanoImage* const img = blockImage(block);
        float aspect = 0.5f;
        if (img && img->getSize().getHeight() > 0)
            aspect = std::clamp(static_cast<float>(img->getSize().getWidth()) / img->getSize().getHeight(), 0.3f, 1.2f);
        const float imageW = std::min(imageH * aspect + 16.0f, w * 0.4f);
        const float imageX = x + 16.0f, imageY = y + 16.0f;
        surface(imageX, imageY, imageW, imageH, 8.0f, Surface::Inset);
        globalAlpha(bypassed ? 0.35f : 1.0f);
        const Led led = bypassed ? Led::Off : Led::On;
        if (img)
            drawBlockImage(*img, &type, slot, imageX + 8.0f, imageY + 8.0f, imageW - 16.0f, imageH - 16.0f, 6.0f, true,
                           led, kPedalIndexBase + pedal, imageTitle(block));
        else
            drawBlockArt(&type, imageX + imageW * 0.1f, imageY + imageH * 0.1f, imageW * 0.8f, imageH * 0.8f, true,
                         std::string(), led);
        globalAlpha(1.0f);

        // the header: its name, on/off, and for the Hum Eliminator its profiles
        const float textX = imageX + imageW + 20.0f, textRight = x + w - 52.0f;
        label(textX, y + 28.0f, type.displayName, theme::text, 16.0f, ALIGN_LEFT | ALIGN_MIDDLE);
        std::string detail = pedal == kHumPedal
                                 ? "Before everything else, in every preset"
                                 : "After the Hum Eliminator and the tuner, before the chain, in every preset";
        float buttonsX = textRight;
        const Rect power { buttonsX - 64.0f, y + 14.0f, 64.0f, 28.0f };
        drawButton(power, bypassed ? "Off" : "On", !bypassed, theme::accent, Hit::PedalPower, pedal);
        buttonsX = power.x;
        if (pedal == kHumPedal)
        {
            const std::string profile = humProfile();
            const Rect button { buttonsX - 8.0f - 3.0f - kStepArrowsWidth - 92.0f, y + 14.0f, 92.0f, 28.0f };
            drawButton(button, "Profile…", !profile.empty(), theme::accent, Hit::HumProfile, 0);
            drawStepArrows(button, Hit::HumProfileStep, 0, true, true);
            buttonsX = button.x;
            const int layers = humLayers();
            const bool isDefault = !profile.empty() && profile == fSettings.defaultHumProfile;
            if (profile.empty())
                detail = "No profile: Profile… saves what it has learned  ·  " + detail;
            else if (fHumRelearned)
                detail = "Learned again since the profile " + profile + ": Profile… saves it  ·  " + detail;
            else
                detail = "Profile: " + profile + (isDefault ? ", your default" : "")
                       + (layers > 1 ? " (" + std::to_string(layers) + " hums, stacked)" : std::string()) + "  ·  " + detail;
            if (bypassed && fHumDefaultReady && fParams[slotMeterParam(slot)] < 99.5f)
                detail = "Switched on, it loads your default profile, " + fSettings.defaultHumProfile + ", and works at once";
            if (!bypassed && fParams[slotMeterParam(slot)] < 99.5f && !humDefaultComing())
                detail = "Learning: mute the strings and turn the guitar every way, like calibrating a compass";
        }
        fontSize(11.0f);
        detail = fitText(detail, std::max(0.0f, textRight - textX));
        label(textX, y + 54.0f, detail.c_str(), theme::textDim, 11.0f, ALIGN_LEFT | ALIGN_MIDDLE);

        // the controls, in a grid to the right of the pedal
        struct Control {
            int param; // -1: the meter
        };
        std::vector<Control> controls;
        for (int p = 0; p < type.numParams; ++p)
            if (!type.params[static_cast<size_t>(p)].retired)
                controls.push_back({ p });
        if (type.meterName)
            controls.push_back({ -1 });
        const int count = static_cast<int>(controls.size());
        const int columns = std::max(1, std::min(count, count > 4 ? (count + 1) / 2 : count));
        const int rows = (count + columns - 1) / columns;
        const float gridTop = y + 76.0f, gridBottom = y + h - 16.0f;
        const float cellW = std::min(kCellWidth * 1.3f, (textRight + 36.0f - textX) / columns);
        const float rowH = std::min(kCellHeight * 1.2f, (gridBottom - gridTop) / rows);
        const float gridMid = (textX + x + w - 16.0f) / 2;
        fDimControls = bypassed;
        const float dropdownWidth = std::min(104.0f, cellW - 6.0f);
        for (int i = 0; i < count; ++i)
        {
            const int row = i / columns, col = i % columns;
            const int inRow = row == rows - 1 ? count - row * columns : columns;
            const float cx = gridMid + (col - (inRow - 1) / 2.0f) * cellW;
            const float cy = gridTop + row * rowH + rowH / 2;
            if (controls[static_cast<size_t>(i)].param < 0)
            {
                drawBlockProgress(cx, cy, fParams[slotMeterParam(slot)], type.meterName);
                continue;
            }
            const int param = controls[static_cast<size_t>(i)].param;
            const ParamSpec& spec = type.params[static_cast<size_t>(param)];
            const uint32_t index = slotParam(slot, param);
            if (spec.scale == ParamScale::Toggle)
                drawButton({ cx - 40.0f, cy - 14.0f, 80.0f, 28.0f }, spec.name, fParams[index] >= 0.5f, theme::accent,
                           Hit::Toggle, static_cast<int>(index));
            else if (spec.scale == ParamScale::Momentary)
                drawButton({ cx - 40.0f, cy - 22.0f, 80.0f, 44.0f }, spec.name, fParams[index] >= 0.5f, theme::accent,
                           Hit::Momentary, static_cast<int>(index));
            else if (spec.scale == ParamScale::Choice)
                drawChoice(cx, cy, index, spec.name, dropdownWidth);
            else
                drawKnob(cx, cy, index, spec.name);
        }
        fDimControls = false;
    }

    // ---------------------------------------------------------------------------------------------------------------

    float fParams[kParamCount] {};
    bool fHostTold[kParamCount] {}; // the host has sent this one since the window opened
    ChainState fChain;
    int fSelected = -1;
    bool fMergeSelected = false;
    Section fAddSection = Section::Pre; // where the block picked in Add Block (or the file browser) goes
    int fAddPosition = kMaxBlocks;      // ... its position in that section (kMaxBlocks: the end)
    int fReplaceSlot = -1;              // ... or the slot of the block it replaces
    ChainLayout fLayout;

    std::vector<HitArea> fHits;
    float fWidth = DISTRHO_UI_DEFAULT_WIDTH;
    float fHeight = DISTRHO_UI_DEFAULT_HEIGHT;
    float fMouseX = -1.0f, fMouseY = -1.0f;
    float fScrollX = 0.0f;
    float fMaxScrollX = 0.0f;   // how far the chain scrolls (0: it fits)
    Rect fScrollTrack;          // the scroll bar, as last drawn
    float fScrollThumbW = 0.0f;
    bool fScrollDragging = false; // dragging the scroll bar's thumb
    bool fPanning = false;        // middle-dragging the chain
    float fScrollGrabX = 0.0f, fScrollGrabValue = 0.0f;
    Rect fListTrack;              // the open dialog's list scroll bar, as last drawn (fListScroll scrolls it)
    float fListThumbH = 0.0f, fListMaxScroll = 0.0f;
    bool fListScrollDragging = false;
    float fListGrabY = 0.0f, fListGrabValue = 0.0f;

    // Ink: the window's paint (its texture is made when the theme changes) and the frame's transform
    std::unique_ptr<NanoImage> fInkImage;
    std::vector<uint8_t> fInkPixels; // its pixels (RGBA), for highlightAt()
    std::string_view fInkTheme;      // the theme fInkImage was made from (a name in ink::themes())
    ink::Base fInkBase = ink::Base::Darker; // ... and its base
    ink::Base fGearBase = ink::Base::Darker; // the base the built-in images decoded so far are for
    float fFrameXform[6] = {};        // the frame's transform (logical to pixels), before anything is drawn
    Color fFillColor;                 // the colour of the last fillColor() call, and whether it was ink
    bool fFillIsInk = false;
    int fDragParam = -1;
    int fMomentaryParam = -1; // a momentary button being held
    std::chrono::steady_clock::time_point fMomentaryPressedAt;
    bool fMomentaryReleasePending = false;
    static constexpr std::chrono::milliseconds kMomentaryMinHold { 80 };
    float fDragStartX = 0.0f;
    float fDragStartY = 0.0f;
    float fDragStartValue = 0.0f;
    uint fLastClickTime = 0;
    // Touch mode (Settings::touchMode): the press held back until it's a tap, a drag or a long press (onMouse())
    bool fTouchPending = false;
    bool fTouchSwallow = false;    // a long press acted: the rest of that touch does nothing
    bool fTouchRingShown = false;  // drawTouchRing() is showing
    bool fTouchListScroll = false; // dragging a dialog's list
    float fTouchX = 0.0f, fTouchY = 0.0f;
    uint fTouchTime = 0, fTouchMod = 0;
    std::chrono::steady_clock::time_point fTouchAt;
    bool fTouchHelp = false;       // a long press showed the help for what's at fTouchHelpX/Y, until the next touch
    float fTouchHelpX = 0.0f, fTouchHelpY = 0.0f;
    int fScrollKnob = -1; // the knob last turned with the wheel, and when
    std::chrono::steady_clock::time_point fScrollKnobAt;

    int fPressTile = -1;
    int fPressSlot = -1;          // and that block's slot
    std::vector<int> fDrawnSlots; // the slots of the chain's blocks when fHits were recorded
    float fPressX = 0.0f, fPressY = 0.0f;
    bool fDraggingTile = false;

    static constexpr uint32_t kNoParam = 0xffffffffu;
    // a global pedal as a block index for hits (its footswitch): kPedalIndexBase + pedal
    static constexpr int kPedalIndexBase = 1000;

    Dialog fDialog = Dialog::None;
    int fTourStep = 0;          // the tour's step shown (TourStep)
    bool fTourByItself = false; // it opened by itself, not from Settings
    Rect fTourPresetArea, fTourToolsArea, fTourPedalsArea; // what it points at, where this frame drew it
    std::vector<MenuEntry> fMenu;
    float fMenuX = 0.0f, fMenuY = 0.0f, fMenuW = 300.0f;
    std::vector<std::pair<std::string, float>> fMenuOpen; // the open submenus: their folder, and its row's top
    std::vector<float> fMenuScrolls;                      // each submenu's scroll (the menu itself uses fListScroll)
    std::vector<Rect> fMenuPanels;                        // the menu's panels, as last drawn
    Dialog fMenuReturn = Dialog::None; // the dialog the open menu goes back to (Settings' tunings)
    bool fPresetMenu = false; // the open menu is the preset menu
    int fMenuTip = -1;        // the icon under the mouse in it (kPresetActions), or -1, and where its name goes
    float fMenuTipX = 0.0f, fMenuTipY = 0.0f;
    uint32_t fMenuParam = kNoParam; // the parameter a context menu is for
    int fMenuTile = -1;

    UndoStack fUndo;
    ChainState fSavedChain; // the chain as last saved or opened, for the modified mark
    BlockRef fLocateBlock;
    // the Sampler blocks' samples, as the panel describes them (samplerText()), by path
    std::map<std::string, std::shared_ptr<const SamplerSample>> fSamplerSamples;
    // the sample browser (drawSamplesDialog()): the Sampler it picks for (position in the chain), where it is, what's
    // there, the row the keys move, and whether this opening has its undo step yet
    int fSampleBlock = -1;
    // The global pedals (owner, 2026-12-21; Params.hpp, GlobalPedal): their type, slot and config (the Hum
    // Eliminator's learnt hum and profile), kept apart from fChain (never in presets or undo) and put on the chain
    // sent to the DSP (ChainState::pedals); their values are host parameters like a slot's. fPedalPopup: the pedal
    // whose popup is open (Dialog::Pedal), and the pedal a dialog opened from it returns to.
    std::array<BlockState, kPedalCount> fPedalBlocks = [] {
        std::array<BlockState, kPedalCount> blocks;
        for (int pedal = 0; pedal < kPedalCount; ++pedal)
        {
            blocks[static_cast<size_t>(pedal)].typeId = globalPedalType(pedal).typeId;
            blocks[static_cast<size_t>(pedal)].slot = pedalSlot(pedal);
        }
        return blocks;
    }();
    int fPedalPopup = -1;
    // the Hum Eliminator's learning bar (drawHumLearning()): shown while it learns, then for a moment after
    bool fHumLearning = false;
    std::chrono::steady_clock::time_point fHumLearnedAt {};
    static constexpr std::chrono::milliseconds kHumLearnedLinger { 1200 };
    float fHumLearnShown = -1.0f; // how far it was, and when that last changed: it waits while something's played
    std::chrono::steady_clock::time_point fHumLearnMovedAt {};
    static constexpr std::chrono::milliseconds kHumLearnPause { 700 };
    Rect fHumLearnAnchor {}; // the bottom bar's Hum Eliminator button, as last drawn
    // The default hum profile (owner, 2026-12-24): its file is there; the pedal was on when last drawn, and when it was
    // switched on (it takes the profile at once, but the meter says so a moment later); and what the pedal has was
    // learned since the profile it names
    bool fHumDefaultReady = false, fHumWasOn = false, fHumRelearned = false;
    bool fHumDefaultTaken = false; // the DSP says it took it: showHumDefault() at the next idle
    std::chrono::steady_clock::time_point fHumOnAt {};
    static constexpr std::chrono::milliseconds kHumDefaultWait { 600 };
    // Hum Profiles (owner, 2026-12-20)
    std::vector<HumProfileEntry> fHumProfiles; // the saved profiles, as listed when the dialog opened or changed
    std::string fHumDeleteArmed;              // the profile whose Delete was clicked once
    bool fHumSavePending = false;             // asked the DSP for what the block has learnt (Learnt Export)
    uint32_t fHumSaveRequest = 0;
    std::string fHumSaveName;
    bool fHumSaveStack = false;               // the export is for Stack: onto the profile fHumStackPath
    std::string fHumStackPath;
    std::vector<int> fHumProfileLayers;       // how many hums each of fHumProfiles holds
    std::chrono::steady_clock::time_point fHumSaveAt {};
    std::string fSampleLocation, fSampleLastLocation;
    std::vector<SampleBrowserItem> fSampleItems;
    bool fSampleListed = false;
    int fSampleCursor = -1;
    bool fSampleScrollToCursor = false;
    bool fSampleEditOpen = false;
    bool fFolderForSamples = false; // the folder picker is open for the browser (not a Settings folder)
    int fLearnParam = -1;
    float fLearnCcCount = 0.0f;
    std::string fLearnPreset;          // Manage Presets is learning the Program Change for this preset
    float fSeenProgramCount = -1.0f;   // MIDI Program Count last seen; -1 before the first report
    float fSeenPresetProgram = -1.0f;  // Preset Program last seen; -1 before the first report
    std::string fToast;
    std::chrono::steady_clock::time_point fToastAt;
    FontId fUiFont = -1;      // Jost Light
    FontId fUiFontSmall = -1; // Jost Regular, for small text
    Category fDialogCategory = Category::Nam;
    FolderPicker fFolderPicker;
    Field fFolderField = kFieldNamDir;
    float fListScroll = 0.0f;
    bool fFavoritesOnly = false;
    std::string fLibraryDir[2]; // the folder the NAM [0] and IR [1] lists show, relative to the library root
    LibraryHistory fLibraryHistory[2]; // where they were before, for back and forward
    std::vector<AddRow> fRows; // the Add Block list rows drawn last, for hit indices
    BrowseTarget fBrowseTarget = BrowseTarget::AddBlock;

    std::string fFields[kFieldCount];
    int fFocusedField = -1;
    std::string fFieldBeforeEdit;
    TextEdit fEdit; // the focused field's cursor and selection
    bool fSelectingText = false; // dragging a selection in the focused field
    struct FieldLayout {
        std::vector<size_t> offsets; // character boundaries...
        std::vector<float> xs;       // ...and where they were drawn
    };
    FieldLayout fFieldLayout[kFieldCount];
    float fFieldScroll[kFieldCount] = {};

    Settings fSettings;
    int64_t fSettingsTime = 0;
    std::chrono::steady_clock::time_point fSettingsCheckedAt = std::chrono::steady_clock::now();

    LibraryScanner fScanner;

    UpdateChecker fUpdateChecker { std::make_unique<HttpGet>(), cacheDir() };
    UpdateCache fUpdateCache;      // the last check's result (shared by every instance)
    int64_t fUpdateCacheTime = 0;
    enum class UpdateAnswer { None, Checked, Failed };
    UpdateAnswer fUpdateAnswer = UpdateAnswer::None; // how the last check asked for in Settings went
    bool fUpdateAsked = false;     // Check Now was clicked: a check to start
    bool fUpdateChecking = false;  // ... and is running
    Channel fUpdateCheckingChannel = Channel::Release;
    Channel fUpdateCacheChannel = Channel::Release; // whose check fUpdateCache holds
    std::vector<LibraryEntry> fNamLibrary = builtinNamEntries(), fIrLibrary;
    bool fRescanAsked = false; // the user asked for the running scan: say what it found
    std::string fRescanNote;   // showsRescanNote()
    std::chrono::steady_clock::time_point fRescanNoteAt;
    mutable std::unordered_map<std::string, NamFileInfo> fNamInfo; // by path: namFileInfo()
    bool fScanning = false;
    bool fScanned = false;

    std::map<std::string, std::unique_ptr<NanoImage>> fImages;        // by image path
    struct SidecarCheck {
        std::string image;  // the sidecar found, "" for none
        int64_t mtime = 0;  // its modification time (its zip's), to see it change
        std::chrono::steady_clock::time_point checked {};
    };
    std::map<std::string, SidecarCheck> fSidecars;                     // by the NAM model's or IR's path
    // The built-in block images (BlockImages.cpp), by typeId: the full ones (the block panel's) are freed once a few
    // others have been drawn since, so browsing every block doesn't keep every image in memory; thumbnails stay.
    struct CachedImage {
        std::unique_ptr<NanoImage> image;
        uint64_t lastFrame = 0; // the frame it was last drawn in
    };
    static constexpr size_t kMaxFullImages = 7; // the pedals' and amps' lights among them (a recoloured amp's are two)
    std::map<std::string, CachedImage> fBuiltinImages;
    std::map<std::string, std::unique_ptr<NanoImage>> fBuiltinThumbs;
    std::map<std::string, std::unique_ptr<NanoImage>> fAmpParts; // the rendered heads' pointers and lit lamps (small)
    std::map<std::string, FlareSpot> fFlareSpots; // where their lit LEDs and lamps are
    std::map<std::string, std::unique_ptr<NanoImage>> fRockFrames; // the selected treadle's rocking frames
    std::string fRockId;                                             // whose they are
    std::map<std::string, std::unique_ptr<NanoImage>> fRockThumbs; // the tiles' treadles' rocking frames
    static constexpr size_t kMaxRockThumbs = 8 * kRockFrames;
    int fTreadleParam = -1;      // a treadle being rocked (Hit::Treadle): the host parameter it moves
    int fTreadleBlock = -1;      // and its position in the chain
    float fTreadleLastY = 0.0f;  // the pointer's last height
    float fTreadleTravel = 0.0f; // how far it has moved since the press (under a few pixels: a click)
    float fTreadleRange = 1.0f;  // the pixels for the full rock (the board's height)
    float fTreadlePressX = 0.0f, fTreadlePressY = 0.0f;
    uint64_t fFrame = 0;

    // metronome
    bool fMetroPanel = false;
    Rect fSliderRect; // the slider being dragged (w == 0: a knob is)
    float fFaceSliderTravel = 0.0f; // a pedal's slider being dragged: its cap's travel in pixels (0: none is)
    TapTempo fTapTempo;                          // the metronome's
    TapTempo fLooperTap; // the looper's Tap, timed as the DSP times it
    bool fLooperPanel = false; // the looper page is open (in the chain's place)
    std::chrono::steady_clock::time_point fLooperWakeAt {}; // when Looper Wake was pulsed
    // saving the loop: the format and file picked, and the request the DSP's answer must match
    Rect fLooperOptions;        // the looper page's button for its popup, as last drawn
    bool fLooperSaveFlac = false;
    int fNumberParam = -1;      // the looper number being pressed or dragged (a host parameter)
    bool fNumberMoved = false;  // ... dragged, not just clicked
    int fScrollNumber = -1;     // the looper number the wheel last turned, and the part of a notch left over
    float fScrollNumberPart = 0.0f;
    std::chrono::steady_clock::time_point fScrollNumberAt {};
    std::string fLooperSavePath;
    uint32_t fLooperSaveRequest = 0;
    bool fLooperSavePending = false;
    std::chrono::steady_clock::time_point fLooperSaveAt {};
    bool fRetiredDrums = false; // a project had Drum Triggers (removed): the DSP gets the chain without them
    std::vector<int> fRetiredPolyChips; // slots of a project's Poly Chips, now Chip Synths: their controls go to the host
    std::optional<LooperSettings> fRetiredLooper; // a project's Looper block's settings, for the global looper
    std::optional<CapoSettings> fRetiredCapo;     // a project's Capo block's shift, for Retune
    std::optional<RetiredPedal> fRetiredHum;      // a project's Hum Eliminator block's settings, for the global one
    // the loop's waveform as the DSP streams it (looperOutput()): a lane per pass, of the loop of generation
    // fLooperGeneration (-1 before the state arrives)
    uint8_t fLooperWave[kLooperWaveLanes][kLooperWaveColumns] {};
    int fLooperGeneration = -1;
    float fLooperStart = 0.0f;  // where Play starts the loop, as this UI set it (the start once the loop's gone)
    int fLooperDeleteArmed = -1; // the pass whose × asks "Delete?", waiting for its second click
    std::chrono::steady_clock::time_point fLooperDeleteArmedAt, fLooperKeepWaveUntil;
    std::chrono::steady_clock::time_point fTapAt, fBeatAt;

    // tuner display
    TunerDisplay fTunerDisplay;
    float fTunerCents = 0.0f;
    float fNeedleCents = 0.0f;
    int fTunerNote = -1; // MIDI note

    // hover help: the control under the mouse (kind -1: none with help) and since when
    static constexpr std::chrono::milliseconds kHelpDelay { 600 };
    static constexpr std::chrono::milliseconds kFretboardLinger { 1500 };
    int fFretboardParam = -1; // the Threshold knob being turned (showFretboard())
    Rect fFretboardKnob {};
    Rect fFretboardRect {};       // where it's drawn; empty while it isn't
    bool fFretboardHover = false; // the mouse rests on the knob, so its help is up too
    std::chrono::steady_clock::time_point fFretboardUntil;
    int fHelpKind = -1;
    uintptr_t fVsyncDrawable = 0;
#ifdef _WIN32
    static constexpr std::chrono::milliseconds kMinFrameGap { 7 };
    std::chrono::steady_clock::time_point fLastDrawn;
    bool fRepaintLater = false;
#endif
    uintptr_t fCursorDrawable = 0; // the window given its arrow cursor (defineArrowCursor())

    // frame-rate readout (LUNAR_RIG_SHOW_FPS)
    const bool fShowFps = [] {
        const char* value = std::getenv("LUNAR_RIG_SHOW_FPS");
        return value != nullptr && value[0] != '\0' && value[0] != '0';
    }();
    int fIdleCount = 0;
    int fMotionCount = 0; // mouse motion events
    int fFpsFrames = 0;
    float fFpsMaxGap = 0.0f;
    float fFpsDrawMs = 0.0f;
    std::chrono::steady_clock::time_point fFpsSince = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point fFpsLastFrame = std::chrono::steady_clock::now();
    char fFpsText[128] = "measuring…";
    int fHelpIndex = -1;
    std::chrono::steady_clock::time_point fHelpSince;
    bool fHelpShown = false;

    bool fInClipLatched = false;
    bool fOutClipLatched = false;
    std::array<HeldPeak, 4> fHeldPeaks; // the meters' (heldPeak())

    uint32_t fInstanceId = 0;
    bool fGotChainState = false;
    bool fDefaultPending = false; // the default preset may still be loaded (a new instance)
    NanoImage fBackground;
    bool fBackgroundTried = false;
    NanoImage fLogoMoon, fLogoMark, fLogoMarkIris, fLogoMeteor, fLogoWordmark, fLogoDayMoon;
    bool fLogoTried = false;
    bool fDimControls = false; // drawing a bypassed block's controls (dimmed())
    std::vector<MigratedSlot> fMigratedSlots; // the host's chain had blocks without their later controls (slots; kMigrations)
    std::optional<std::chrono::steady_clock::time_point> fMigrationSince; // waiting for the host's values since
    std::chrono::steady_clock::time_point fOpenedAt = std::chrono::steady_clock::now();
    std::vector<std::string> fPresetFolders;  // Save Preset dialog
    std::vector<std::string> fMenuPresets;    // the preset menu's presets, by MenuEntry::arg
    float fPresetButtonX = 140.0f;
    std::vector<PresetEntry> fPresetList;     // Presets dialog
    std::string fPresetDeleteArmed;           // the preset whose Delete was clicked once (Presets dialog)
    std::string fPresetRenaming;              // the preset whose name is being edited (Presets dialog); empty: none
    std::vector<PresetPlace> fPresetPlaces;   // drawn last, for hit indices
    PresetPlace fPresetPlace;                 // the one shown
    std::vector<PresetEntry> fPresetRows;     // the presets listed, drawn last, for hit indices
    std::string fPresetPick;                  // the picked preset's path, "" for none
    std::string fPresetClicked;               // the preset the last click was on: a second one loads it
    std::string fPressPreset;                 // the preset under a press, which a drag moves to a folder
    bool fDraggingPreset = false;
    bool fPresetMoving = false;               // Move was pressed: the next folder clicked is where it goes
    bool fPresetNewFolder = false;            // typing a new folder's name
    bool fPresetShowPick = false, fPresetShowPlace = false; // scroll to them at the next draw
    float fPresetFolderScroll = 0.0f, fPresetFolderMaxScroll = 0.0f;
    Rect fPresetFolderPane {};
    bool fTouchFolderScroll = false;          // touch mode: dragging the folders
    std::string fPresetPreviewPath;           // the preset fPresetPreview was read from
    std::optional<Preset> fPresetPreview;
    // Images dialog: the user's images for the block at fImagesBlock (its kind's library)
    BlockRef fImagesBlock;
    ImageKind fImageKind = ImageKind::Pedal;
    std::vector<UserImage> fImageList;
    std::string fImageDeleteArmed;            // the image whose Delete was clicked once
    std::string fImageBrowseDir;              // where the last added image was
    // Cab Image dialog: the IR whose cab image is picked, the dialog to go back to, and which sizes are shown
    std::string fCabHash;
    std::string fCabPath;
    Dialog fCabReturn = Dialog::None;
    float fCabReturnScroll = 0.0f;
    std::array<bool, kCabSizes.size()> fCabOpen {};
    // Add Block's live preview (previewBlock())
    bool fPreviewing = false;      // a picked block is in the chain, to be kept or taken out
    ChainState fPreviewBase;       // the chain before it
    int fPreviewBaseSelected = -1;
    Section fPreviewSection = Section::Pre;
    int fPreviewPosition = kMaxBlocks;
    int fPreviewReplaceSlot = -1;
    std::string fPickKey;          // the picked row or item (pickKey()); empty: none
    std::string fPickLabel;        // its name, for the dialog's footer

    // TONE3000 (owner, 2026-12-07; docs/Architecture.md, "TONE3000"): the service, made when it's first needed (its
    // sign-in is read from the system's keychain), and Add Block's TONE3000 pane
    std::unique_ptr<t3k::Service> fT3k;
    enum class T3kView { List, Details };
    bool fT3kPane = false;                 // Add Block shows TONE3000 in place of a category
    T3kView fT3kView = T3kView::List;
    t3k::List fT3kList = t3k::List::Favorited;
    int64_t fT3kTone = 0;                  // the tone whose details are shown
    std::string fT3kFormat = "nam";        // what Browse TONE3000 looks for: "nam" or "ir"
    int64_t fT3kPendingModel = 0;          // the model picked in the details, downloading, to be heard when it's here
    bool fT3kCommitPending = false;        // ... and kept (it was double-clicked)
    std::optional<t3k::BlockOrigin> fT3kRedownload; // a block's model to get again once signed in
    std::vector<std::string> fT3kLinks;    // the TONE3000 pages Hit::T3kLink opens, this frame
    std::map<std::string, std::unique_ptr<NanoImage>> fT3kImages; // tone images and avatars, by URL (memory only)
    NanoImage fT3kLogo, fT3kMark;
    bool fT3kLogosTried = false;
    bool fScrollToPick = false;    // scroll the list to show it (picked with the arrow keys)
    BeatRing fBeatRing;            // the metronome's ring of beats, as drawn, its centre and radii
    float fBeatRingX = 0.0f, fBeatRingY = 0.0f, fBeatRingInner = 0.0f, fBeatRingOuter = 0.0f;
    ItemGrid fItemGrid;            // the block types' grid, as drawn
    std::vector<Field> fDrawnFields;
    // the phase check (pollPhaseCheck()): what it should be for, what it was last started for, its result and what that
    // was for
    PhaseWorker fPhaseWorker;
    std::string fPhaseWanted, fPhaseStarted, fPhaseKey;
    PhaseResult fPhase;
    std::chrono::steady_clock::time_point fPhaseChangedAt; // the text fields drawn this frame, in order (Tab moves through them)
    PhotoKind fCabKind = PhotoKind::Cab; // the dialog picks a NAM pedal's generic pedal image or an amp's head instead
    bool fCabStack = false;              // for an amp: it shows a half stack by default (showsHalfStack())

    std::chrono::steady_clock::time_point fChainChangedAt = std::chrono::steady_clock::now();
    bool fStatusPending = true;
    std::chrono::steady_clock::time_point fHeartbeatAt {}; // when the audio heartbeat last moved
    bool fAudioShownRunning = false;

    DISTRHO_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LunarRigUI)
};

UI* createUI()
{
    return new LunarRigUI();
}

END_NAMESPACE_DISTRHO
