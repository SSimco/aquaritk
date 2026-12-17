#!/usr/bin/env bash
set -euo pipefail

cd "$(dirname "${BASH_SOURCE[0]}")/.."

formatter=${CLANG_FORMAT:-clang-format}
if ! command -v "$formatter" >/dev/null 2>&1; then
    printf 'Error: Cannot find %s. Install clang-format 23 or set CLANG_FORMAT.\n' "$formatter" >&2
    exit 1
fi

find src examples tests tools/catalog_compiler -type f \( \
    -name '*.cpp' -o -name '*.cc' -o -name '*.cxx' -o -name '*.c++' -o \
    -name '*.h' -o -name '*.hh' -o -name '*.hpp' -o -name '*.hxx' -o \
    -name '*.cppm' -o -name '*.ccm' -o -name '*.cxxm' -o -name '*.ixx' \
\) -exec "$formatter" --style=file -i -- {} +
