#!/bin/sh
# Builds and runs the LVGL-free RosePlanner logic tests on the host.
set -eu

cd "$(dirname "$0")/.."
CXX=${CXX:-c++}
OUT=${TMPDIR:-/tmp}/roseplanner-board-test

"$CXX" -std=c++17 -Wall -Wextra -Werror \
    -I main/Source \
    tests/board_test.cpp \
    main/Source/Date.cpp \
    main/Source/BoardMath.cpp \
    main/Source/ColorMath.cpp \
    main/Source/DemoData.cpp \
    main/Source/QuickAdd.cpp \
    main/Source/PlannerData.cpp \
    main/Source/PlannerSync.cpp \
    -o "$OUT"

"$OUT"
