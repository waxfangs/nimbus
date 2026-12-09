.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99
SDL_CFLAGS = $(shell sdl2-config --cflags)
SDL_LIBS   = $(shell sdl2-config --libs)
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

FX   = fx_registry.c fx_reverb.c fx_delay.c fx_mod.c fx_filter.c fx_texture.c fx_dynamics.c fx_strange.c fx_spectral.c fx_more.c dsp.c
CORE = engine.c patch.c $(FX)
UI   = screen.c view.c draw.c
SRC  = main.c audio.c log.c battery.c surprise.c linemix.c volmon.c $(UI) $(CORE)
HDR  = $(wildcard *.h)

rack: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm -lpthread

port: rack
> rm -rf dist && mkdir -p dist/ports/rack
> cp RACK.sh RACK.sh.keys dist/ports/
> cp rack controls.cfg README.txt dist/ports/rack/
> chmod +x dist/ports/RACK.sh dist/ports/rack/rack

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
> rm -rf rack dist fxtest enginetest shot viewtest shots

.PHONY: port test shots viewtest clean
