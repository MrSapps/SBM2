# The game, its asset files, the bot and their tests:
#   cmake -B build && cmake --build build      the programs go to build/bin
cmake_minimum_required(VERSION 3.16)
project(sbm2 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Debug, Release or RelWithDebInfo" FORCE)
endif()
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "-O2 -g")   # (the asserts stay in)
add_compile_options(-Wall -Wextra)

# ccache is used where it is installed. Another one: -DCMAKE_CXX_COMPILER_LAUNCHER=PROGRAM
find_program(CCACHE ccache)
if(CCACHE AND NOT CMAKE_CXX_COMPILER_LAUNCHER)
  set(CMAKE_CXX_COMPILER_LAUNCHER ${CCACHE})
endif()

find_package(ZLIB REQUIRED)
find_package(SDL2 QUIET)

# part(NAME FOLDER [INCLUDE_FOLDER...]): the .cpp files of a folder, without its programs.
function(part name folder)
  file(GLOB files CONFIGURE_DEPENDS ${folder}/*.cpp)
  list(FILTER files EXCLUDE REGEX "/(main|test)\\.cpp$")
  add_library(${name} OBJECT ${files})
  target_include_directories(${name} PRIVATE ${ARGN} source)
endfunction()

part(game source/game source/game)
part(video source/video)
part(audio source/audio)
part(assets_files source/assets)
part(bot_planner source/bot source/bot source/game)
part(bot_play source/bot/play source/bot source/game)
add_library(game_files OBJECT source/app/game_data.cpp source/app/recording.cpp)
target_include_directories(game_files PRIVATE source)
foreach(name game audio assets_files)
  target_compile_options(${name} PRIVATE -fno-exceptions -fno-rtti)
endforeach()

# The game.
if(SDL2_FOUND)
  add_executable(sbm2 source/app/main.cpp source/app/golden.cpp)
  target_include_directories(sbm2 PRIVATE source)
  target_link_libraries(sbm2 PRIVATE game_files video audio game assets_files SDL2::SDL2 ZLIB::ZLIB)
else()
  message(WARNING "No SDL2 development files: everything but the game itself (sbm2) is built")
endif()

# The bot: plays the game with no window.
add_executable(bot source/bot/play/main.cpp)
target_include_directories(bot PRIVATE source/bot source source/game)
target_link_libraries(bot PRIVATE bot_play bot_planner game_files game assets_files ZLIB::ZLIB)

# plan WORLD [GOAL]: the bot's plan for a world view in a file (docs/worldview.md).
add_executable(plan source/bot/tools/plan_main.cpp)
target_include_directories(plan PRIVATE source/bot source source/game)
target_link_libraries(plan PRIVATE bot_planner game)

# The program that makes the asset files (docs/assets.md).
add_executable(assets source/assets/main.cpp)
target_link_libraries(assets PRIVATE assets_files ZLIB::ZLIB)

# The tests. assets_test and audio_test need asset files: tools/check.sh runs them.
add_executable(assets_test source/assets/test.cpp)
target_link_libraries(assets_test PRIVATE assets_files ZLIB::ZLIB)
add_executable(audio_test source/audio/test.cpp source/app/game_data.cpp source/game/data.cpp
  source/game/arena_tables.cpp source/game/bomb_tables.cpp source/game/boss_tables.cpp source/game/enemy_tables.cpp
  source/game/menu_tables.cpp source/game/player_tables.cpp source/game/stage_tables.cpp)
target_link_libraries(audio_test PRIVATE audio assets_files ZLIB::ZLIB)
foreach(name assets assets_test audio_test)
  target_include_directories(${name} PRIVATE source)
endforeach()

file(GLOB bot_tests CONFIGURE_DEPENDS test/bot/*.cpp)
add_executable(bot_test ${bot_tests})
target_include_directories(bot_test PRIVATE source/bot source source/game)
target_link_libraries(bot_test PRIVATE bot_planner game)

enable_testing()
add_test(NAME bot COMMAND bot_test ${CMAKE_SOURCE_DIR}/test/bot/worlds)
