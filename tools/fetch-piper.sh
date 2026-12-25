#!/bin/sh
# Fetches the neural Czech voice (Piper "Kasandra" run with sherpa-onnx) into
# third_party/piper. Only for aarch64 (the only arch with a prebuilt sherpa-onnx
# library, and the Callback's arch); for any other arch it does nothing, and the
# app falls back to the English Flite voice.
#
# Runs on the build host (needs curl, tar, python3), not inside the SDK image —
# like fetch-flite.sh / fetch-openh264.sh.
set -eu

arch="${1:-aarch64}"
sherpa_ver=1.13.8
root=$(cd "$(dirname "$0")/.." && pwd)
dir="$root/third_party/piper"
stamp="kasandra-sherpa-$sherpa_ver"

[ "$(cat "$dir/.coachman-stamp" 2>/dev/null)" = "$stamp" ] && exit 0
if [ "$arch" != "aarch64" ]; then
    echo "fetch-piper: arch '$arch' has no prebuilt sherpa-onnx; skipping (English voice only)"
    exit 0
fi

rm -rf "$dir"
mkdir -p "$dir/lib" "$dir/include"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cd "$tmp"

echo "fetch-piper: sherpa-onnx $sherpa_ver (aarch64) library + header"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o sherpa.tar.bz2 \
  "https://github.com/k2-fsa/sherpa-onnx/releases/download/v$sherpa_ver/sherpa-onnx-v$sherpa_ver-linux-aarch64-shared-cpu-lib.tar.bz2"
tar xjf sherpa.tar.bz2
cp -av sherpa-onnx-v$sherpa_ver-linux-aarch64-shared-cpu-lib/lib/*.so* "$dir/lib/"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o "$dir/include/c-api.h" \
  "https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v$sherpa_ver/sherpa-onnx/c-api/c-api.h"

echo "fetch-piper: espeak-ng-data (from the sherpa Czech Piper model archive)"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o jirka.tar.bz2 \
  "https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-piper-cs_CZ-jirka-medium.tar.bz2"
tar xjf jirka.tar.bz2
cp -a vits-piper-cs_CZ-jirka-medium/espeak-ng-data "$dir/"

echo "fetch-piper: Kasandra model + metadata/tokens"
mkdir -p model && cd model
hf="https://huggingface.co/rhasspy/piper-voices/resolve/main/cs/cs_CZ/kasandra/medium"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o cs_CZ-kasandra-medium.onnx "$hf/cs_CZ-kasandra-medium.onnx"
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o cs_CZ-kasandra-medium.onnx.json "$hf/cs_CZ-kasandra-medium.onnx.json"
# sherpa needs sample_rate etc. in the ONNX metadata and its own tokens.txt
curl -fsSL --retry 6 --retry-delay 3 --retry-all-errors -o add_meta_data.py \
  "https://raw.githubusercontent.com/k2-fsa/sherpa-onnx/v$sherpa_ver/scripts/piper/add_meta_data.py"
# add_meta_data.py needs python3 with onnx + iso639-lang. Prefer $PIPER_PY, then a
# python that already has them, then a venv, then a --user install.
py="${PIPER_PY:-}"
if [ -z "$py" ]; then
    if python3 -c 'import onnx, iso639' 2>/dev/null; then
        py=python3
    elif python3 -m venv .venv 2>/dev/null && ./.venv/bin/pip install -q --disable-pip-version-check onnx iso639-lang; then
        py=./.venv/bin/python
    else
        python3 -m pip install -q --user --break-system-packages onnx iso639-lang
        py=python3
    fi
fi
"$py" add_meta_data.py --name kasandra --kind medium --lang cs_CZ
cp cs_CZ-kasandra-medium.onnx tokens.txt "$dir/"

echo "$stamp" > "$dir/.coachman-stamp"
echo "fetch-piper: done -> $dir"
