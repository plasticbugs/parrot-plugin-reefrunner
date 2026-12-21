# Reef Runner

Skim a hover-skiff over a coral sea and stop the mechanical swarm.

Fly low between the reef stacks, through the arches and the rings, and shoot down the jelly drones, the crab tanks on the islands and the skimmer boats. After two minutes and twenty seconds the Dredger comes up out of the water. Its core is under a hatch at the bow, which opens for three seconds at a time. Hit it there.

The picture is flat-shaded 3D at 30 pictures a second.

## Controls

| | Console controller | USB pad |
|---|---|---|
| Steer | Stick (a tap steers a little, hold it for all the way) | Left stick or d-pad |
| Cannon | Left fire (hold it) | A |
| Depth charge | Right fire | B |
| Boost | 3, or the Super Action Controller's purple button | R or ZR |
| Brake | 1, or the blue button | L or ZL |
| Spin (turns shots away) | 5 | Y |
| Pause | # | Start |
| Camera roll on or off | 0 | Select |
| Up and down swapped (inverted) or not | 2 | Left stick click |
| Pictures a second on the TV | 8 | Right stick click |

RESET, or both fire buttons and * held for 2 seconds (Select and Start on a USB pad), goes back to the cart's menu.

The shield bar is at the bottom left and the depth charges are next to it. A green ring adds to the shield. A crate behind a big stack is one more depth charge.

## What it needs

Nothing but the cart. For game pads, put a powered USB hub between them and the cart, because the cart can't power them.

## Credits

- Parrot Cart plugin template and SDK, by the Parrot Cart contributors, MIT: <https://github.com/plasticbugs/parrot-plugin-template>
- TinyUSB, by Ha Thach and contributors, MIT: <https://github.com/hathach/tinyusb>
- Raspberry Pi Pico SDK, BSD 3-Clause: <https://github.com/raspberrypi/pico-sdk>

## License

MIT. See LICENSE. THIRD-PARTY.md lists the parts that came from other projects.

## Building

```sh
cmake -B build -G Ninja -DPICO_SDK_PATH=$HOME/pico-sdk
ninja -C build
```

That makes `build/REEFRUN.CVP`. With `-DREEF_FAULT_TEST=ON` (in another build folder) it makes `REEFFLT.CVP`, the fault test.

- `test/run.sh reefrun reefrun-usb reefrun-play reefrun-boss reefrun-fault` tries it on a model of the console, and in MAME when it's there.
- `sim/run.sh src` plays it in a window.
- `test/bench.c` is the speed test for `tools/armcount` (how to run it is at its top).

The game is in `src/game.c`, the 3D picture in `src/render.c` and `src/models.c`, the controls in `src/input.c`, the sound in `src/sound.c`, and the cart's side in `src/main.c`.
