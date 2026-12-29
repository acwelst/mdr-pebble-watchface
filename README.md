# MacroData Refinement

A Lumon terminal watchface for Pebble Time 2 (emery) and Pebble Round 2
(gabbro), inspired by the Macrodata Refinement interface in Severance.
Dark variant first.

| Pebble Time 2 (emery) | Pebble Round 2 (gabbro) |
| --- | --- |
| ![MacroData Refinement on Pebble Time 2](screenshot.png) | ![MacroData Refinement on Pebble Round 2](screenshot-round.png) |

## Design

- Top bar: location from the phone (left), Lumon logo (right).
- A 6x4 grid of random digits. A few digits change every minute, so the
  numbers drift throughout the day.
- The time is in the grid: four large 24h digits bottom right, no colon.
  The digits immediately around the time are drawn larger, like the
  cursor-hover swell in the show.
- Bottom boxes like the refinement bins: DATE / STEP / WTHR / BATT.
- On Round 2 the time sits in the centre with grid digits around it,
  the logo and location are centred at the top, and the four stats sit
  in a div across the bottom.
- On wake (backlight on) the digits wobble/float for about a second and
  the time digits grow into place.
- Tap/shake reshuffles all the grid digits. The time is untouched.

Location and temperature come from the Pebble app's weather plugin via
PebbleKit JS (`src/pkjs/index.js`), using the first weather location in
the Pebble app. No weather API key or internet access is needed. Steps
come from the watch health service.

## Building and running

```sh
pebble build
pebble install --emulator emery   # or gabbro for Round 2
pebble install --cloudpebble   # real watch, after pebble login
```

## Project layout

```
src/c/lumon.c      Watchface UI, grid, animation, events
src/pkjs/index.js  Phone side: location + temperature from weather plugin
package.json       Display name, emery/gabbro targets, message keys, permissions
resources/fonts/   Noto Sans Medium, subset to digits, for the time
wscript            Build rules
```

## Documentation

Full SDK docs, tutorials, and API reference: <https://developer.repebble.com>
