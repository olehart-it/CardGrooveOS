#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "$0")/.."
test_parent="${TMPDIR:-$PWD}"
[[ -d "$test_parent" && -w "$test_parent" ]] || test_parent="$PWD"
work="$(mktemp -d "$test_parent/cardgroove-tests.XXXXXXXX")"
trap 'rm -rf -- "$work"' EXIT
flags=(-std=c++17 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -fno-sanitize-recover=undefined -Isrc)
compile() { "${CXX:-c++}" "${flags[@]}" "$@" -Itest/host -o "$work/$name"; }

name=pcm
compile src/audio/Pcm.cpp test/pcm_test.cpp
"$work/$name" samples/CARDGRV.WAV
name=groove
compile src/audio/{Groove,StreamBuffer,Pcm}.cpp test/groove_test.cpp
"$work/$name"
name=arrangement
compile src/audio/{Pcm,Groove,StreamBuffer}.cpp src/arrangement/{Arrangement,Midi}.cpp src/audio/SampleManager.cpp test/arrangement_test.cpp
"$work/$name" samples/CGROOVE/KICK.WAV "$work/first.mid" "$work/second.mid"
"${PYTHON:-python3}" test/check_midi.py "$work/first.mid" "$work/second.mid"
name=stream
compile -O2 -pthread src/audio/{Pcm,Groove,StreamBuffer,SampleManager}.cpp src/arrangement/Arrangement.cpp test/stream_test.cpp
"$work/$name"
name=scene
compile src/audio/{Pcm,Groove,StreamBuffer}.cpp src/arrangement/Arrangement.cpp src/ui/Scene.cpp test/scene_test.cpp
"$work/$name"
name=display
compile -Itest/display src/audio/{Pcm,Groove,StreamBuffer}.cpp src/arrangement/Arrangement.cpp src/ui/{Display,Scene}.cpp test/display/display_test.cpp
"$work/$name"
name=input
compile src/ui/Input.cpp test/host/input_test.cpp
"$work/$name"
name=sampler
compile src/audio/{Sampler,SampleEdit}.cpp test/host/sampler-test.cpp
"$work/$name"
name=storage
compile src/audio/{Pcm,SampleEdit,Groove,StreamBuffer,SampleManager}.cpp src/arrangement/Arrangement.cpp src/storage/Storage.cpp test/host/storage-test.cpp
"$work/$name" "$work/sd" samples/CGROOVE
name=project_export
compile -O2 src/audio/{Pcm,SampleEdit,Groove,StreamBuffer,SampleManager}.cpp src/arrangement/{Arrangement,Midi,Stem}.cpp src/storage/{Storage,Projects}.cpp test/project_export_test.cpp
"$work/$name" "$work/project_sd"
"${PYTHON:-python3}" test/check_stems.py "$work/project_sd"
