#!/bin/sh
# SKIFF BUTTONS: teach SKIFF this pad's buttons again, then carry on into SKIFF.
DIR="$(cd "$(dirname "$0")" && pwd)"
export SKIFF_LEARN_PAD=1
exec sh "$DIR/../SKIFF/launch.sh"
