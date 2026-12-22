# Fuzz targets (fuzz/README.md). Included from the top-level CMakeLists.txt.

set(LUNAR_RIG_FUZZ_TARGETS
  FuzzAudioFile.cpp
  FuzzChainState.cpp
  FuzzEngine.cpp
  FuzzHumProfile.cpp
  FuzzModelFiles.cpp
  FuzzPresetFile.cpp
  FuzzPresetJson.cpp
  FuzzSampleBrowser.cpp
  FuzzSettings.cpp
  FuzzStbImage.cpp
  FuzzText.cpp
  FuzzTone3000.cpp
  FuzzWebp.cpp)
list(TRANSFORM LUNAR_RIG_FUZZ_TARGETS PREPEND ${CMAKE_CURRENT_LIST_DIR}/)
set(LUNAR_RIG_FUZZ_UI_SOURCES ${CMAKE_SOURCE_DIR}/src/ui/RasterImage.cpp ${CMAKE_SOURCE_DIR}/src/ui/TextEdit.cpp
  ${CMAKE_SOURCE_DIR}/src/ui/WebpImage.cpp)

# Every target in one binary, without libFuzzer: replays the seed corpus and deterministic mutations of it (a test),
# and reproduces a crash file anywhere (`lunar-rig-fuzz-replay --target <name> <file>`)
add_executable(lunar-rig-fuzz-replay ${CMAKE_CURRENT_LIST_DIR}/ReplayMain.cpp ${CMAKE_CURRENT_LIST_DIR}/FuzzSupport.cpp
  ${LUNAR_RIG_FUZZ_TARGETS} ${LUNAR_RIG_FUZZ_UI_SOURCES})
target_include_directories(lunar-rig-fuzz-replay PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_LIST_DIR})
target_include_directories(lunar-rig-fuzz-replay SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/deps/stb)
target_link_libraries(lunar-rig-fuzz-replay PRIVATE lunar-rig-engine webpdecoder)
target_compile_options(lunar-rig-fuzz-replay PRIVATE ${LUNAR_RIG_WARNINGS})
if(APPLE)
  set_target_properties(lunar-rig-fuzz-replay PROPERTIES OSX_ARCHITECTURES ${CMAKE_HOST_SYSTEM_PROCESSOR})
endif()
add_test(NAME lunar-rig-fuzz-replay COMMAND lunar-rig-fuzz-replay ${CMAKE_CURRENT_LIST_DIR}/corpus --mutations 300)

# libFuzzer: one binary per target, lunar-rig-fuzz-<name>, with ASan and UBSan (clang only). The whole build should use
# the same sanitizers, so configure a separate build directory with LUNAR_RIG_FUZZ=ON (see fuzz/README.md).
if(LUNAR_RIG_FUZZ)
  foreach(source ${LUNAR_RIG_FUZZ_TARGETS})
    # a file may hold several targets: one binary for each
    file(STRINGS ${source} lines REGEX "^LUNAR_RIG_FUZZ_TARGET\\(")
    foreach(line ${lines})
      string(REGEX REPLACE "^LUNAR_RIG_FUZZ_TARGET\\(([a-z_0-9]+)\\).*" "\\1" name "${line}")
      set(target lunar-rig-fuzz-${name})
      string(REPLACE "_" "-" target ${target})
      add_executable(${target} ${source} ${CMAKE_CURRENT_LIST_DIR}/FuzzSupport.cpp ${LUNAR_RIG_FUZZ_UI_SOURCES})
      target_include_directories(${target} PRIVATE ${CMAKE_SOURCE_DIR}/src ${CMAKE_CURRENT_LIST_DIR})
      target_include_directories(${target} SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/deps/stb)
      target_link_libraries(${target} PRIVATE lunar-rig-engine webpdecoder)
      # one target per binary: the others in the same file are registered but never run
      target_compile_definitions(${target} PRIVATE LUNAR_RIG_FUZZ_LIBFUZZER LUNAR_RIG_FUZZ_ONLY="${name}")
      target_compile_options(${target} PRIVATE -fsanitize=fuzzer)
      target_link_options(${target} PRIVATE -fsanitize=fuzzer)
    endforeach()
  endforeach()
endif()
