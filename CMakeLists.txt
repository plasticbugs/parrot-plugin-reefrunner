# Reef Runner: Skim a hover-skiff over a coral sea and stop the mechanical swarm.
#
#   cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
#   ninja -C build                     -> build/REEFRUN.CVP
#
# and copy the .CVP into the card's /PLUGINS folder (docs/getting-started.md).
# Made by tools/new-plugin.py.
cmake_minimum_required(VERSION 3.13)
include(cmake/parrotcart.cmake)
project(reef_runner C CXX ASM)
parrotcart_init()

# The same source makes the same file, whenever and wherever it's built (your
# Mac today, GitHub's release build tomorrow): __DATE__ and __TIME__ come from
# SOURCE_DATE_EPOCH, fixed here (2026-12-20).
set(BUILD_EPOCH 1797724800)
set(CMAKE_C_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})
set(CMAKE_CXX_COMPILER_LAUNCHER ${CMAKE_COMMAND} -E env SOURCE_DATE_EPOCH=${BUILD_EPOCH})

add_executable(reef_runner src/main.c src/frame.c src/game.c src/input.c src/models.c src/render.c src/sound.c
               ${PARROTCART_DIR}/lib/poly/poly.c ${PARROTCART_DIR}/lib/fix3d/fix3d.c ${PARROTCART_DIR}/lib/g2buf/g2buf.c)
target_include_directories(reef_runner PRIVATE ${PARROTCART_DIR}/lib ${PARROTCART_SDK}/midihello)
parrotcart_frames(reef_runner)           # a whole picture every TV frame: the frame kernel

# The features (docs/features.md). Each one links its code, sets up the
# USB port with only what it needs, and puts its flag in the .CVP's USES:
#   PADS KEYBOARD MOUSE MIDI_IN   the USB port as a host, through a powered hub
#   MIDI_OUT                      the USB port as a MIDI device, on a computer
#   MIDI_TIMED                    with MIDI_IN or MIDI_OUT: MIDI sent on time
#   PSRAM                         the 8 MB PSRAM
#   CARD                          the card: files and saves (a plugin with
#                                 OPENS needs it to read its file)
# To add one later, add its word here and its code to src/main.c.
cvcart_features(reef_runner PADS)

# The plugin (docs/plugin-rules.md): the ID is yours for good; the version
# is the release's tag without its v.
# cmake -DREEF_FAULT_TEST=ON: the fault test (TEST.txt): 9 held 2 s is a fault, 7 held 2 s a hang.
# Its own id, name and file, so the menu never takes it for the game.
option(REEF_FAULT_TEST "the fault test build" OFF)
set(REEF_ID parrotcart.reefrun)
set(REEF_NAME "Reef Runner")
set(REEF_FILE REEFRUN.CVP)
if(REEF_FAULT_TEST)
    target_compile_definitions(reef_runner PRIVATE REEF_FAULT_TEST=1)
    set(REEF_ID parrotcart.reefrun-faults)
    set(REEF_NAME "Reef Runner Fault Test")
    set(REEF_FILE REEFFLT.CVP)
endif()
cvcart_plugin(reef_runner ID ${REEF_ID} NAME "${REEF_NAME}" VERSION 0.1.2 BY "Parrot Cart"
              ICON src/icon.txt README README.md FILE ${REEF_FILE})
