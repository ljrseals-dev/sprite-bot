#!/usr/bin/env bash
# Downloads a small instruct GGUF. Defaults are a guess at a current small model: confirm the repo/file names and license on huggingface.co.
set -euo pipefail
REPO="${1:-Qwen/Qwen2.5-1.5B-Instruct-GGUF}"
FILE="${2:-qwen2.5-1.5b-instruct-q4_k_m.gguf}"
command -v huggingface-cli >/dev/null || { echo "Install first: pip install -U huggingface_hub"; exit 1; }
mkdir -p models
huggingface-cli download "$REPO" "$FILE" --local-dir models
echo "License: check https://huggingface.co/$REPO before commercial use."
echo "export SPRITE_BOT_MODEL=$PWD/models/$FILE"
