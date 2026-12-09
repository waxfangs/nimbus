#!/bin/sh
# Builds RACK for the stock TrimUI system (ARM64, the Brick's chip). Built on an
# older Debian so it runs on the system's older libraries too.
set -e
cd "$(dirname "$0")/.."
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src debian:bullseye \
  sh -c "apt-get update -qq && apt-get install -y -qq gcc make libsdl2-dev >/dev/null && make clean && make trimui"
echo
echo "Done: dist-trimui/Apps"
