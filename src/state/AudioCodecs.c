// SPDX-License-Identifier: MIT
// Copyright (c) 2026 singularity098

// The implementations of the audio decoders the Sampler reads its samples with (SampleDecoder.cpp): dr_wav, dr_flac
// and dr_mp3 (deps/dr_libs, public domain or MIT-0). Decoding only, from memory; built as C in a library of their own,
// without our warnings. (Ogg Vorbis isn't read: stb_vorbis corrupted the heap on mutated files, 2026-12-09.)

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#define DR_WAV_NO_WCHAR
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_WCHAR
#include "dr_flac.h"

#define DR_MP3_IMPLEMENTATION
#define DR_MP3_NO_STDIO
#include "dr_mp3.h"
