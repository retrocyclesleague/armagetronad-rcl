#!/usr/bin/env bash
# Builds the RCLVA programs that stand on their own, from the engine-free core
# (src/network/nRclvaCore) and nothing else of the game:
#
#   rclva-selftest   the core against the test vectors (vectors.json here)
#   rclva-connect    what a player is handed: holds the device key, enrols,
#                    and tunnels any game client to a verified server
#
#   tools/rclva/build.sh            build both, run the self-test
#   tools/rclva/build.sh selftest   only the self-test
#   tools/rclva/build.sh connect    only rclva-connect
#
# Needs a C++11 compiler and OpenSSL 3's libcrypto. On Windows (MSYS2 MINGW64)
# everything is linked statically: one exe each, no DLL beside it. Output goes
# to tools/rclva/out (or $RCLVA_OUT).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
HERE="${ROOT}/tools/rclva"
OUT="${RCLVA_OUT:-${HERE}/out}"
CXX="${CXX:-g++}"
WHAT="${1:-all}"

mkdir -p "${OUT}"

FLAGS="-std=c++11 -O2 -Wall -Wextra -I${HERE} -I${ROOT}/src/network -I${ROOT}/src/tools"
case "$(uname -s)" in
  MINGW*|MSYS*)
    EXE=".exe"
    # libcrypto.a by name, so the import library of the DLL is never picked
    CRYPTO="-l:libcrypto.a -lws2_32 -lgdi32 -lcrypt32 -lbcrypt -luser32 -ladvapi32"
    NET="-lwinhttp -lws2_32 -lshell32 -liphlpapi"
    STATIC="-static -static-libgcc -static-libstdc++ -s"
    HARDEN="-Wl,--dynamicbase,--nxcompat,--high-entropy-va -Wl,--no-insert-timestamp"
    ;;
  *)
    EXE=""
    FLAGS="${FLAGS} $(pkg-config --cflags libcrypto 2>/dev/null || true)"
    CRYPTO="$(pkg-config --libs libcrypto 2>/dev/null || echo -lcrypto)"
    NET=""
    if pkg-config --exists libcurl 2>/dev/null; then
      FLAGS="${FLAGS} -DHAVE_LIBCURL $(pkg-config --cflags libcurl)"
      NET="$(pkg-config --libs libcurl)"
    fi
    STATIC=""
    HARDEN="-pthread"
    ;;
esac

CORE="${ROOT}/src/network/nRclvaCore.cpp"

if test "${WHAT}" = all || test "${WHAT}" = selftest; then
  # RCLVA_SELFTEST opens the seams the vectors need (fixed ephemeral keys, a
  # chosen counter). Nothing but the self-test is built with it.
  "${CXX}" ${FLAGS} -DRCLVA_SELFTEST \
    "${HERE}/selftest.cpp" "${CORE}" "${ROOT}/src/tools/tJson.cpp" \
    -o "${OUT}/rclva-selftest${EXE}" ${STATIC} ${HARDEN} ${CRYPTO}
  ( cd "${OUT}" && "./rclva-selftest${EXE}" "${HERE}/vectors.json" )
fi

if test "${WHAT}" = all || test "${WHAT}" = connect; then
  if test -f "${HERE}/connect.cpp"; then
    "${CXX}" ${FLAGS} \
      "${HERE}/connect.cpp" "${HERE}/platform.cpp" "${CORE}" "${ROOT}/src/network/nRclvaAgent.cpp" \
      "${ROOT}/src/tools/tJson.cpp" "${ROOT}/src/tools/tHttps.cpp" "${ROOT}/src/tools/tHttp.cpp" \
      -o "${OUT}/rclva-connect${EXE}" ${STATIC} ${HARDEN} ${CRYPTO} ${NET}
    echo "built ${OUT}/rclva-connect${EXE}"
  fi
fi
