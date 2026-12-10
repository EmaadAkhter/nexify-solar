#!/usr/bin/env bash
# Build and run the whole-device simulation. From firmware/dock:
#   test/sim/run.sh            all scenarios, in parallel
#   test/sim/run.sh -l         list them
#   test/sim/run.sh -v dust    one scenario (name contains "dust"), printing what the dock prints
# Needs g++ (C++17), libmbedtls-dev (mbedTLS 2.28) and ArduinoJson: pio run puts it in
# .pio/libdeps/dock, or set ARDUINOJSON=/path/to/ArduinoJson/src.
set -euo pipefail
cd "$(dirname "$0")/../.."
AJ="${ARDUINOJSON:-.pio/libdeps/dock/ArduinoJson/src}"
if [ ! -f "$AJ/ArduinoJson.h" ]; then
  echo "ArduinoJson not found at $AJ: run 'pio pkg install' (or pio run) first, or set ARDUINOJSON" >&2
  exit 2
fi
OUT="${SIM_OUT:-.pio/sim}"
mkdir -p "$OUT"
SRCS=$(ls src/*.cpp | grep -v -e '/ota.cpp' -e '/mqtt.cpp')
g++ -std=c++17 -O2 -g -Wall -Wno-unused-function \
  -Itest/sim/stub -Itest/sim -Iinclude -Isrc -Ilib/nexify_core -I../common -I"$AJ" \
  -DARDUINOJSON_ENABLE_PROGMEM=0 \
  $SRCS lib/nexify_core/*.cpp test/sim/*.cpp \
  -Wl,--wrap=time,--wrap=settimeofday,--wrap=gettimeofday \
  -lmbedcrypto -o "$OUT/device_sim"
exec "$OUT/device_sim" "$@"
