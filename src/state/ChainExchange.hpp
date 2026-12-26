// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace lunarrig {

// A second route for the chain between UI and DSP, for hosts that don't deliver the UI's state messages to the
// DSP (Reaper's LV2 hosting). The UI writes the chain to a per-instance file and bumps the Chain Revision parameter,
// which every host delivers; the DSP takes the file when the revision changes. The DSP writes the chain it runs to a
// file of its own, so a newly opened UI can read it.
//
// Two files, one written by each side (2026-12-26). With one for both, the DSP wrote the chain it had just built over
// a newer edit it hadn't read yet: a second edit within the time a model takes to load was lost.
//
// UI and DSP always run on the same machine, so a temporary file is enough. Each plugin instance picks a random
// ID when it starts, so files from earlier sessions are never picked up.

// The folder the files are in: one per user, as another user's couldn't be written to
std::filesystem::path chainExchangeDir();

// The DSP's: the chain it runs. Atomic (temporary file + rename); false on failure.
bool writeChainExchange(uint32_t instanceId, const std::string& json);
std::optional<std::string> readChainExchange(uint32_t instanceId);

// The UI's: an edit for the DSP. A newer one replaces one not taken yet.
bool writeChainEdit(uint32_t instanceId, const std::string& json);

// DSP: the edit waiting, taken so it's read once (Chain Revision can also change without an edit: the host restores
// it with a project, whose own chain mustn't be replaced by an old edit). nullopt if there's none; `busy` is set
// if there is but it couldn't be taken just now (Windows, while the UI writes it): try again.
std::optional<std::string> takeChainEdit(uint32_t instanceId, bool& busy);
// DSP: done with the edit it took (it's in writeChainExchange()'s file now, or was no good)
void finishChainEdit(uint32_t instanceId);
// DSP: another chain has taken over (a project's, a footswitch's preset): an edit still waiting was of the one before
void discardChainEdit(uint32_t instanceId);

// UI: the newest chain there is: an edit the DSP hasn't finished with, else the one it runs
std::optional<std::string> readLatestChain(uint32_t instanceId);

// DSP: the instance is gone
void removeChainExchange(uint32_t instanceId);

// Instance IDs and revisions travel as float parameters, so they stay below 2^24 (exact in a float)
constexpr uint32_t kMaxExchangeValue = (1u << 24) - 1;

} // namespace lunarrig
