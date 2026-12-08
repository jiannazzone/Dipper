# Dipper roadmap

Each stage has a [milestone](https://github.com/jiannazzone/Dipper/milestones) with its issues.

Target: the 2.8" NanoVNA-H (STM32F072: 128 KB flash, 16 KB RAM, 240 x 320
LCD). Starting point: NanoVNA-D `master` (1.2.52, commit 794c04b), which builds
for the H at 93.6 KB of the 96 KB code area.

## 1. Strip to an S11 analyzer core

Keep: sweep engine, Si5351 / MS5351 and TLV320 drivers, DSP, calibration math
(OPEN / SHORT / LOAD on port 1), flash settings, SD card (FatFs), USB serial so
NanoVNA-Saver and NanoVNA-App still connect.

Drop: the F303 / H4 target, NanoVNA-D's landscape UI (`ui.c` menus, keypads,
`plot.c` traces, markers), Smith / polar charts, S21 and THROUGH / ISOLN
calibration, TDR, the measurement modules (LC match, cable, filter), the
screenshot and file browser, the remote desktop, the serial console on the
header pins.

Done when it builds, sweeps over USB, and reports how much flash and RAM is
free.

**Status: built, not yet tested on hardware ([#1](https://github.com/jiannazzone/Dipper/issues/1)).** Follow-ups: [#2](https://github.com/jiannazzone/Dipper/issues/2), [#3](https://github.com/jiannazzone/Dipper/issues/3), [#4](https://github.com/jiannazzone/Dipper/issues/4), [#5](https://github.com/jiannazzone/Dipper/issues/5), [#6](https://github.com/jiannazzone/Dipper/issues/6).

|                      | NanoVNA-D 1.2.52 | Stage 1 |
| -------------------- | ---------------: | ------: |
| Code area            |            96 KB |  106 KB |
| Firmware image       |          94056 B | 44524 B |
| Free code flash      |           4.1 KB | 62.5 KB |
| Free RAM (`.heap`)   |            224 B |  5300 B |
| Calibration slots    |        5 x 6 KB |  5 x 4 KB |

`arm-none-eabi-size` reports 93618 / 436 / 16136 before and 44138 / 384 /
16192 after (text / data / bss); its bss includes ChibiOS's `.heap`, which
takes whatever RAM is left, so free RAM is the `.heap` size.

Notes for stage 2:

- The shell still answers `version` with 1.2.52 and sends S21 as zeros
  (`scan` mask bit 2, `data 1`), so NanoVNA-Saver and NanoVNA-App keep their
  usual sweep commands.
- Each sweep point still spends port 2's measure time (`__SWEEP_CH1_DWELL__`
  in `nanovna.h`). NanoVNA-D never swept one channel alone because of
  glitches around 400-500 MHz. Turning it off halves sweep time; try it on
  hardware ([#2](https://github.com/jiannazzone/Dipper/issues/2)).
- Settings saved by NanoVNA-D are ignored (new magic values): touch
  calibration and the generator chip (`generator` command) must be set again.
- `ui.c` is the input layer (jog, touch, touch calibration, DFU) plus a
  placeholder screen; the sweep thread sets `REDRAW_*` flags and calls
  `ui_draw()` after each cycle.

## 2. Bring over the portrait engine from DipStick-H

From [NanoVNA-DipStick-H](https://github.com/jiannazzone/NanoVNA-DipStick-H):

- `dt_gfx.c`: the display list drawn in strips (fits in 16 KB RAM) with
  anti-aliased text, scaled to 240 x 320 ([#7](https://github.com/jiannazzone/Dipper/issues/7)).
- `dt_fonts.c` and `tools/dtfont.py`: Atkinson Hyperlegible (OFL) ([#8](https://github.com/jiannazzone/Dipper/issues/8)).
- The jog and touch input layer, including hold-to-repeat ([#9](https://github.com/jiannazzone/Dipper/issues/9)).
- Calibration slots: a compact one per band in flash, no SD card needed
  (`cal_store.c`, [#10](https://github.com/jiannazzone/Dipper/issues/10)).
- The H fixes: screen the right way up, the generator chip setting, no DFU
  entry from firmware (it hangs the H; use the jog at power-on) ([#11](https://github.com/jiannazzone/Dipper/issues/11)).
- The PC simulator (`tools/sim`), so screens can be checked without the device
  ([#12](https://github.com/jiannazzone/Dipper/issues/12)).

## 3. The analyzer

Screens, interaction rules and open questions: [doc/ui-plan.md](doc/ui-plan.md).

- **Main screen:** SWR curve across the band, with the dip marked; SWR,
  frequency, R + jX, 2:1 bandwidth and return loss in large type. Jog moves a
  marker; tap the curve to put it there ([#13](https://github.com/jiannazzone/Dipper/issues/13)).
- **Band picker:** big tiles. Group first (HF, VHF, UHF, Other), then the
  band. Ham bands 160m to 23cm, plus CB, Marine, MURS, GMRS / FRS, Airband,
  LoRa ([#14](https://github.com/jiannazzone/Dipper/issues/14)).
- **Custom range:** start / stop, for anything not in the list ([#15](https://github.com/jiannazzone/Dipper/issues/15)).
- **Calibration wizard:** arrow at PORT 1, then OPEN, SHORT, LOAD, with
  wrong-part detection. Saved per band in flash ([#16](https://github.com/jiannazzone/Dipper/issues/16)).
- **All-HF scan:** best SWR and frequency in each band, for multiband antennas
  ([#17](https://github.com/jiannazzone/Dipper/issues/17)).
- **Settings:** theme, touch calibration, generator chip, 50 / 75 Ω ([#18](https://github.com/jiannazzone/Dipper/issues/18)).
- **First boot:** with no saved Dipper config (fresh install, or config
  reset), go straight to touch calibration. A jog press skips it and keeps
  the default. Check the result with a "tap here" target, redo it if the tap
  lands far off, and save the config as soon as it is done so it only runs
  once. Offer the generator chip choice on the same pass, with "not sure:
  keep the default" ([#20](https://github.com/jiannazzone/Dipper/issues/20)).
- Powers up into the menu, the root of every screen; the band picker highlights the band on show (since power-on the last used, at power-up the last calibrated) ([#19](https://github.com/jiannazzone/Dipper/issues/19)).
- **Tune mode:** one frequency, live ([#28](https://github.com/jiannazzone/Dipper/issues/28)).
- **Help pages:** a short page per screen from the title bar's ? ([#29](https://github.com/jiannazzone/Dipper/issues/29)).

## 4. Release

- Web flasher on GitHub Pages, like DipStick-H's ([#21](https://github.com/jiannazzone/Dipper/issues/21)).
- Screenshots from the simulator, a short manual ([#22](https://github.com/jiannazzone/Dipper/issues/22)): [doc/manual.md](doc/manual.md).
- How Dipper reports its version ([#23](https://github.com/jiannazzone/Dipper/issues/23)):
  `DIPPER_VERSION` and the commit on About and in `info`; `version` keeps
  NanoVNA-D's 1.2.52 for NanoVNA-Saver; releases tagged `vMAJOR.MINOR.PATCH`
  (README, Versions).
