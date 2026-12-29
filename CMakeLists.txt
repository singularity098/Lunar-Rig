cmake_minimum_required(VERSION 3.24)

# macOS: a universal binary (Apple Silicon and Intel) by default, for macOS 11 and later (C++20's atomic wait)
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Architectures to build for")
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Oldest macOS to run on")
endif()

project(LunarRig VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# DPF uses GNU extensions (typeof) in its UI code
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Windows: the C++ runtime goes into the plugin, so nobody needs Microsoft's redistributable for it to load. The policy
# makes DPF, which asks for an older CMake, follow it too.
set(CMAKE_POLICY_DEFAULT_CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Linux and Windows: x86-64 only. macOS: arm64 and x86-64 (see docs/Requirements.md).
if(APPLE)
  foreach(arch ${CMAKE_OSX_ARCHITECTURES})
    if(NOT arch MATCHES "^(arm64|x86_64)$")
      message(FATAL_ERROR "Lunar Rig builds for arm64 and x86_64 on macOS (found ${arch})")
    endif()
  endforeach()
elseif(NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  message(FATAL_ERROR "Lunar Rig only supports x86-64 (found ${CMAKE_SYSTEM_PROCESSOR})")
endif()

# AVX2/FMA is a hard requirement on x86-64 (see docs/Requirements.md). No fast-math on any platform: the engine
# relies on IEEE behaviour, and all platforms should compute the same results.
if(MSVC)
  add_compile_options(/arch:AVX2 /utf-8)
  add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
elseif(APPLE)
  # only for the Intel half of a universal binary (SHELL: keeps CMake from merging the repeated -Xarch_x86_64)
  add_compile_options("SHELL:-Xarch_x86_64 -mavx2" "SHELL:-Xarch_x86_64 -mfma")
  add_compile_definitions(GL_SILENCE_DEPRECATION)
else()
  add_compile_options(-mavx2 -mfma)
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Dependencies

# Our patches to submodules (patches/<name>/, see the README there), applied to the submodule's checkout once, in
# name order, skipping ones already applied. When one doesn't apply, the checkout probably has an older version of our
# patches (even a reworded comment in a patch does it), so it's reset (its changes are
# saved in the build folder first) and all of them are applied afresh. --ignore-whitespace lets them apply to a Windows checkout with CRLF line endings.
# Both submodules' apply everywhere: NAM Core's (bounds-checked weight loading) is a safety fix, and one of DPF's tells
# VST3 and AU hosts about latency changes (its other one only changes Linux code, guarded).
find_package(Git REQUIRED)
function(lunar_rig_try_patches dir patches failed_patch)
  set(${failed_patch} "" PARENT_SCOPE)
  foreach(patch ${patches})
    execute_process(COMMAND ${GIT_EXECUTABLE} apply --ignore-whitespace --reverse --check ${patch}
                    WORKING_DIRECTORY ${dir} RESULT_VARIABLE applied OUTPUT_QUIET ERROR_QUIET)
    if(NOT applied EQUAL 0)
      execute_process(COMMAND ${GIT_EXECUTABLE} apply --ignore-whitespace ${patch}
                      WORKING_DIRECTORY ${dir} RESULT_VARIABLE failed ERROR_VARIABLE error)
      if(NOT failed EQUAL 0)
        message(STATUS "${patch} doesn't apply:\n${error}")
        set(${failed_patch} ${patch} PARENT_SCOPE)
        return()
      endif()
      message(STATUS "Applied ${patch}")
    endif()
  endforeach()
endfunction()
function(lunar_rig_apply_patches submodule patch_dir)
  set(dir ${CMAKE_CURRENT_SOURCE_DIR}/deps/${submodule})
  file(GLOB patches ${CMAKE_CURRENT_SOURCE_DIR}/patches/${patch_dir}/*.patch)
  list(SORT patches)
  lunar_rig_try_patches(${dir} "${patches}" failed_patch)
  # only a real submodule checkout: without its own .git, these commands would act on this repository
  if(failed_patch AND EXISTS ${dir}/.git)
    set(backup ${CMAKE_CURRENT_BINARY_DIR}/${submodule}-before-reset.patch)
    message(STATUS "Resetting deps/${submodule} to apply our patches afresh (what it had is in ${backup})")
    execute_process(COMMAND ${GIT_EXECUTABLE} add -N . WORKING_DIRECTORY ${dir})   # so the diff has new files too
    execute_process(COMMAND ${GIT_EXECUTABLE} diff --binary WORKING_DIRECTORY ${dir}
                    OUTPUT_FILE ${backup} RESULT_VARIABLE failed)
    execute_process(COMMAND ${GIT_EXECUTABLE} reset -q WORKING_DIRECTORY ${dir})
    if(NOT failed EQUAL 0)
      message(FATAL_ERROR "Can't save deps/${submodule}'s changes to ${backup}, so it wasn't reset")
    endif()
    execute_process(COMMAND ${GIT_EXECUTABLE} checkout -q -- . WORKING_DIRECTORY ${dir})
    execute_process(COMMAND ${GIT_EXECUTABLE} clean -fdq WORKING_DIRECTORY ${dir})
    lunar_rig_try_patches(${dir} "${patches}" failed_patch)
  endif()
  if(failed_patch)
    message(FATAL_ERROR "Can't apply ${failed_patch} to deps/${submodule} (was the submodule updated?)")
  endif()
endfunction()
lunar_rig_apply_patches(DPF dpf)
lunar_rig_apply_patches(NeuralAmpModelerCore nam)

add_subdirectory(deps/DPF)

# NeuralAmpModelerCore is built as a static library from its sources; its own CMake also builds tools we don't need
set(NAM_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/NeuralAmpModelerCore)
file(GLOB_RECURSE NAM_SOURCES CONFIGURE_DEPENDS ${NAM_DIR}/NAM/*.cpp)
add_library(nam STATIC ${NAM_SOURCES})
target_include_directories(nam PUBLIC ${NAM_DIR})
target_include_directories(nam SYSTEM PUBLIC
  ${NAM_DIR}/Dependencies             # <nlohmann/json.hpp>
  ${NAM_DIR}/Dependencies/eigen
  ${NAM_DIR}/Dependencies/nlohmann)   # NAM includes "json.hpp"
target_compile_definitions(nam PUBLIC NAM_ENABLE_A2_FAST NAM_SAMPLE_FLOAT)

# FFTConvolver: zero-latency partitioned convolution for the IR block
set(FFTCONVOLVER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/FFTConvolver)
add_library(fftconvolver STATIC
  ${FFTCONVOLVER_DIR}/AudioFFT.cpp
  ${FFTCONVOLVER_DIR}/FFTConvolver.cpp
  ${FFTCONVOLVER_DIR}/TwoStageFFTConvolver.cpp
  ${FFTCONVOLVER_DIR}/Utilities.cpp)
target_include_directories(fftconvolver SYSTEM PUBLIC ${FFTCONVOLVER_DIR})

# miniz: reading zip files in the library. Its CMake generates miniz_export.h; we only need an empty export macro.
set(MINIZ_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/miniz)
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/miniz/miniz_export.h "#pragma once\n#define MINIZ_EXPORT\n")
add_library(miniz STATIC
  ${MINIZ_DIR}/miniz.c
  ${MINIZ_DIR}/miniz_tdef.c
  ${MINIZ_DIR}/miniz_tinfl.c
  ${MINIZ_DIR}/miniz_zip.c)
target_include_directories(miniz SYSTEM PUBLIC ${MINIZ_DIR} ${CMAKE_CURRENT_BINARY_DIR}/miniz)
# 64-bit file offsets, so large archives work
target_compile_definitions(miniz PUBLIC MINIZ_NO_ZLIB_COMPATIBLE_NAMES _LARGEFILE64_SOURCE)

# xxHash: content hashes (XXH3-128) for favorites and missing-file matching; header-only
add_library(xxhash INTERFACE)
target_include_directories(xxhash SYSTEM INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/deps/xxHash)

# libwebp: decoding the built-in images (WebP; DPF's stb_image reads only JPEG and PNG). Only the decoder is built, from
# the lists in its src/*/Makefile.am. Without HAVE_CONFIG_H its SSE2/SSE4.1/AVX2/NEON code is chosen by the compiler's
# own macros (src/dsp/cpu.h), so every architecture of a macOS universal build gets its own; the other files compile empty.
set(WEBP_DIR ${CMAKE_CURRENT_SOURCE_DIR}/deps/libwebp)
set(WEBP_DSP_SOURCES alpha_processing cpu dec dec_clip_tables filters lossless rescaler upsampling yuv
  alpha_processing_sse2 dec_sse2 filters_sse2 lossless_sse2 rescaler_sse2 upsampling_sse2 yuv_sse2
  alpha_processing_sse41 dec_sse41 lossless_sse41 upsampling_sse41 yuv_sse41
  lossless_avx2
  alpha_processing_neon dec_neon filters_neon lossless_neon rescaler_neon upsampling_neon yuv_neon)
set(WEBP_UTILS_SOURCES bit_reader_utils color_cache_utils filters_utils huffman_utils palette quant_levels_dec_utils
  rescaler_utils random_utils thread_utils utils)
set(WEBP_DEC_SOURCES alpha_dec buffer_dec frame_dec idec_dec io_dec quant_dec tree_dec vp8_dec vp8l_dec webp_dec)
list(TRANSFORM WEBP_DSP_SOURCES PREPEND ${WEBP_DIR}/src/dsp/)
list(TRANSFORM WEBP_UTILS_SOURCES PREPEND ${WEBP_DIR}/src/utils/)
list(TRANSFORM WEBP_DEC_SOURCES PREPEND ${WEBP_DIR}/src/dec/)
set(WEBP_SOURCES ${WEBP_DSP_SOURCES} ${WEBP_UTILS_SOURCES} ${WEBP_DEC_SOURCES})
list(TRANSFORM WEBP_SOURCES APPEND .c)
add_library(webpdecoder STATIC ${WEBP_SOURCES})
target_include_directories(webpdecoder PRIVATE ${WEBP_DIR})
target_include_directories(webpdecoder SYSTEM PUBLIC ${WEBP_DIR}/src)

# The Sampler's audio decoders: dr_wav, dr_flac, dr_mp3 (deps/dr_libs, public domain or MIT-0), decoding from memory
# only (src/state/AudioCodecs.c has their implementations; SampleDecoder.cpp uses them)
add_library(audiocodecs STATIC src/state/AudioCodecs.c)
target_include_directories(audiocodecs SYSTEM PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/deps/dr_libs)
# dr_flac's prediction overflows int on damaged files (fuzzing, 2026-12-09): wrapping is what it expects, so make it
# defined rather than undefined behaviour
target_compile_options(audiocodecs PRIVATE $<$<NOT:$<C_COMPILER_ID:MSVC>>:-fwrapv>)

# ---------------------------------------------------------------------------------------------------------------------
# Engine (DSP and state, independent of DPF so it can be unit tested)

add_library(lunar-rig-engine STATIC
  src/engine/BlockRegistry.cpp
  src/engine/PhaseCheck.cpp
  src/engine/blocks/AmbientBlocks.cpp
  src/engine/blocks/AnalogDelayBlock.cpp
  src/engine/blocks/ReverseReverbBlock.cpp
  src/engine/blocks/BarberPoleBlock.cpp
  src/engine/blocks/BitcrusherBlock.cpp
  src/engine/blocks/ChorusBlock.cpp
  src/engine/blocks/CloudBlocks.cpp
  src/engine/blocks/CompBlocks.cpp
  src/engine/blocks/CompressorBlock.cpp
  src/engine/blocks/DelayBlock.cpp
  src/engine/blocks/DelayFxBlocks.cpp
  src/engine/blocks/DoppelgangerBlock.cpp
  src/engine/blocks/DoublerBlock.cpp
  src/engine/blocks/DiBlocks.cpp
  src/engine/blocks/DriveBlocks.cpp
  src/engine/blocks/EchoBlocks.cpp
  src/engine/blocks/EqBlocks.cpp
  src/engine/blocks/EnhancerBlock.cpp
  src/engine/blocks/PickupSwapBlock.cpp
  src/engine/blocks/FeedbackBlock.cpp
  src/engine/blocks/FilterBlock.cpp
  src/engine/blocks/FlangerBlock.cpp
  src/engine/blocks/GateBlock.cpp
  src/engine/blocks/HumEliminatorBlock.cpp
  src/engine/blocks/InstrumentBlocks.cpp
  src/engine/blocks/PerformedBlocks.cpp
  src/engine/blocks/PianoBlock.cpp
  src/engine/blocks/StruckSynth.cpp
  src/engine/blocks/XylophoneBlock.cpp
  src/engine/blocks/BanjoBlock.cpp
  src/engine/blocks/BassBlock.cpp
  src/engine/blocks/OrganBlock.cpp
  src/engine/blocks/SamplerBlock.cpp
  src/engine/blocks/IrBlock.cpp
  src/engine/blocks/LaserWhammyBlock.cpp
  src/engine/blocks/LooperBlock.cpp
  src/engine/blocks/MidiOutBlock.cpp
  src/engine/blocks/ModSweeperBlock.cpp
  src/engine/blocks/ChipSynthBlock.cpp
  src/engine/blocks/MoreSynthBlocks.cpp
  src/engine/blocks/NamBlock.cpp
  src/engine/blocks/OctaveBlock.cpp
  src/engine/blocks/PhaserBlock.cpp
  src/engine/blocks/PitchBlocks.cpp
  src/engine/blocks/RetuneBlock.cpp
  src/engine/blocks/PlayedBlocks.cpp
  src/engine/blocks/ResonatorBlocks.cpp
  src/engine/blocks/ReverbBlock.cpp
  src/engine/blocks/RhythmBlocks.cpp
  src/engine/blocks/RingModBlock.cpp
  src/engine/blocks/RotaryBlock.cpp
  src/engine/blocks/SpringReverbBlock.cpp
  src/engine/blocks/SynthBlock.cpp
  src/engine/blocks/SynthBlocks.cpp
  src/engine/blocks/TalkBoxBlock.cpp
  src/engine/blocks/TextureBlocks.cpp
  src/engine/blocks/AcousticBlock.cpp
  src/engine/blocks/TimeFxBlocks.cpp
  src/engine/blocks/TremoloBlock.cpp
  src/engine/blocks/VolumeBlocks.cpp
  src/engine/blocks/WahBlocks.cpp
  src/engine/blocks/WarbleBlock.cpp
  src/engine/Engine.cpp
  src/engine/ParallelWorker.cpp
  src/engine/TempoSync.cpp
  src/engine/metronome/Metronome.cpp
  src/engine/tuner/PitchDetector.cpp
  src/engine/dsp/HumField.cpp
  src/engine/dsp/NoteNetWeights.cpp
  src/engine/dsp/PartialModel.cpp
  src/engine/dsp/SpectralHold.cpp
  src/engine/dsp/PerformedTone.cpp
  src/engine/tuner/Tuner.cpp
  src/engine/Params.cpp
  src/state/ChainExchange.cpp
  src/state/ChainMigration.cpp
  src/state/ChainState.cpp
  src/state/HumProfiles.cpp
  src/state/Ink.cpp
  src/state/Library.cpp
  src/state/LibraryScanner.cpp
  src/state/AudioFile.cpp
  src/state/SampleDecoder.cpp
  src/state/SampleBrowser.cpp
  src/state/Paths.cpp
  src/state/Preset.cpp
  src/state/Settings.cpp
  src/state/Sha256.cpp
  src/state/Tone3000.cpp
  src/state/UpdateCheck.cpp
  src/state/UserImages.cpp)
target_include_directories(lunar-rig-engine PUBLIC src)
# TONE3000's publishable key for this integration (t3k_pub_..., made in TONE3000's Settings > API Keys): the OAuth
# client_id. Publishable keys are meant to ship in apps; never put a secret key (t3k_cs_...) here. Empty: TONE3000
# shows as unavailable.
# The owner's publishable key (a public OAuth client id, safe to ship; given 2026-12-07). Never the secret key.
set(LUNAR_RIG_TONE3000_CLIENT_ID "t3k_pub_MIfTxfnh5jNh4F33eHErHdt4OjnGJwpZ" CACHE STRING
    "TONE3000 publishable key (OAuth client_id) for the integration; empty leaves TONE3000 out")
if(LUNAR_RIG_TONE3000_CLIENT_ID)
  if(LUNAR_RIG_TONE3000_CLIENT_ID MATCHES "^t3k_cs_")
    message(FATAL_ERROR "LUNAR_RIG_TONE3000_CLIENT_ID is a secret key: use the publishable key (t3k_pub_...)")
  endif()
  set_source_files_properties(src/state/Tone3000.cpp PROPERTIES
    COMPILE_DEFINITIONS "LUNAR_RIG_TONE3000_CLIENT_ID=\"${LUNAR_RIG_TONE3000_CLIENT_ID}\"")
endif()
# The plugin's version (project VERSION above), and which build of it this is: CI sets APP_BUILD (the build
# workflow's run number) and APP_CHANNEL (release for a v* tag, else dev) in the environment, read when configuring.
# Anything compiled by hand is a local build. Hosts are told the version only.
set(LUNAR_RIG_BUILD 0)
set(LUNAR_RIG_CHANNEL "local")
if("$ENV{APP_BUILD}" MATCHES "^[1-9][0-9]*$" AND "$ENV{APP_CHANNEL}" MATCHES "^(release|dev)$")
  set(LUNAR_RIG_BUILD "$ENV{APP_BUILD}")
  set(LUNAR_RIG_CHANNEL "$ENV{APP_CHANNEL}")
endif()
target_compile_definitions(lunar-rig-engine PUBLIC LUNAR_RIG_VERSION="${PROJECT_VERSION}"
  LUNAR_RIG_BUILD=${LUNAR_RIG_BUILD} LUNAR_RIG_CHANNEL="${LUNAR_RIG_CHANNEL}"
  LUNAR_RIG_VERSION_MAJOR=${PROJECT_VERSION_MAJOR} LUNAR_RIG_VERSION_MINOR=${PROJECT_VERSION_MINOR}
  LUNAR_RIG_VERSION_PATCH=${PROJECT_VERSION_PATCH})
# Whole archive: NAM Core registers its model architectures from static initializers, which the linker would
# otherwise drop ("No config parser registered for architecture")
find_package(Threads REQUIRED)
target_link_libraries(lunar-rig-engine PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,nam>" fftconvolver miniz xxhash audiocodecs
  Threads::Threads)

# Adds to a list of files to embed a file naming them all, so taking one away re-embeds the rest: its own absence from a
# command's DEPENDS doesn't
function(lunar_rig_rebuild_on_removal list)
  set(names ${CMAKE_CURRENT_BINARY_DIR}/generated/${list}.txt)
  file(CONFIGURE OUTPUT ${names} CONTENT "${${list}}\n" @ONLY) # (written only when it changes)
  set(${list} ${${list}} ${names} PARENT_SCOPE)
endfunction()

# Sounds embedded as byte arrays at build time: the Fart pedal's samples (tools/prepare_fart_samples.py), the Piano's
# (tools/prepare_piano_samples.py), the Xylophone's and the Banjo's (tools/prepare_xylophone_samples.py, tools/prepare_struck_samples.py), the Bass's (tools/prepare_bass_samples.py), and what the winds and strings
# play from (tools/prepare_instruments.py)
function(lunar_rig_embed_samples name folder ext function header)
  file(GLOB ${name}Files CONFIGURE_DEPENDS resources/${folder}/*.${ext})
  lunar_rig_rebuild_on_removal(${name}Files)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/generated/${name}.cpp)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/${folder} -DEXT=${ext} -DFUNCTION=${function}
            -DHEADER=${header} -DOUT=${out} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedSamples.cmake
    DEPENDS ${${name}Files} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedSamples.cmake
    COMMENT "Embedding resources/${folder}"
    VERBATIM)
  target_sources(lunar-rig-engine PRIVATE ${out})
endfunction()
lunar_rig_embed_samples(FartSamples farts wav builtinFartSample engine/blocks/FartSamples.hpp)
lunar_rig_embed_samples(InstrumentFiles instruments bin builtinInstrument engine/dsp/InstrumentFiles.hpp)
lunar_rig_embed_samples(PianoSamples piano mp3 builtinPianoSample engine/dsp/InstrumentFiles.hpp)
lunar_rig_embed_samples(XylophoneSamples xylophone mp3 builtinXylophoneSample engine/dsp/InstrumentFiles.hpp)
lunar_rig_embed_samples(BanjoSamples banjo mp3 builtinBanjoSample engine/dsp/InstrumentFiles.hpp)
lunar_rig_embed_samples(BassSamples bass mp3 builtinBassSample engine/dsp/InstrumentFiles.hpp)

# The built-in library files (state/BuiltinNams.hpp), embedded as byte arrays at build time: the NAM models in resources/nam/
# (made by tools/prepare_builtin_nams.py), the Sampler's sounds in resources/sounds/ (tools/prepare_sampler_sounds.py) and
# the presets in resources/presets/
function(lunar_rig_embed_library name folder ext function)
  file(GLOB ${name}Files CONFIGURE_DEPENDS resources/${folder}/*.${ext})
  lunar_rig_rebuild_on_removal(${name}Files)
  set(out ${CMAKE_CURRENT_BINARY_DIR}/generated/${name}.cpp)
  add_custom_command(
    OUTPUT ${out}
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/${folder} -DEXT=${ext} -DFUNCTION=${function}
            -DOUT=${out} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedNams.cmake
    DEPENDS ${${name}Files} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedNams.cmake
    COMMENT "Embedding resources/${folder}"
    VERBATIM)
  target_sources(lunar-rig-engine PRIVATE ${out})
endfunction()
lunar_rig_embed_library(BuiltinNams nam nam builtinNams)
lunar_rig_embed_library(BuiltinSounds sounds flac builtinSounds)
lunar_rig_embed_library(BuiltinPresets presets json builtinPresetFiles)
lunar_rig_embed_library(BuiltinSynthPresets presets/Synth json builtinSynthPresetFiles)

set(LUNAR_RIG_WARNINGS $<IF:$<CXX_COMPILER_ID:MSVC>,/W4,-Wall -Wextra -Wpedantic>)
target_compile_options(lunar-rig-engine PRIVATE ${LUNAR_RIG_WARNINGS})

# ---------------------------------------------------------------------------------------------------------------------
# Plugin

# Audio Units only exist on macOS (Logic and GarageBand load nothing else)
set(LUNAR_RIG_FORMATS lv2 vst3)
if(APPLE)
  list(APPEND LUNAR_RIG_FORMATS au)
endif()

# The built-in speaker cabinet images for IR blocks: resources/cabs/ (made by
# tools/blender/gear_space.py), embedded as byte arrays at build time (cmake/EmbedBlockImages.cmake), so only the WebPs
# are committed
file(GLOB LUNAR_RIG_CAB_IMAGES CONFIGURE_DEPENDS resources/cabs/*.webp resources/cabs/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_CAB_IMAGES)
set(LUNAR_RIG_CAB_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/CabImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_CAB_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/cabs -DOUT=${LUNAR_RIG_CAB_IMAGES_CPP} -DKIND=Cab
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_CAB_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the cab images"
  VERBATIM)
# The built-in generic pedal images for NAM pedals and pedals awaiting their own photo: resources/pedals/ (made by
# tools/blender/decal_pedals.py), the same way
file(GLOB LUNAR_RIG_PEDAL_IMAGES CONFIGURE_DEPENDS resources/pedals/*.webp resources/pedals/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_PEDAL_IMAGES)
set(LUNAR_RIG_PEDAL_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/PedalImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_PEDAL_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/pedals -DOUT=${LUNAR_RIG_PEDAL_IMAGES_CPP}
          -DKIND=Pedal -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_PEDAL_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the generic pedal images"
  VERBATIM)
# The built-in amp images for NAM amp models: resources/amps/ (made by tools/blender/gear_space.py), the same way
file(GLOB LUNAR_RIG_AMP_IMAGES CONFIGURE_DEPENDS resources/amps/*.webp resources/amps/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_AMP_IMAGES)
set(LUNAR_RIG_AMP_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/AmpImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_AMP_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/amps -DOUT=${LUNAR_RIG_AMP_IMAGES_CPP}
          -DKIND=Amp -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_AMP_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the amp images"
  VERBATIM)
# The rendered amps' pointers and lights: resources/amps/parts/ (tools/blender/gear_space.py), and the rendered pedals'
# (decal_pedals.py)
file(GLOB LUNAR_RIG_AMP_PART_IMAGES CONFIGURE_DEPENDS resources/amps/parts/*.webp resources/amps/parts/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_AMP_PART_IMAGES)
set(LUNAR_RIG_AMP_PART_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/AmpPartImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_AMP_PART_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/amps/parts
          -DOUT=${LUNAR_RIG_AMP_PART_IMAGES_CPP} -DKIND=AmpPart -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_AMP_PART_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the rendered amps' and pedals' parts"
  VERBATIM)
# The pedals' paint layers, which repaint them for the Dark, Light and Lighter bases: resources/paint/ (decal_pedals.py)
file(GLOB LUNAR_RIG_PAINT_IMAGES CONFIGURE_DEPENDS resources/paint/*.webp resources/paint/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_PAINT_IMAGES)
set(LUNAR_RIG_PAINT_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/PaintImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_PAINT_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/paint -DOUT=${LUNAR_RIG_PAINT_IMAGES_CPP}
          -DKIND=Paint -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_PAINT_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the pedals' paint layers"
  VERBATIM)
# The amps and cabinets in white, for the Light and Lighter bases: resources/white/ (gear_space.py --white)
file(GLOB LUNAR_RIG_WHITE_IMAGES CONFIGURE_DEPENDS resources/white/*.webp resources/white/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_WHITE_IMAGES)
set(LUNAR_RIG_WHITE_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/WhiteImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_WHITE_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/white -DOUT=${LUNAR_RIG_WHITE_IMAGES_CPP}
          -DKIND=White -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_WHITE_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the gear in white"
  VERBATIM)

# The treadles' rocking frames (owner, 2026-12-10), heel down to toe down: resources/pedals/rock/, "<id>-<k>"
# (tools/blender/decal_pedals.py), with thumbs/ for the chain's tiles
file(GLOB LUNAR_RIG_PEDAL_ROCK_IMAGES CONFIGURE_DEPENDS resources/pedals/rock/*.webp resources/pedals/rock/thumbs/*.webp)
lunar_rig_rebuild_on_removal(LUNAR_RIG_PEDAL_ROCK_IMAGES)
set(LUNAR_RIG_PEDAL_ROCK_IMAGES_CPP ${CMAKE_CURRENT_BINARY_DIR}/generated/PedalRockImages.cpp)
add_custom_command(
  OUTPUT ${LUNAR_RIG_PEDAL_ROCK_IMAGES_CPP}
  COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/resources/pedals/rock -DOUT=${LUNAR_RIG_PEDAL_ROCK_IMAGES_CPP}
          -DKIND=PedalRock -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  DEPENDS ${LUNAR_RIG_PEDAL_ROCK_IMAGES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedBlockImages.cmake
  COMMENT "Embedding the treadles' rocking frames"
  VERBATIM)

dpf_add_plugin(lunar-rig
  TARGETS ${LUNAR_RIG_FORMATS}
  USE_FILE_BROWSER
  FILES_DSP
    src/plugin/LunarRigPlugin.cpp
  FILES_UI
    src/ui/BackgroundImage.cpp
    src/ui/BlockGlyphs.cpp
    ${LUNAR_RIG_CAB_IMAGES_CPP}
    ${LUNAR_RIG_PEDAL_IMAGES_CPP}
    ${LUNAR_RIG_AMP_IMAGES_CPP}
    ${LUNAR_RIG_AMP_PART_IMAGES_CPP}
    ${LUNAR_RIG_WHITE_IMAGES_CPP}
    ${LUNAR_RIG_PAINT_IMAGES_CPP}
    ${LUNAR_RIG_PEDAL_ROCK_IMAGES_CPP}
    src/ui/FileLooks.cpp
    src/ui/FolderPicker.cpp
    src/ui/FontData.cpp
    src/ui/HttpGet.cpp
    src/ui/LogoImage.cpp
    src/ui/LunarMagma.cpp
    src/ui/OpenUrl.cpp
    src/ui/ParamHelp.cpp
    src/ui/PedalFaces.cpp
    src/ui/LedFlare.cpp
    src/ui/AmpLight.cpp
    src/ui/PedalPaint.cpp
    src/ui/TextEdit.cpp
    src/ui/Tone3000Logos.cpp
    src/ui/Tone3000Platform.cpp
    src/ui/RasterImage.cpp
    src/ui/Vsync.cpp
    src/ui/WebpImage.cpp
    src/ui/LunarRigUI.cpp)

# The VST3 UI runs on a host timer, which DPF asks for at 16 ms: no more than 60 frames a second. The tuner and the
# treadles are drawn every tick, so ask for 4 ms (owner, 2026-12-29: 120 Hz); a host may still run it slower. 4 and not
# 8: Carla only calls a timer once more than its interval has gone by, so 8 would skip every other 8 ms pass.
if(UNIX AND NOT APPLE)
  target_compile_definitions(lunar-rig-vst3 PRIVATE DPF_VST3_TIMER_INTERVAL=4)
endif()

target_include_directories(lunar-rig PUBLIC src src/plugin)

# MSVC has no glext.h; use our copy instead of the one DPF downloads at configure time
if(MSVC)
  target_include_directories(dgl-system-libs-definitions BEFORE INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/deps/khronos)
endif()
target_link_libraries(lunar-rig PUBLIC lunar-rig-engine webpdecoder)
# stb_image (deps/stb, header only) for PNG and JPEG, in RasterImage.cpp
target_include_directories(lunar-rig SYSTEM PUBLIC deps/stb)
if(WIN32)
  # ShellExecute (Fretbored link); IFileOpenDialog (folder picker); WinHTTP (update check, TONE3000); Winsock (the
  # TONE3000 sign-in's loopback server); DPAPI (its tokens)
  target_link_libraries(lunar-rig PUBLIC shell32 ole32 winhttp ws2_32 crypt32)
elseif(APPLE)
  # the Keychain (TONE3000's tokens)
  target_link_libraries(lunar-rig PUBLIC "-framework Security" "-framework CoreFoundation")
endif()

# ---------------------------------------------------------------------------------------------------------------------
# Tests

option(LUNAR_RIG_BUILD_TESTS "Build unit tests" ON)
option(LUNAR_RIG_FUZZ "Build the libFuzzer targets (clang; see fuzz/README.md)" OFF)
if(LUNAR_RIG_BUILD_TESTS)
  enable_testing()
  add_executable(lunar-rig-tests
    tests/TestMain.cpp
    tests/BassTests.cpp
    tests/BlockGlyphTests.cpp
    tests/BlockSanityTests.cpp
    tests/ChainExchangeTests.cpp
    tests/ChainStateTests.cpp
    tests/CapoTests.cpp
    tests/CompPedalTests.cpp
    tests/CompressorBlockTests.cpp
    tests/DelayBlockTests.cpp
    tests/DelayPedalTests.cpp
    tests/DiTests.cpp
    tests/DoppelgangerBlockTests.cpp
    tests/CircuitTests.cpp
    tests/DriveTests.cpp
    tests/DspTests.cpp
    tests/EngineTests.cpp
    tests/EnhancerTests.cpp
    tests/FileLookTests.cpp
    tests/LooperTests.cpp
    tests/AudioFileTests.cpp
    tests/InkTests.cpp
    tests/IrBlockTests.cpp
    tests/LatencyTests.cpp
    tests/LibraryTests.cpp
    tests/HumEliminatorTests.cpp
    tests/MetronomeTests.cpp
    tests/MidiOutTests.cpp
    tests/ModulationTests.cpp
    tests/MorePedalTests.cpp
    tests/MoreSynthTests.cpp
    tests/NamBlockTests.cpp
    tests/NoteNetTests.cpp
    tests/ParamHelpTests.cpp
    tests/PedalFaceTests.cpp
    tests/LedFlareTests.cpp
    tests/AmpLightTests.cpp
    tests/PhaseCheckTests.cpp
    tests/PedalTests.cpp
    tests/PitchPedalTests.cpp
    tests/WahTests.cpp
    tests/PolyTrackingTests.cpp
    tests/PresetTests.cpp
    tests/RealTrackingTests.cpp
    tests/RasterImageTests.cpp
    tests/ResamplerTests.cpp
    tests/RetuneShifterTests.cpp
    tests/ReverbBlockTests.cpp
    tests/ReverbTankTests.cpp
    tests/SettingsTests.cpp
    tests/SynthTests.cpp
    tests/ItemGridTests.cpp
    tests/BeatRingTests.cpp
    tests/LampMeterTests.cpp
    tests/SynthReviewTests.cpp
    tests/TextEditTests.cpp
    tests/Tone3000PlatformTests.cpp
    tests/Tone3000Tests.cpp
    tests/InstrumentTests.cpp
    tests/ThirdSetTests.cpp
    tests/SamplerTests.cpp
    tests/SampleBrowserTests.cpp
    tests/TrackingTests.cpp
    tests/TunerTests.cpp
    tests/UndoStackTests.cpp
    tests/UpdateCheckTests.cpp
    tests/UserImageTests.cpp
    tests/WebpImageTests.cpp
    tests/PedalPaintTests.cpp
    src/ui/BackgroundImage.cpp
    src/ui/BlockGlyphs.cpp
    src/ui/FileLooks.cpp
    src/ui/HttpGet.cpp
    src/ui/LogoImage.cpp
    src/ui/OpenUrl.cpp
    src/ui/Tone3000Platform.cpp
    src/ui/ParamHelp.cpp
    src/ui/PedalFaces.cpp
    src/ui/LedFlare.cpp
    src/ui/AmpLight.cpp
    src/ui/PedalPaint.cpp
    src/ui/RasterImage.cpp
    src/ui/TextEdit.cpp
    src/ui/WebpImage.cpp)
  if(WIN32)
    target_link_libraries(lunar-rig-tests PRIVATE winhttp ws2_32 crypt32 shell32)
  elseif(APPLE)
    target_link_libraries(lunar-rig-tests PRIVATE "-framework Security" "-framework CoreFoundation")
  endif()
  target_include_directories(lunar-rig-tests PRIVATE tests deps/doctest src)
  target_include_directories(lunar-rig-tests SYSTEM PRIVATE deps/stb)
  if(APPLE)
    # the tests run on the machine that builds them: only its own architecture
    set_target_properties(lunar-rig-tests PROPERTIES OSX_ARCHITECTURES ${CMAKE_HOST_SYSTEM_PROCESSOR})
  endif()
  target_link_libraries(lunar-rig-tests PRIVATE lunar-rig-engine webpdecoder)
  target_compile_options(lunar-rig-tests PRIVATE ${LUNAR_RIG_WARNINGS})
  target_compile_definitions(lunar-rig-tests PRIVATE LUNAR_RIG_EXAMPLE_MODELS="${NAM_DIR}/example_models"
    LUNAR_RIG_RECORDINGS="${CMAKE_CURRENT_SOURCE_DIR}/tests/recordings" LUNAR_RIG_TEST_SAMPLES="${CMAKE_CURRENT_SOURCE_DIR}/tests/samples" LUNAR_RIG_RECORDINGS_WAV="${CMAKE_BINARY_DIR}/recordings"
    LUNAR_RIG_PAINT_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/resources/paint"
    LUNAR_RIG_WHITE_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/resources/white"
    LUNAR_RIG_CAB_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/resources/cabs"
    LUNAR_RIG_PEDAL_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/resources/pedals"
    LUNAR_RIG_AMP_IMAGES="${CMAKE_CURRENT_SOURCE_DIR}/resources/amps")
  add_test(NAME lunar-rig-tests COMMAND lunar-rig-tests)

  # Fuzz targets: lunar-rig-fuzz-replay (a test) always; libFuzzer binaries with LUNAR_RIG_FUZZ=ON (fuzz/README.md)
  include(fuzz/CMakeLists.txt)
endif()
