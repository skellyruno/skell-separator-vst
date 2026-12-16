#!/usr/bin/env bash
# Headless native WAV/worker test; no private dependency or audio hardware.
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
juce=$(cd "${1:?Pass the pinned JUCE 8.0.12 source directory}" && pwd)
j="$juce/modules"
test -f "$j/juce_core/juce_core.cpp"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT
printf '#pragma once\n#include <juce_audio_formats/juce_audio_formats.h>\n' > "$build/JuceHeader.h"
cxx="${CXX:-g++}"
flags=(-std=c++17 -O2 -DJUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 -DJUCE_USE_CURL=0
       -DJUCE_STANDALONE_APPLICATION=1 -DJUCE_USE_FLAC=0 -DJUCE_USE_OGGVORBIS=0
       -DJUCE_USE_MP3AUDIOFORMAT=0 -I"$j" -I"$build" -pthread -ffunction-sections -fdata-sections)
# Keep assertions enabled; build sequentially to bound memory.
"$cxx" "${flags[@]}" -c "$j/juce_core/juce_core.cpp" -o "$build/core.o"
"$cxx" "${flags[@]}" -c "$j/juce_core/juce_core_CompilationTime.cpp" -o "$build/time.o"
"$cxx" "${flags[@]}" -c "$j/juce_audio_basics/juce_audio_basics.cpp" -o "$build/basics.o"
"$cxx" "${flags[@]}" -c "$j/juce_audio_formats/juce_audio_formats.cpp" -o "$build/formats.o"
"$cxx" "${flags[@]}" "$root/tests/native_audition_worker.cpp" "$build/"*.o -Wl,--gc-sections -ldl -lrt -o "$build/test"
"$build/test"
