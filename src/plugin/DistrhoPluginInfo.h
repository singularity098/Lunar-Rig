// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#define DISTRHO_PLUGIN_BRAND   "Lunar Magma"
#define DISTRHO_PLUGIN_NAME    "Lunar Rig"
#define DISTRHO_PLUGIN_URI     "https://github.com/singularity098/lunar-rig"
#define DISTRHO_PLUGIN_CLAP_ID "com.github.singularity098.lunar-rig"

#define DISTRHO_PLUGIN_BRAND_ID  S098
#define DISTRHO_PLUGIN_UNIQUE_ID NMsy

// Amp simulation: hosts file it under Simulator (LV2; without a category lilv took doap:Project for its class)
#define DISTRHO_PLUGIN_LV2_CATEGORY "lv2:SimulatorPlugin"

#define DISTRHO_PLUGIN_HAS_UI       1
#define DISTRHO_PLUGIN_IS_RT_SAFE   1
#define DISTRHO_PLUGIN_NUM_INPUTS   2
#define DISTRHO_PLUGIN_NUM_OUTPUTS  2
#define DISTRHO_PLUGIN_WANT_STATE   1
#define DISTRHO_PLUGIN_WANT_FULL_STATE 1
#define DISTRHO_PLUGIN_WANT_LATENCY 1
#define DISTRHO_PLUGIN_WANT_TIMEPOS 1
#define DISTRHO_PLUGIN_WANT_MIDI_INPUT 1
#define DISTRHO_PLUGIN_WANT_MIDI_OUTPUT 1 // the MIDI Out block's notes, for synths after the plugin
// MIDI-mapped parameter changes are reported back to the host (VST3; LV2 hosts with ctrlInPortChangeRequest)
#define DISTRHO_PLUGIN_WANT_PARAMETER_VALUE_CHANGE_REQUEST 1

#define DISTRHO_UI_USE_NANOVG      1
#define DISTRHO_UI_FILE_BROWSER    1
#define DISTRHO_UI_USER_RESIZABLE  1
#define DISTRHO_UI_DEFAULT_WIDTH   1200
#define DISTRHO_UI_DEFAULT_HEIGHT  720

// Smallest window size, in logical (unscaled) pixels
#define LUNAR_RIG_UI_MIN_WIDTH  900
#define LUNAR_RIG_UI_MIN_HEIGHT 560
