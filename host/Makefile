# Host build of the simulator, the unit tests and the screenshot demos.
#
#   make test          build and run every unit test
#   make shots         render the application screens into out/*.png
#   make clean
#
# Needs a C compiler (clang or gcc), make and python3. Nothing here is needed
# to build the firmware. It exists so that the logic can be tested on a PC.

CC      ?= cc
PYTHON  ?= python3
OUT     ?= out
ROOT    := ..
WARN    := -Wall -Wextra -Wconversion -Wshadow -Wmissing-prototypes
SAN     ?= -fsanitize=address,undefined -fno-sanitize-recover=undefined
CFLAGS  := -std=c99 -O1 -g $(WARN) $(SAN) -DHOST_BUILD -DHOST_MVE_EMULATION -I$(ROOT)/common -Isim -Itests
LDLIBS  := -lm

COMMON  := $(wildcard $(ROOT)/common/util/*.c) $(wildcard $(ROOT)/common/gfx/*.c) \
           $(wildcard $(ROOT)/common/vision/*.c) $(wildcard $(ROOT)/common/nn/*.c) \
           $(wildcard $(ROOT)/common/appkit/*.c)
SIM     := sim/sim.c

TESTS   := $(patsubst tests/%.c,%,$(wildcard tests/test_*.c))

# Every application runs in the simulator under a scripted scenario (scenarios/<app>.c). A scenario plays
# touch input, checks results and saves screenshots.
APPS    := $(patsubst scenarios/%.c,%,$(wildcard scenarios/*.c))

.PHONY: test shots apps clean

test: $(addprefix $(OUT)/,$(TESTS))
	@fail=0; for t in $(TESTS); do $(OUT)/$$t || fail=1; done; \
	if [ $$fail -eq 0 ]; then echo "ALL HOST TESTS PASSED"; else echo "SOME HOST TESTS FAILED"; exit 1; fi

# The models are generated C files that belong to the applications. The tests link them too.
MODELS  := $(wildcard $(ROOT)/apps/*/model_*.c)
MODELI  := $(addprefix -I,$(sort $(dir $(MODELS))))

$(OUT)/test_%: tests/test_%.c $(COMMON) $(SIM) $(MODELS) tests/test.h | $(OUT)
	$(CC) $(CFLAGS) $(MODELI) $< $(COMMON) $(SIM) $(MODELS) -o $@ $(LDLIBS)

$(OUT)/demo_gfx: tests/demo_gfx.c $(COMMON) $(SIM) | $(OUT)
	$(CC) $(CFLAGS) $< $(COMMON) $(SIM) -o $@ $(LDLIBS)

.SECONDEXPANSION:
$(OUT)/app_%: scenarios/%.c $$(wildcard $(ROOT)/apps/%/*.c) $(COMMON) $(SIM) sim/scenario.h | $(OUT)
	$(CC) $(CFLAGS) -I$(ROOT)/apps/$* $< $(wildcard $(ROOT)/apps/$*/*.c) $(COMMON) $(SIM) -o $@ $(LDLIBS)

# Runs every scenario. Each one stops with an error if a check fails.
apps: $(addprefix $(OUT)/app_,$(APPS))
	@mkdir -p $(OUT)/shots
	@fail=0; for a in $(APPS); do $(OUT)/app_$$a $(OUT)/shots || fail=1; done; \
	if [ $$fail -eq 0 ]; then echo "ALL SCENARIOS PASSED"; else echo "SOME SCENARIOS FAILED"; exit 1; fi

# Scenarios plus conversion of their screenshots to PNG.
shots: apps $(OUT)/demo_gfx
	$(OUT)/demo_gfx $(OUT)/shots/demo_gfx.ppm
	@for f in $(OUT)/shots/*.ppm; do $(PYTHON) $(ROOT)/tools/ppm2png.py $$f $${f%.ppm}.png; done

$(OUT):
	mkdir -p $(OUT)

clean:
	rm -rf $(OUT)
