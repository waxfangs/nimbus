.RECIPEPREFIX = >
CC     ?= gcc
CFLAGS ?= -O2
CFLAGS += -Wall -std=gnu99
SDL_CFLAGS = $(shell sdl2-config --cflags)
SDL_LIBS   = $(shell sdl2-config --libs)
ifeq ($(shell uname -m),aarch64)
CFLAGS += -mcpu=cortex-a53
endif

FX   = fx_registry.c fx_reverb.c fx_delay.c fx_mod.c fx_filter.c fx_texture.c fx_dynamics.c fx_strange.c fx_spectral.c dsp.c
CORE = engine.c patch.c $(FX)
UI   = screen.c draw.c
SRC  = main.c audio.c log.c battery.c surprise.c linemix.c $(UI) $(CORE)
HDR  = $(wildcard *.h)

tacklebox: $(SRC) $(HDR)
> $(CC) $(CFLAGS) $(SDL_CFLAGS) -o $@ $(SRC) $(SDL_LIBS) -lm

port: tacklebox
> rm -rf dist && mkdir -p dist/ports/tacklebox
> cp Tacklebox.sh Tacklebox.sh.keys dist/ports/
> cp tacklebox controls.cfg README.txt dist/ports/tacklebox/
> chmod +x dist/ports/Tacklebox.sh dist/ports/tacklebox/tacklebox

# PC-only checks: every effect, the chain, and screen images
test: $(CORE) $(HDR) test/fxtest.c test/enginetest.c
> $(CC) $(CFLAGS) -o fxtest test/fxtest.c $(FX) -lm && ./fxtest
> $(CC) $(CFLAGS) -o enginetest test/enginetest.c $(CORE) -lm && ./enginetest

shots: $(CORE) $(UI) $(HDR) test/shot.c
> mkdir -p shots && $(CC) $(CFLAGS) -o shot test/shot.c $(UI) $(CORE) -lm && ./shot

clean:
> rm -rf tacklebox dist fxtest enginetest shot shots

.PHONY: port test shots clean
