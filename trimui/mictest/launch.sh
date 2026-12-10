#!/bin/sh
# SKIFF MIC TEST: record the built-in mic once and write a report, using SKIFF's
# own folder (Apps/SKIFF), so mictest.wav and mictest-report.txt end up there.
DIR="$(cd "$(dirname "$0")" && pwd)"
export SKIFF_MICTEST=1
exec sh "$DIR/../SKIFF/launch.sh"
