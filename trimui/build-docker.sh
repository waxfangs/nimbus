#!/bin/sh
# Builds RACK for the stock TrimUI system (ARM64, the Brick's chip). Built on an
# older Debian (bullseye) so it runs on the system's older libraries too.
# Bullseye is past its support window, so only its base release is used,
# from the main mirror or, if that has moved on, Debian's archive.
set -e
cd "$(dirname "$0")/.."
docker run --rm --platform linux/arm64 -v "$PWD":/src -w /src debian:bullseye sh -c '
  rm -f /etc/apt/sources.list.d/*
  echo "deb http://deb.debian.org/debian bullseye main" > /etc/apt/sources.list
  if ! apt-get update -qq; then
    echo "deb http://archive.debian.org/debian bullseye main" > /etc/apt/sources.list
    apt-get -o Acquire::Check-Valid-Until=false update -qq
  fi
  apt-get install -y -qq gcc make libsdl2-dev >/dev/null
  make clean && make trimui'
echo
echo "Done: dist-trimui/Apps"
