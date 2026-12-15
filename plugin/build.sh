#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p target/vendor
if [ ! -f target/vendor/JUCE/CMakeLists.txt ]; then
  git clone --depth 1 --branch 8.0.6 https://github.com/juce-framework/JUCE.git target/vendor/JUCE
fi
if [ "$(git -C target/vendor/JUCE rev-parse HEAD)" != "51a8a6d7aeae7326956d747737ccf1575e61e209" ]; then
  echo "Expected JUCE 8.0.6 in target/vendor/JUCE" >&2
  exit 1
fi
cargo build --locked --release --features vst
cmake -S plugin -B target/vst -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0
cmake --build target/vst --parallel 4 --target PhosphorKick_VST3 Check Inspect
bundle='target/vst/PhosphorKick_artefacts/Release/VST3/Phosphor Kick.vst3'
codesign --force --sign - "$bundle"
codesign --verify --strict --deep "$bundle"
target/vst/Check_artefacts/Release/Check "$bundle" --read tests/fixtures/state11.bin
target/vst/Inspect
mkdir -p dist
ditto "$bundle" 'dist/Phosphor Kick.vst3'
