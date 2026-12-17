#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../src/gfx/vulkan/shaders"

spirv=$(mktemp)
trap 'rm -f "$spirv"' EXIT

"${SLANGC:-slangc}" ui.slang -target spirv -profile spirv_1_3 -fvk-use-entrypoint-name -o "$spirv"
spirv-val "$spirv"

{
    echo "// Generated from ui.slang by scripts/compile_shaders.sh. Don't edit."
    od -An -v -tx4 -w16 "$spirv" | sed -E 's/ ([0-9a-f]{8})/0x\1, /g; s/ $//'
} > ui.spv.inc
