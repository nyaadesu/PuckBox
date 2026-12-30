#!/usr/bin/env bash
# Tests for everything that does not need the board.
set -euo pipefail
cd "$(dirname "$0")/.."
out=$(mktemp -d)
g++ -std=c++20 -Wall -Wextra -Werror -Wno-missing-field-initializers -fsanitize=address,undefined \
  -Icommon -Icontrollers -Itranslate -Iconsole -Imain -Iconfig host_tests/test.cpp -o "$out/test"
"$out/test"
rm -r "$out"
