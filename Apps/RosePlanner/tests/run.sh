#!/bin/sh
# Builds and runs the LVGL-free RosePlanner logic tests on the host.
set -eu

cd "$(dirname "$0")/.."
CXX=${CXX:-c++}
OUT=${TMPDIR:-/tmp}/roseplanner-board-test

"$CXX" -std=c++17 -Wall -Wextra -Werror \
    -I main/Source \
    tests/board_test.cpp \
    roseplanner/main/Source/Date.cpp \
    roseplanner/main/Source/BoardMath.cpp \
    roseplanner/main/Source/ColorMath.cpp \
    roseplanner/main/Source/DemoData.cpp \
    roseplanner/main/Source/QuickAdd.cpp \
    roseplanner/main/Source/Reminder.cpp \
    roseplanner/main/Source/PlannerData.cpp \
    roseplanner/main/Source/PlannerSync.cpp \
    roseplanner/main/Source/PlannerIcs.cpp \
    roseplanner/main/Source/PlannerCaldavParsing.cpp \
    -o "$OUT"

"$OUT"
