#!/usr/bin/env bash
# Fetch TinyUSB, the one thing not in ESP-IDF. Safe to run again.
set -euo pipefail
cd "$(dirname "$0")"
[[ -d _deps/tinyusb ]] || git init -q _deps/tinyusb
git -C _deps/tinyusb fetch -q --depth 1 https://github.com/hathach/tinyusb 3af1bec1a9161ee8dec29487831f7ac7ade9e189
git -C _deps/tinyusb checkout -q 3af1bec1a9161ee8dec29487831f7ac7ade9e189
echo "Ready. Build with: idf.py build"
