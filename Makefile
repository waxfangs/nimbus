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
SRC  = main.c audio.c log.c battery.c surprise.c linemix.c volmon.c platform.c $(UI) $(CORE)
HDR  = $(wildcard *.h)

rack: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm -lpthread

port: rack
> rm -rf dist && mkdir -p dist/ports/rack
> cp RACK.sh RACK.sh.keys dist/ports/
> cp rack controls.cfg README.txt dist/ports/rack/
> chmod +x dist/ports/RACK.sh dist/ports/rack/rack

# The Raspberry Pi box: the program, its settings and the pieces that start it at power-on
pi: rack
> rm -rf dist-pi && mkdir -p dist-pi/rack
> cp rack README.txt pi/README-PI.txt pi/install.sh pi/rack.service pi/rack-before.sh pi/rack-after.sh dist-pi/rack/
> cp pi/controls.cfg dist-pi/rack/controls.cfg
> sed -n 's/^#define VERSION "\(.*\)"/\1/p' main.c > dist-pi/rack/VERSION
> chmod +x dist-pi/rack/rack dist-pi/rack/install.sh

# The stock TrimUI system (Brick Pro): two apps to copy into the card's Apps folder
trimui: rack
> rm -rf dist-trimui && mkdir -p dist-trimui/Apps/RACK dist-trimui/Apps/RACKBUTTONS
> cp rack README.txt trimui/README-TRIMUI.txt trimui/launch.sh trimui/config.json trimui/icon.png trimui/controls.cfg dist-trimui/Apps/RACK/
> cp trimui/buttons/launch.sh trimui/buttons/config.json trimui/buttons/icon.png dist-trimui/Apps/RACKBUTTONS/
> chmod +x dist-trimui/Apps/RACK/rack dist-trimui/Apps/RACK/launch.sh dist-trimui/Apps/RACKBUTTONS/launch.sh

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
> rm -rf rack dist dist-pi dist-trimui fxtest enginetest shot viewtest shots

.PHONY: port pi trimui test shots viewtest clean
