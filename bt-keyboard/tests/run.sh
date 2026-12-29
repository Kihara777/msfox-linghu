#!/usr/bin/env bash
# 离线 smoke（不需要蓝牙/BlueZ）：状态机、HID 编码、Unix socket 协议
set -euo pipefail
cd "$(dirname "$0")/.."
PYTHON="${PYTHON:-python3}"
if ! command -v "$PYTHON" >/dev/null 2>&1; then
  echo "找不到 python3；在 NixOS 上可用: nix shell nixpkgs#python3 --command bash tests/run.sh" >&2
  exit 1
fi
export PYTHONPATH="$PWD${PYTHONPATH:+:$PYTHONPATH}"
exec "$PYTHON" -m unittest discover -s tests -p 'test_*.py' -v
