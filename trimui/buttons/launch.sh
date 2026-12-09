#!/bin/sh
# RACK BUTTONS: teach RACK this pad's buttons again, then carry on into RACK.
DIR="$(cd "$(dirname "$0")" && pwd)"
export RACK_LEARN_PAD=1
exec sh "$DIR/../RACK/launch.sh"
