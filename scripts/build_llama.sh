#!/usr/bin/env bash
# Builds llama.cpp (provides the llama-cli binary used by `sprite-bot prompt --llm`).
set -euo pipefail
[ -d third_party/llama.cpp ] || git clone --depth 1 https://github.com/ggml-org/llama.cpp.git third_party/llama.cpp
cmake -S third_party/llama.cpp -B third_party/llama.cpp/build -DCMAKE_BUILD_TYPE=Release
cmake --build third_party/llama.cpp/build -j --target llama-cli
echo "Add to PATH:  export PATH=\"$PWD/third_party/llama.cpp/build/bin:\$PATH\""
