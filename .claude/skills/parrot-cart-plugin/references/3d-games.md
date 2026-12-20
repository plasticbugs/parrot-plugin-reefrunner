# 3D games

What the kit has for a game that draws a whole 3D picture on the cart,
and what building one taught. The example is Polygon Prix, a racing game
with flat-shaded cars, a road with hills, four views and a field of 12
cars, at 30 pictures a second in Graphics II with no Super Game Module.
Every number here was measured on it or on the kit's benches.

## The parts

| Library | What it does |
|---|---|
| `lib/fix3d` | fixed-point 3D: sines, `atan2`, a camera with heading and pitch and no roll, points into the camera's space, polygons cut at the near plane, then onto the screen in 1/16 pixel |
| `lib/poly` | fills convex polygons into a canvas, a byte a pixel, 256 by 192, in the painter's order (far to near) |
| `lib/g2buf` | turns the canvas into Graphics II tiles, writes only the bytes that changed, into the name table the TV isn't showing, and switches tables in a vertical blank |

No floats anywhere, so a picture is the same on the cart, in the
simulator and in a test on your computer. The plugin keeps two canvases
(96 KB) and a `g2buf_t` (22 KB), all in SRAM. Polygon Prix is about
110 KB of code and data and leaves 163 KB of SRAM free.

Each list (one TV frame), the loop:

1. Steps the game at 60 Hz.
2. Gives `g2buf_vblank()` the vertical blank, where a finished picture
   is switched in.
3. When `g2buf_idle()` and the next picture is due, draws it into the
   free canvas and hands it to `g2buf_picture(g, canvas, last_canvas)`.
4. Gives the rest of the list to `g2buf_active()`.

## The budget is the changed bytes

Measure before you design. The fill is cheap and the bytes are not.

| | A paper estimate before the build | Measured (armcount, 150 MHz) |
|---|---|---|
| fill | 9 to 11 ms a picture | 1.7 ms for a racing scene of 167 polygons, about 1 cycle a pixel in big polygons and 1,180 cycles a small one. In Polygon Prix about 3 ms a picture |
| changed VRAM bytes | about 450 a picture | 1,330 in the bench's scene. In Polygon Prix 820 to 1,160 on average by view, and 1,640 to 2,450 in the worst picture |

The whole of Polygon Prix, drawing included, averages 5.3 to 5.9 ms of
a list's 16.8. What limits it is the bytes.

A list carries about 2,300 bytes, about 600 of them in the vertical
blank. At 30 pictures a second a picture gets two lists. Each run of
changed bytes costs a 4-byte header and 106 Z80 cycles, about a third of
the upload time, so scattered changes cost more than their count says.
When a third of the screen runs out of its 256 tiles, `g2buf` gives a
cell the nearest look it has (`g2buf_order()` says which rows get tiles
first: the score line, then the near rows, so the horizon runs short
first).

So the first thing to build is a bench: the game's real frame function,
driven by an autopilot, under `tools/armcount` (`docs/testing.md`,
"Polygons on the cart", and "A 3D game's bench" below it). Print the
pictures, the slips (pictures shown late), the bytes, the worst
picture's bytes and the list times. A host build that prints the same
counts every few seconds is quicker for tuning, and armcount then
confirms the times.

## A steady 30 pictures a second

A picture written in one list would come a frame early, then the next
looks late: pictures 1, 3 and 2 frames apart judder. Set `g.hold` until
the picture is due and `g2buf` keeps it, written, until then:

```c
g2.hold = (int32_t)(frame - drawn_at) < 2;     // shown 2 lists after it was drawn
if (g2.state == G2_FLIP && g2buf_vblank(&g2, list, &n, &cost, VB_LIMIT)) shown();
if (g2buf_idle(&g2) && (int32_t)(frame - next_pic) >= 0) {
    draw(canvas[cur]);
    g2buf_picture(&g2, canvas[cur], canvas[cur ^ 1]);
    cur ^= 1;
    next_pic = frame + 2;
    drawn_at = frame;
    g2.hold = true;
}
if (g2buf_vblank(&g2, list, &n, &cost, VB_LIMIT)) shown();
// ... the PSG bytes, then g2buf_active(&g2, list, &n, &cost, LIST_LIMIT)
```

A picture is never torn or half drawn, since the switch is one write to
register 2. From a press to the picture is 3 frames, about 54 ms to the
top of the picture and 77 ms on average. Showing a picture one frame
after it was drawn instead gave many more late pictures.

## A camera that doesn't make people sick

Some players get motion sick from a camera that rolls, tilts or shakes.
Polygon Prix's camera:

- never rolls (`lib/fix3d` has no roll), and each view has a fixed pitch,
  so the horizon is on the same row whatever the car does, even on hills
- puts that row on the 8-pixel grid, so the sky and the far hills above
  it barely change from picture to picture and cost almost no bytes
- turns after the car a part of the gap a step (1/3 in the cockpit to 1/9
  far above), at most 3 degrees a step, and follows the road's height at
  1/6 a step
- has no shake on bumps or hits

## Far things cheap or not at all

What's far is small on the screen but changes in every picture. Polygon
Prix draws:

- the road in 4 m strips, the strips farther apart away from the
  camera, to 420 m
- scenery beside the road to 150 m, the small parts of it only within 48 m
- the nearest 4 cars in full to 110 m (the nearest 2 in the two high
  views), the others as three boxes, and none past 240 m

With 12 cars in the far view, leaving every car out saved about 60 bytes
a picture of 1,260. In the high view, drawing every car as boxes saved
40 of 1,195 over 4 cars in full, so the two high views draw 2 in full.

## Steering: the spinner, an analog stick, the stick's push

`parrotcart_frames(mygame SPINNER)` counts the Super Action Controller's
wheel, the Driving Module and the Roller Controller (`docs/hardware.md`,
"Spinners", for the Z80 cycles a list has to leave them).
`cvcart_features(mygame PADS ANALOG)` gives a USB pad's triggers' travel
(`docs/features.md`). How Polygon Prix reads them:

- A spinner moves a wheel position, 2,600 of 32,767 a step. After half
  a second with no steps it drifts back to the middle by 1/48 a frame.
- An analog stick has a dead zone of 2,500, then a curve that is gentle
  near the middle: `v * (|v| + 32767) / 65534`.
- The stick's push ramps the steering in, more slowly at speed, and lets
  it back faster than it went in.
- The triggers are the throttle and brake when they move, and otherwise
  the fire buttons. The Driving Module's pedal is the left fire button.

## Handling that grips

The first build had a slide model with honest grip, and the scripted
average driver below slid wide in most turns. What made it grip like an
arcade racer:

- More grip than real: 38 m/s/s of sideways pull on the road (it was
  26), 15 and 17 on sand and grass so leaving the road still costs.
- Steering that asks for a sideways pull, not an angle: full lock asks
  for 31 m/s/s at any speed, so the wheel is as strong at 250 km/h as at
  100 (with a cap on the angle at low speed).
- A cornering help: while the steering is held into a bend, the car
  turns by up to 45% of the road's curve on top. Only on the road, and
  not while spinning.

A scripted driver (`test/handling.c` in the game: aims at the middle of
the road a little ahead, reacts 0.1 s late, throttle flat but for a lift
before the slow turns) went from 938 frames off the road, 2,899 sliding
and 10 hits in two laps to none of each, with the stick's push, an
analog stick and a wheel in steps. Flat out with no lift it still leaves
the road, so the slow turns still matter. A test like this turns "feels
better" into numbers you can keep.

## An engine on the SN76489

The chip's lowest tone is about 109 Hz, too high for an engine. Its
noise channel has a periodic mode that, clocked by tone 3 (noise control
byte `$E3`), gives a pulse at a fifteenth of tone 3's pitch. Polygon
Prix keeps tone 3 silent and sets its pitch to 15 times the rumble's:
measured in MAME, 34 Hz at idle, 52 Hz in the middle of the revs and
72 Hz at the top. A narrow pulse is mostly harmonics: in MAME's
recording the band from 100 to 500 Hz is as loud as the band below
100 Hz, so a small speaker still has something to play.

- Tone 1 is a soft whine above it, 140 to 300 Hz on the revs, at
  attenuation 7 (6 at the top). The first build had only the whine, and
  louder.
- The skid and the knocks switch the noise to white (`$E4`) and back.
  Writing the noise control byte restarts the noise, so write it only
  when the kind changes.
- Tone 2 is the nearest rival's engine, and the jingles when they play.
- Loudness (`tools/loudness.sh`): the game with the rumble at full
  volume measured -22.7 dBFS, inside the cartridges' -20.5 to -23.9.
  With the rumble a step quieter it was -23.9, at the edge.

## Rivals that stay in the race

With the car gripping, an average driver beat the first build's five
rivals by 592 m. With faster rivals and a light rubber band, a poor
driver finished last and passed no one. Polygon Prix's rivals now:

- run on the racing line at a pace from the road's curves and braking,
  each a little slower than the one before (99% down to 79%)
- are rubber-banded by the real gap on the track: more than 20 m ahead
  of the player, they ease off, up to 25% at 200 m. More than 20 m
  behind, they push, up to 8%. The band changes only speed, so the
  places shown are always the real ones.
- start with the player at the back of the grid, so there are always cars
  to pass

Five-lap races against 11 rivals (`test/handling.c`): a poor driver
finished 7th, passing 17 times on the way, with the leader 131 m ahead.
An average driver finished 3rd, 45 m behind. A good driver won by 168 m.

## Notices that don't cover the road

Text over the middle of the screen hid the road. Race notices
(checkpoint, lap, best lap, final lap, wrong way) are one line on the
bottom row of cells for 1.5 s, steady, not flashing. The count-in, the
pause and the end of the race stay in the middle, where nothing is
being driven. With the notices and without them, the bytes a picture
were the same to within a byte.
