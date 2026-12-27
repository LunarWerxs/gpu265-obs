#!/usr/bin/env bash
# Builds gpu265-obs.dll in a Git Bash with Visual Studio 2022 or newer: takes OBS's own sources and program (about 250 MB), makes the
# link library from obs.dll, compiles. Result: out/gpu265-obs, the folder to put into C:\ProgramData\obs-studio\plugins.
set -euo pipefail
V=${1:-30.2.3}; H=$(cd "$(dirname "$0")" && pwd); W=$H/w; mkdir -p "$W"; cd "$W"; U=https://github.com/obsproject/obs-studio
[ -d "obs-studio-$V" ] || { curl -sSfL --retry 4 "$U/archive/refs/tags/$V.tar.gz" | tar -xz; }
[ -f obs.dll ] || { curl -sfL --retry 4 "$U/releases/download/$V/OBS-Studio-$V-Windows.zip" -o o.zip || curl -sSfL --retry 4 "$U/releases/download/$V/OBS-Studio-$V-Windows-x64.zip" -o o.zip; /c/Windows/System32/tar.exe -xf o.zip bin/64bit/obs.dll; mv bin/64bit/obs.dll .; }
S=obs-studio-$V/libobs; [ -f $S/obsconfig.h ] || printf '#pragma once\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n' > $S/obsconfig.h
VS="$("/c/Program Files (x86)/Microsoft Visual Studio/Installer/vswhere.exe" -latest -products '*' -property installationPath | tr -d '\r')"
cat > go.cmd <<X
@echo off
call "$VS\\VC\\Auxiliary\\Build\\vcvars64.bat" >nul || exit /b 1
dumpbin /nologo /exports obs.dll > exports.txt || exit /b 1
bash -c "(echo LIBRARY obs; echo EXPORTS; awk '\$1 ~ /^[0-9]+\$/ && \$3 ~ /^[0-9A-F]+\$/ {print \$4}' exports.txt | tr -d '\r') > obs.def"
lib /nologo /machine:x64 /def:obs.def /out:obs.lib >nul || exit /b 1
cl /nologo /O2 /W4 /WX- /MD /LD /std:c11 /utf-8 /I"$S" /I"$(cygpath -m "$H")" /I"$(cygpath -m "$H")/../native/src/api" "$(cygpath -m "$H")/gpu265-obs.c" /Fe:gpu265-obs.dll /link obs.lib || exit /b 1
X
cmd //c go.cmd
mkdir -p "$H/out/gpu265-obs/bin/64bit"; cp gpu265-obs.dll "$H/out/gpu265-obs/bin/64bit/"; cp -r "$H/data" "$H/out/gpu265-obs/"; cp "$H/LICENSE" "$H/README.md" "$H/out/gpu265-obs/"; ls -la "$H/out/gpu265-obs/bin/64bit"
