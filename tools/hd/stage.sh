#!/bin/sh
# tools/hd/stage.sh DEST — the hd-textures mod's bin/: rml-hd.exe (make win), ncnn.dll (x64, a Tencent/ncnn
# windows-vs2019-shared release), the MSVC runtime it needs app-local (VC_DLLS dir: msvcp140, vcruntime140(_1),
# vcomp140 — Microsoft's redistributable files), the realesr-animevideov3 x2 / x4 models (Real-ESRGAN v0.2.5.0).
# Sources: NCNN_DIR, VC_DLLS, MODELS (defaults: maximus /mnt/ephemeral/rml-hd/…).
set -e
D=${1:?dest}
here=$(cd "$(dirname "$0")" && pwd)
NCNN_DIR=${NCNN_DIR:-/mnt/ephemeral/rml-hd/dl/ncnn-20261020-windows-vs2019-shared/ncnn-20261020-windows-vs2019-shared/x64/bin}
VC_DLLS=${VC_DLLS:-/mnt/ephemeral/rml-hd/vcrt}
MODELS=${MODELS:-/mnt/ephemeral/rml-hd/dl/realesrgan-ncnn-vulkan-20220424-windows/models}
make -s -C "$here" win
mkdir -p "$D/models"
cp "$here/../../build/hd/rml-hd.exe" "$NCNN_DIR/ncnn.dll" "$D/"
cp "$VC_DLLS/msvcp140.dll" "$VC_DLLS/vcruntime140.dll" "$VC_DLLS/vcruntime140_1.dll" "$VC_DLLS/vcomp140.dll" "$D/"
cp "$MODELS"/realesr-animevideov3-x2.* "$MODELS"/realesr-animevideov3-x4.* "$D/models/"
du -sh "$D"
