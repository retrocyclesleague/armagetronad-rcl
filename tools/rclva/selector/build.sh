#!/bin/sh
# Builds the kit's client selector with MSYS2 MINGW64 g++.
#
#   ./build.sh [output.exe]      default: ../kit/Retrocycles-RCL.exe
#
# One translation unit and a resource file. The runtime is linked in, so the
# program needs nothing but Windows' own libraries; the check at the end
# fails the build if it comes to import anything else.
set -eu

HERE="$(cd "$(dirname "$0")" && pwd)"
OUT="${1:-${HERE}/../kit/Retrocycles-RCL.exe}"
BUILD="${HERE}/build"

# Found from a plain MSYS shell too.
if ! command -v g++ >/dev/null 2>&1 && test -d /mingw64/bin; then
  PATH="/mingw64/bin:${PATH}"
fi

mkdir -p "${BUILD}" "$(dirname "${OUT}")"

# windres resolves the icon and the manifest from the directory it runs in.
(cd "${HERE}" && "${WINDRES:-windres}" \
  --input selector.rc \
  --output "${BUILD}/selector-resource.o")

"${CXX:-g++}" \
  -std=c++17 \
  -Os \
  -s \
  -Wall -Wextra \
  -mwindows \
  -static \
  -static-libgcc \
  -static-libstdc++ \
  -Wl,--no-insert-timestamp \
  -Wl,--dynamicbase,--nxcompat,--high-entropy-va \
  -o "${OUT}" \
  "${HERE}/selector.cpp" \
  "${BUILD}/selector-resource.o" \
  -lole32 -luuid -lwindowscodecs -lshell32 -lgdi32 -luser32

# Drawing, type and version libraries are loaded by full path at run time
# (SystemFunction in selector.cpp), so only these may be imported.
ALLOWED='^(kernel32|user32|gdi32|shell32|ole32|msvcrt|api-ms-win-crt-[a-z0-9-]+)\.dll$'
IMPORTS="$("${OBJDUMP:-objdump}" -p "${OUT}" | sed -n 's/^[[:space:]]*DLL Name: //p' | tr 'A-Z' 'a-z' | sort -u)"
for dll in ${IMPORTS}; do
  if ! printf '%s\n' "${dll}" | grep -Eq "${ALLOWED}"; then
    echo "error: ${OUT} imports ${dll}" >&2
    exit 1
  fi
done

echo "Selector: ${OUT}"
echo "Imports: $(printf '%s ' ${IMPORTS})"
