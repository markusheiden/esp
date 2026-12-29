#!/bin/sh
# Runs the real main/battery.cpp and main/light_driver.cpp on a computer against a simulated board (board_sim.cpp).
# Needs only a C++20 compiler and a POSIX system.
#
#   ./run.sh              all scenarios and 200 random boards; exit code 1 if a limit is exceeded
#   ./run.sh -v NAME      one scenario with the firmware's log
#   ./run.sh -r FROM TO   random boards FROM..TO, one line each
set -e
cd "$(dirname "$0")"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# Configuration = the defaults of the project
awk '$1 == "config" { name = $2 } $1 == "default" { print "#define CONFIG_" name, $2 }' ../main/Kconfig.projbuild > "$out/sdkconfig.h"
# Every ESP-IDF and Matter header becomes idf_stub.h
for h in $(awk -F '[<>]' '/^ *#include </ && $2 ~ /\/|^esp_|^nvs/ { print $2 }' ../main/battery.cpp ../main/light_driver.cpp ../main/app_priv.h | sort -u); do
    mkdir -p "$out/$(dirname "$h")"
    echo '#include "idf_stub.h"' > "$out/$h"
done
${CXX:-c++} -std=c++20 -O2 -Wall -Wno-unused -I"$out" -I. -I../main -o "$out/board_sim" \
    board_sim.cpp battery_probe.cpp ../main/light_driver.cpp
"$out/board_sim" "$@"
