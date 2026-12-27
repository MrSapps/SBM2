# The game, its asset files, the bot and their tests. Heavy work: tools/heavy.sh make ...
.PHONY: all test planner-test
all: build/port/sbm2 build/port/bot build/port/assets

CC       ?= cc
CXX      ?= c++
CFLAGS   ?= -O2 -Wall -Wextra -Wno-missing-field-initializers -std=c99
CXXFLAGS ?= -O2 -g -std=c++17 -Wall -Wextra
# ccache is used where it is installed (or give another one: CCACHE=PROGRAM in the environment).
CCACHE ?= $(shell command -v ccache 2>/dev/null)
SDL2_CONFIG ?= sdl2-config

GAME_OBJ   := $(patsubst port/game/%.cpp,build/port/cxxobj/%.o,$(wildcard port/game/*.cpp))
C_OBJ      := $(patsubst %,build/port/cobj/%.o,bus dead_scratch snes)
AUDIO_OBJ  := $(patsubst port/audio/%.cpp,build/port/audioobj/%.o,$(filter-out port/audio/test.cpp,$(wildcard port/audio/*.cpp)))
ASSETS_OBJ := $(patsubst port/assets/%.cpp,build/port/assetobj/%.o,$(filter-out port/assets/main.cpp port/assets/test.cpp,$(wildcard port/assets/*.cpp)))
PLANNER_SRC := $(wildcard planner/*.cpp)
HOST_OBJ   := $(patsubst %.cpp,build/port/botobj/%.o,port/game_data.cpp port/recording.cpp)
VIDEO_OBJ  := build/port/botobj/port/video/draw.o
BOT_OBJ    := $(patsubst %.cpp,build/port/botobj/%.o,$(PLANNER_SRC) $(wildcard planner/play/*.cpp))

# What a file includes is written beside its object (-MMD), so an edit recompiles only what it touches.
build/port/cxxobj/%.o: port/game/%.cpp
	@mkdir -p $(dir $@)
	$(CCACHE) $(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -Iport -Iport/game -c -o $@ $<
build/port/cobj/%.o: port/%.c
	@mkdir -p $(dir $@)
	$(CCACHE) $(CC) $(CFLAGS) -D_DEFAULT_SOURCE -MMD -MP -c -o $@ $<
build/port/assetobj/%.o: port/assets/%.cpp
	@mkdir -p $(dir $@)
	$(CCACHE) $(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -Iport -c -o $@ $<
build/port/audioobj/%.o: port/audio/%.cpp
	@mkdir -p $(dir $@)
	$(CCACHE) $(CXX) $(CXXFLAGS) -fno-exceptions -fno-rtti -MMD -MP -c -o $@ $<
build/port/botobj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CCACHE) $(CXX) $(CXXFLAGS) -MMD -MP -Iplanner -Iport -Iport/game -c -o $@ $<
-include $(wildcard build/port/cobj/*.d build/port/cxxobj/*.d build/port/assetobj/*.d build/port/audioobj/*.d)
-include $(wildcard build/port/botobj/planner/*.d build/port/botobj/planner/play/*.d build/port/botobj/port/*.d build/port/botobj/port/video/*.d)

# The game (needs the SDL2 development files).
build/port/sbm2: port/sdl_main.cpp port/golden.cpp port/golden.hpp $(HOST_OBJ) $(VIDEO_OBJ) $(AUDIO_OBJ) $(C_OBJ) $(GAME_OBJ) $(ASSETS_OBJ) port/snes.h
	@command -v $(SDL2_CONFIG) >/dev/null || { echo "sbm2 needs the SDL2 development files ($(SDL2_CONFIG) not found)"; exit 1; }
	$(CXX) $(CXXFLAGS) $$($(SDL2_CONFIG) --cflags) -Iport -o $@ $(filter %.cpp %.o,$^) $$($(SDL2_CONFIG) --libs) -lz -lm

# The bot: plays the game with no window.
build/port/bot: $(BOT_OBJ) $(HOST_OBJ) $(C_OBJ) $(GAME_OBJ) $(ASSETS_OBJ)
	$(CXX) -o $@ $^ -lz -lm

# The program that makes the asset files (docs/assets.md), and its test.
build/port/assets: port/assets/main.cpp $(ASSETS_OBJ)
	$(CXX) $(CXXFLAGS) -Iport -o $@ $^ -lz
build/port/assets_test: port/assets/test.cpp $(ASSETS_OBJ)
	$(CXX) $(CXXFLAGS) -Iport -Iport/assets -o $@ $^ -lz

# Plays all sounds and says what came out.
build/port/audio_test: port/audio/test.cpp build/port/botobj/port/game_data.o $(AUDIO_OBJ) $(ASSETS_OBJ) build/port/cobj/snes.o build/port/cxxobj/moved_data.o
	$(CXX) $(CXXFLAGS) -Iport -o $@ $^ -lz

test: planner-test

planner-test: build/planner/test build/planner/plan
	build/planner/test planner/test/worlds
build/planner/test: $(PLANNER_SRC) planner/*.hpp planner/*.h planner/test/*.cpp port/path_pad.h
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Iplanner -Iport -o $@ $(PLANNER_SRC) planner/test/*.cpp
# plan <snapshot> [goal]: the goal layer's plan for one world view.
build/planner/plan: $(PLANNER_SRC) planner/*.hpp planner/tools/plan_main.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Iplanner -o $@ $(PLANNER_SRC) planner/tools/plan_main.cpp

# Standalone Lua 5.4 (Mesen's bundled sources) for the bot's offline tests.
LUA_SRC := tools/mesen2-src/Lua
LUA_CORE := lapi lcode lctype ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate \
	lstring ltable ltm lundump lvm lzio lauxlib lbaselib lcorolib ldblib liolib lmathlib loslib \
	lstrlib ltablib lutf8lib loadlib linit
build/tools/lua: tools/lua/main.c $(LUA_CORE:%=$(LUA_SRC)/%.c)
	@mkdir -p build/tools
	$(CC) -O2 -std=gnu99 -DLUA_USE_LINUX -I$(LUA_SRC) -o $@ $^ -lm -ldl

.PHONY: bot-test compare disasm
# Planner / steering unit tests on text maps (bot/test/maps), no emulator.
bot-test: build/tools/lua
	build/tools/lua bot/test/test_planner.lua
	build/tools/lua bot/test/test_models.lua

# The disassembly (tools/sbm2): src/ from the ROM, and the ROM from src/.
build/sbm2.sfc: $(wildcard src/*.asm)
	head -c 1048576 /dev/zero > $@.tmp
	tools/asar --no-title-check src/main.asm $@.tmp
	mv $@.tmp $@
compare: build/sbm2.sfc
	cmp $< baserom.sfc
disasm:
	python3 -I tools/sbm2/disasm.py baserom.sfc tools/sbm2/hints.txt src $(wildcard coverage/*.cdl)
