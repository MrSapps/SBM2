# The game, its asset files, the bot and their tests.
.PHONY: all test
B := build/bin
all: $B/sbm2 $B/bot $B/assets

CXX      ?= c++
CXXFLAGS ?= -O2 -g -std=c++17 -Wall -Wextra
# ccache is used where it is installed (or give another one: CCACHE=PROGRAM in the environment).
CCACHE ?= $(shell command -v ccache 2>/dev/null)
SDL2_CONFIG ?= sdl2-config

objects = $(patsubst %.cpp,build/obj/%.o,$(filter-out %/main.cpp %/test.cpp,$(wildcard $(1:%=%/*.cpp))))
GAME   := $(call objects,source/game)
VIDEO  := $(call objects,source/video)
AUDIO  := $(call objects,source/audio)
ASSETS := $(call objects,source/assets)
APP    := build/obj/source/app/game_data.o build/obj/source/app/recording.o
BOT    := $(call objects,source/bot)

# What a file includes is written beside its object (-MMD), so an edit recompiles only what it touches.
INCLUDES = -Isource
build/obj/source/bot/% build/obj/test/%: INCLUDES = -Isource/bot -Isource -Isource/game
build/obj/source/game/%: INCLUDES = -Isource -Isource/game -fno-exceptions -fno-rtti
build/obj/source/audio/% build/obj/source/assets/%: INCLUDES = -Isource -fno-exceptions -fno-rtti
build/obj/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CCACHE) $(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c -o $@ $<
-include $(wildcard build/obj/*/*/*.d build/obj/*/*/*/*.d)

# The game (needs the SDL2 development files).
build/obj/source/app/main.o: INCLUDES = -Isource $(shell $(SDL2_CONFIG) --cflags 2>/dev/null)
$B/sbm2: build/obj/source/app/main.o build/obj/source/app/golden.o $(APP) $(VIDEO) $(AUDIO) $(GAME) $(ASSETS)
	@mkdir -p $B
	$(CXX) -o $@ $^ $$($(SDL2_CONFIG) --libs) -lz -lm

# The bot: plays the game with no window.
$B/bot: $(call objects,source/bot/play) build/obj/source/bot/play/main.o $(BOT) $(APP) $(GAME) $(ASSETS)
	@mkdir -p $B
	$(CXX) -o $@ $^ -lz -lm

# The program that makes the asset files (docs/assets.md), and its test.
$B/assets: build/obj/source/assets/main.o $(ASSETS)
	@mkdir -p $B
	$(CXX) -o $@ $^ -lz
$B/assets_test: build/obj/source/assets/test.o $(ASSETS)
	@mkdir -p $B
	$(CXX) -o $@ $^ -lz

# Plays all sounds and says what came out.
$B/audio_test: build/obj/source/audio/test.o build/obj/source/app/game_data.o $(AUDIO) $(ASSETS) build/obj/source/game/data.o
	@mkdir -p $B
	$(CXX) -o $@ $^ -lz

test: $B/bot_test
	$B/bot_test test/bot/worlds
$B/bot_test: $(patsubst %.cpp,build/obj/%.o,$(wildcard test/bot/*.cpp)) $(BOT) $(GAME)
	@mkdir -p $B
	$(CXX) -o $@ $^ -lm

# plan WORLD [GOAL]: the bot's plan for a world view in a file (docs/worldview.md).
$B/plan: build/obj/source/bot/tools/plan_main.o $(BOT) $(GAME)
	@mkdir -p $B
	$(CXX) -o $@ $^ -lm
