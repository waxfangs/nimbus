.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99
SDL_CFLAGS = $(shell sdl2-config --cflags)
SDL_LIBS   = $(shell sdl2-config --libs)
# the Brick's chip; the Pi box build passes MCPU=cortex-a72 (Raspberry Pi 4)
MCPU ?= cortex-a53
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=$(MCPU)
endif

FX   = fx_registry.c fx_reverb.c fx_delay.c fx_mod.c fx_filter.c fx_texture.c fx_dynamics.c fx_strange.c fx_spectral.c fx_more.c dsp.c
CORE = engine.c patch.c warp.c $(FX)
UI   = screen.c view.c draw.c
SRC  = main.c audio.c log.c battery.c surprise.c linemix.c volmon.c platform.c mictest.c catch.c $(UI) $(CORE)
HDR  = $(wildcard *.h)

skiff: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm -lpthread

port: skiff
> rm -rf dist && mkdir -p dist/ports/skiff
> cp SKIFF.sh SKIFF.sh.keys "SKIFF MIC TEST.sh" "SKIFF MIC TEST.sh.keys" dist/ports/
> cp skiff controls.cfg README.txt dist/ports/skiff/
> chmod +x dist/ports/SKIFF.sh "dist/ports/SKIFF MIC TEST.sh" dist/ports/skiff/skiff

# The Raspberry Pi box: the program, its settings and the pieces that start it at power-on
pi: skiff
> rm -rf dist-pi && mkdir -p dist-pi/skiff
> cp skiff README.txt pi/README-PI.txt pi/install.sh pi/skiff.service pi/skiff-before.sh pi/skiff-after.sh dist-pi/skiff/
> cp pi/controls.cfg dist-pi/skiff/controls.cfg
> sed -n 's/^#define VERSION "\(.*\)"/\1/p' main.c > dist-pi/skiff/VERSION
> chmod +x dist-pi/skiff/skiff dist-pi/skiff/install.sh

# The stock TrimUI system (Brick Pro): two apps to copy into the card's Apps folder
trimui: skiff
> rm -rf dist-trimui && mkdir -p dist-trimui/Apps/SKIFF dist-trimui/Apps/SKIFFBUTTONS dist-trimui/Apps/SKIFFMICTEST
> cp skiff README.txt trimui/README-TRIMUI.txt trimui/launch.sh trimui/config.json trimui/icon.png trimui/controls.cfg dist-trimui/Apps/SKIFF/
> cp trimui/buttons/launch.sh trimui/buttons/config.json trimui/buttons/icon.png dist-trimui/Apps/SKIFFBUTTONS/
> cp trimui/mictest/launch.sh trimui/mictest/config.json trimui/icon.png dist-trimui/Apps/SKIFFMICTEST/
> chmod +x dist-trimui/Apps/SKIFFMICTEST/launch.sh dist-trimui/Apps/SKIFF/skiff dist-trimui/Apps/SKIFF/launch.sh dist-trimui/Apps/SKIFFBUTTONS/launch.sh

# PC-only checks: every effect, the chain, and screen images
test: $(CORE) $(HDR) test/fxtest.c test/enginetest.c
> $(CC) $(CFLAGS) -o fxtest test/fxtest.c $(FX) -lm && ./fxtest
> $(CC) $(CFLAGS) -o enginetest test/enginetest.c $(CORE) -lm && ./enginetest

shots: $(CORE) $(UI) $(HDR) test/shot.c
> mkdir -p shots && $(CC) $(CFLAGS) -o shot test/shot.c $(UI) $(CORE) -lm && ./shot

# VIEW: time every style and run the flash test with harsh audio (takes minutes)
viewtest: view.c draw.c $(HDR) test/viewtest.c
> mkdir -p shots && $(CC) $(CFLAGS) -o viewtest test/viewtest.c view.c draw.c -lm && ./viewtest shots

clean:
> rm -rf skiff dist dist-pi dist-trimui fxtest enginetest shot viewtest shots

.PHONY: port pi trimui test shots viewtest clean
