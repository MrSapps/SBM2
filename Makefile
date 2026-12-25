ASAR := tools/asar
ROM  := build/sbm2.sfc

.PHONY: fuzz all compare disasm coverage clean verify trace verify-hybrid bot-test planner-test ppu-test spc-test spc-check overlay-test
all: compare

$(ROM): $(wildcard src/*.asm)
	@mkdir -p build
	head -c 1048576 /dev/zero > $@.tmp
	$(ASAR) --no-title-check src/main.asm $@.tmp
	mv $@.tmp $@

# Fuzz every module adapter against the interpreter (tools/fuzz_modules.sh; docs/restructure-plan.md).
fuzz: build/port/hybrid
	tools/fuzz_modules.sh

compare: $(ROM)
	@cmp $(ROM) baserom.sfc && echo "OK: $(ROM) matches baserom.sfc"

# Regenerates src/ from the ROM; overwrites any hand edits.
disasm:
	python3 -I tools/sbm2/disasm.py baserom.sfc tools/sbm2/hints.txt src $(wildcard coverage/*.cdl)

clean:
	rm -rf build

# Headless attract-mode run; writes a CDL into coverage/.
FRAMES ?= 1800
coverage:
	cd tools/mesen2 && SBM2_FRAMES=$(FRAMES) SBM2_CDL_OUT=$(CURDIR)/coverage/attract_$(FRAMES)f.cdl \
		./Mesen --testrunner --timeout=86400 $(CURDIR)/baserom.sfc $(CURDIR)/bot/cdl_dump.lua

# C port runtime: 65816 interpreter + bus, checked against a Mesen WRAM trace.
CC      ?= cc
CFLAGS  ?= -O2 -Wall -Wextra -Wno-missing-field-initializers -std=c99
PORT_INPUT  ?= port/input.txt
PORT_TRACE  ?= build/trace/ref.bin
PORT_FRAMES ?= 6000
build/port/verify: port/verify.c port/snes.c port/cpu.c port/ppu.c port/snes.h port/cpu.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -o $@ port/verify.c port/snes.c port/cpu.c port/ppu.c

# Mesen reference: WRAM at each logic frame for PORT_INPUT.
trace: $(PORT_TRACE)
$(PORT_TRACE): $(PORT_INPUT) port/trace.lua
	@mkdir -p $(dir $@)
	port/trace.sh $(PORT_INPUT) $@ $(PORT_FRAMES)

verify: build/port/verify $(PORT_TRACE)
	build/port/verify baserom.sfc $(PORT_INPUT) $(PORT_TRACE) $(VERIFY_FLAGS)

# Hybrid port: interpreter vs interpreter + native routines, frame-step mode.
HYBRID_SRC := port/hybrid.c port/native.c port/hook.c port/game.c port/snes.c port/cpu.c port/ppu.c
# The mechanically generated hooks: translations of ROM code, made at build time from the ROM
# (baserom.sfc in this directory or a parent, or $SBM2_ROM) and never committed (.gitignore).
# Each generator skips the addresses hooked in the hand-written port files, so those are its
# inputs; the generated files themselves are not (no cycle). A stamp per generator: when an
# input changes the generator reruns (it rewrites its file only if the output changed, so
# game.c is recompiled only then); the file's own rule only remakes a missing file.
GAME_GEN := port/game_c0a_gen.inc port/game_c1a_gen.inc
GEN_ROM := $(or $(SBM2_ROM),$(shell d="$$PWD"; while [ "$$d" != / ]; do [ -f "$$d/baserom.sfc" ] && { echo "$$d/baserom.sfc"; break; }; d=$$(dirname "$$d"); done))
GEN_PORT := $(filter-out $(GAME_GEN),$(wildcard port/*.c port/*.inc))
GEN_PY := tools/sbm2/opcodes.py tools/sbm2/trace.py
build/gen/c1a.stamp: tools/sbm2/gen_c1a.py tools/sbm2/gen_c1a_lists.txt docs/port-round4/c1cc.txt $(GEN_PY) $(GEN_PORT) $(GEN_ROM)
	@mkdir -p build/gen
	SBM2_ROM=$(GEN_ROM) python3 -I tools/sbm2/gen_c1a.py
	@touch $@
build/gen/c0a.stamp: tools/sbm2/hookgen.py tools/sbm2/hookgen_c0a_entries.txt tools/sbm2/symbols.txt $(GEN_PY) $(GEN_PORT) $(GEN_ROM)
	@mkdir -p build/gen
	SBM2_ROM=$(GEN_ROM) python3 -I tools/sbm2/hookgen.py --c0a
	@touch $@
port/game_c1a_gen.inc: build/gen/c1a.stamp
	@test -f $@ || SBM2_ROM=$(GEN_ROM) python3 -I tools/sbm2/gen_c1a.py
port/game_c0a_gen.inc: build/gen/c0a.stamp
	@test -f $@ || SBM2_ROM=$(GEN_ROM) python3 -I tools/sbm2/hookgen.py --c0a
GAME_INC := $(filter-out $(GAME_GEN),$(wildcard port/game_*.inc)) $(GAME_GEN)
# The structured game modules (port/game/*.cpp, docs/restructure-plan.md): compiled once, linked
# into every target that has the game (hybrid, play, sbm2, agentrun). No exceptions / RTTI, so
# no libstdc++ is needed.
GAME_CXX_SRC := $(wildcard port/game/*.cpp)
GAME_CXX_OBJ := $(patsubst port/game/%.cpp,build/port/cxxobj/%.o,$(GAME_CXX_SRC))
# What a file includes is written beside its object (-MMD), so an edit recompiles only what it touches;
# ccache is used where it is installed (or give another one: CCACHE=PROGRAM in the environment).
CCACHE ?= $(shell command -v ccache 2>/dev/null)
build/port/cxxobj/%.o: port/game/%.cpp
	@mkdir -p build/port/cxxobj
	$(CCACHE) $(CXX) -O2 -g -std=c++17 -Wall -Wextra -fno-exceptions -fno-rtti -MMD -MP -Iport -Iport/game -c -o $@ $<
# The C side, one object per file for hybrid and sbm2 alike. (The generated files must be there before the first
# compile has said who includes them.)
build/port/cobj/%.o: port/%.c | $(GAME_GEN) build/port/gauss.h
	@mkdir -p build/port/cobj
	$(CCACHE) $(CC) $(CFLAGS) -D_DEFAULT_SOURCE -MMD -MP -Ibuild/port -c -o $@ $<
# (mostly generated code, that goes as the port goes on: at -O2 it takes longer than everything else together)
build/port/cobj/game.o: CFLAGS += -O1
HYBRID_OBJ := $(patsubst port/%.c,build/port/cobj/%.o,$(HYBRID_SRC))
build/port/hybrid: $(HYBRID_OBJ) $(GAME_CXX_OBJ)
	$(CC) $(CFLAGS) -o $@ $(HYBRID_OBJ) $(GAME_CXX_OBJ)
-include $(wildcard build/port/cobj/*.d build/port/cxxobj/*.d)

# Asset extractor: graphics to PNG, music to .spc/WAV, samples/effects to WAV.
build/port/extract: port/extract.c port/snes.c port/cpu.c port/ppu.c port/spc.c port/spc_dsp.c port/snes.h port/ppu.h port/spc.h build/port/gauss.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -Ibuild/port -o $@ port/extract.c port/snes.c port/cpu.c port/ppu.c port/spc.c port/spc_dsp.c -lz -lm

# Front-end: the hybrid with the PPU drawing (SDL2 window if available).
PLAY_SRC := port/play.c port/overlay.c port/ppu.c port/hook.c port/game.c port/snes.c port/cpu.c port/spc.c port/spc_dsp.c
SDL_CFLAGS := $(shell pkg-config --cflags sdl2 2>/dev/null)
SDL_LIBS := $(shell pkg-config --libs sdl2 2>/dev/null)
build/port/play: $(PLAY_SRC) $(GAME_CXX_OBJ) $(GAME_INC) port/hook.h port/snes.h port/cpu.h port/ppu.h port/overlay.h port/spc.h build/port/ovfont.h build/port/gauss.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -Ibuild/port $(if $(SDL_LIBS),-DHAVE_SDL $(SDL_CFLAGS)) -o $@ $(PLAY_SRC) $(GAME_CXX_OBJ) $(SDL_LIBS) -lm

# The overlays' font (DejaVu Sans Mono, rasterised; needs Pillow).
build/port/ovfont.h: port/mkfont.py
	@mkdir -p build/port
	python3 port/mkfont.py $@

# The S-DSP's interpolation table (the chip's data: from Mesen's source if
# present, else fitted).
build/port/gauss.h: port/mkgauss.py
	@mkdir -p build/port
	python3 port/mkgauss.py $@

# Sound (port/spc.c, port/spc_dsp.c) unit tests.
build/port/test_spc: port/test_spc.c port/spc.c port/spc_dsp.c port/spc.h build/port/gauss.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -Ibuild/port -o $@ port/test_spc.c port/spc.c port/spc_dsp.c

spc-test: build/port/test_spc
	build/port/test_spc

# The sound side against libgme (blargg's SPC emulation, if installed) on a
# snapshot of the game's: SPC=file.spc from build/port/play -D FRAME:file.spc.
build/port/spc_check: port/spc_check.c port/spc.c port/spc_dsp.c port/spc.h build/port/gauss.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -Ibuild/port -o $@ port/spc_check.c port/spc.c port/spc_dsp.c -ldl -lm

spc-check: build/port/spc_check
	build/port/spc_check $(SPC) 10

# Overlay (port/overlay.c) unit tests.
build/port/test_overlay: port/test_overlay.c port/overlay.c port/overlay.h build/port/ovfont.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -D_DEFAULT_SOURCE -Ibuild/port -o $@ port/test_overlay.c port/overlay.c -lm

overlay-test: build/port/test_overlay
	build/port/test_overlay build/port

# Same as port/input.txt but places bombs (A) in game, so blasts get exercised.
HYBRID_INPUT ?= port/input_hybrid.txt
verify-hybrid: build/port/hybrid
	build/port/hybrid baserom.sfc $(HYBRID_INPUT) $(HYBRID_FLAGS)

# Standalone Lua 5.4 (Mesen's bundled sources) for the bot's offline tests.
LUA_SRC := tools/mesen2-src/Lua
LUA_CORE := lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate \
	lstring ltable ltm lundump lvm lzio lauxlib lbaselib lcorolib ldblib liolib lmathlib loslib \
	lstrlib ltablib lutf8lib loadlib linit
build/tools/lua: tools/lua/main.c $(LUA_CORE:%=$(LUA_SRC)/%.c)
	@mkdir -p build/tools
	$(CC) -O2 -std=gnu99 -DLUA_USE_LINUX -I$(LUA_SRC) -o $@ $^ -lm -ldl

# The bot on the port (frame-step, no Mesen): bot/drive.py --port.
# (the core as one unit, port/core_unity.c: the CPU's bus calls inline)
BOTRUN_SRC := port/botrun.c port/core_unity.c
build/port/botrun: $(BOTRUN_SRC) port/snes.c port/cpu.c port/ppu.c port/snes.h port/cpu.h port/ppu.h port/path_pad.h $(LUA_CORE:%=$(LUA_SRC)/%.c)
	@mkdir -p build/port
	$(CC) -O2 -std=gnu99 -DLUA_USE_LINUX -I$(LUA_SRC) -Iport -o $@ $(BOTRUN_SRC) $(LUA_CORE:%=$(LUA_SRC)/%.c) -lm -ldl -lpthread

# botrun with the C++ agent built in: run with no script, its C driver plays
# the game with planner/agent.cpp (port/botrun.c cd_*). C objects via $(CC), linked with $(CXX).
AGENT_CXX := $(filter-out planner/test/%,$(wildcard planner/*.cpp))
AGENT_OBJ := build/port/agentobj
# The oracle cache's key (SBM2_AGCACHE): whatever decides a run's outcome.
AGENT_CORE_ID = $(shell cat port/snes.c port/cpu.c port/ppu.c port/*.h port/*.inc port/game/*.cpp port/game/*.hpp port/hook.c port/game.c port/core_unity.c port/botrun.c planner/agent_api.h | md5sum | cut -c1-16)
build/port/agentrun: $(BOTRUN_SRC) port/hook.c port/game.c port/snes.c port/cpu.c port/ppu.c port/*.h $(GAME_INC) $(GAME_CXX_OBJ) planner/*.cpp planner/*.hpp planner/agent_api.h
	@mkdir -p $(AGENT_OBJ)
	$(CC) -O2 -std=gnu99 -DLUA_USE_LINUX -DSBM2_AGENT -DSBM2_CORE_ID=\"$(AGENT_CORE_ID)\" -I$(LUA_SRC) -Iport -Iplanner -c port/botrun.c -o $(AGENT_OBJ)/botrun.o
	$(CC) -O2 -std=gnu99 -Iport -c port/core_unity.c -o $(AGENT_OBJ)/core.o
	$(CC) -O2 -g -std=gnu99 -Iport -c port/hook.c -o $(AGENT_OBJ)/hook.o
	$(CC) -O2 -g -std=gnu99 -Iport -c port/game.c -o $(AGENT_OBJ)/game.o
	@for f in $(GAME_CXX_OBJ); do cp $$f $(AGENT_OBJ)/game_$$(basename $$f) || exit 1; done
	@for f in $(LUA_CORE); do [ $(AGENT_OBJ)/lua_$$f.o -nt $(LUA_SRC)/$$f.c ] || \
	  $(CC) -O2 -std=gnu99 -DLUA_USE_LINUX -I$(LUA_SRC) -c $(LUA_SRC)/$$f.c -o $(AGENT_OBJ)/lua_$$f.o || exit 1; done
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -Iplanner -o $@ $(AGENT_OBJ)/*.o $(AGENT_CXX) -lm -ldl -lpthread

# Front-end PPU unit tests (port/ppu.c).
build/port/test_ppu: port/test_ppu.c port/ppu.c port/ppu.h port/snes.h
	@mkdir -p build/port
	$(CC) $(CFLAGS) -o $@ port/test_ppu.c port/ppu.c

ppu-test: build/port/test_ppu
	build/port/test_ppu

# New C++ planner (planner/): unit tests on world view snapshots
# (docs/worldview.md), no emulator.
PLANNER_SRC := $(wildcard planner/*.cpp)
build/planner/test: $(PLANNER_SRC) planner/*.hpp planner/*.h planner/test/*.cpp port/path_pad.h
	@mkdir -p build/planner
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -Iplanner -Iport -o $@ $(PLANNER_SRC) planner/test/*.cpp

planner-test: build/planner/test build/planner/plan
	build/planner/test planner/test/worlds

# plan <snapshot> [goal]: the goal layer's plan for one world view.
build/planner/plan: $(PLANNER_SRC) planner/*.hpp planner/tools/plan_main.cpp
	@mkdir -p build/planner
	$(CXX) -O2 -g -std=c++17 -Wall -Wextra -Iplanner -o $@ $(PLANNER_SRC) planner/tools/plan_main.cpp

# Planner / steering unit tests on text maps (bot/test/maps), no emulator.
bot-test: build/tools/lua
	build/tools/lua bot/test/test_planner.lua
	build/tools/lua bot/test/test_models.lua

# Standalone playable game: the native driver (port/native.c) with the SDL2 front-end
# (port/sdl_main.cpp): window, sound, keyboard / game controller. Needs the SDL2 development
# files (sdl2-config); the ROM is read at run time.
CXX      ?= c++
SBM2_C   := port/native.c port/hook.c port/game.c port/snes.c port/cpu.c port/ppu.c port/spc.c port/spc_dsp.c
SBM2_OBJ := $(patsubst port/%.c,build/port/cobj/%.o,$(SBM2_C))
SDL2_CONFIG ?= sdl2-config
build/port/sbm2: port/sdl_main.cpp $(SBM2_OBJ) $(GAME_CXX_OBJ) port/hook.h port/native.h port/snes.h port/cpu.h port/ppu.h port/spc.h
	@command -v $(SDL2_CONFIG) >/dev/null || { echo "sbm2 needs the SDL2 development files ($(SDL2_CONFIG) not found)"; exit 1; }
	$(CXX) -O2 -Wall -Wextra -std=c++17 $$($(SDL2_CONFIG) --cflags) -Iport -o $@ port/sdl_main.cpp $(SBM2_OBJ) $(GAME_CXX_OBJ) $$($(SDL2_CONFIG) --libs) -lm
