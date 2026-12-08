# Dipper roadmap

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

## 2. Bring over the portrait engine from DipStick-H

From [NanoVNA-DipStick-H](https://github.com/jiannazzone/NanoVNA-DipStick-H):

- `dt_gfx.c`: the display list drawn in strips (fits in 16 KB RAM) with
  anti-aliased text, scaled to 240 x 320.
- `dt_fonts.c` and `tools/dtfont.py`: Atkinson Hyperlegible (OFL).
- The jog and touch input layer, including hold-to-repeat.
- `dt_cal_sd.c`: calibration slots on the SD card, with an index and the last
  one saved in flash.
- The H fixes: screen the right way up, the generator chip setting, no DFU
  entry from firmware (it hangs the H; use the jog at power-on).
- The PC simulator (`tools/sim`), so screens can be checked without the device.

## 3. The analyzer

- **Main screen:** SWR curve across the band, with the dip marked; SWR,
  frequency, R + jX, 2:1 bandwidth and return loss in large type. Jog moves a
  marker; tap the curve to put it there.
- **Band picker:** big tiles. Group first (HF, VHF, UHF, Other), then the
  band. Ham bands 160m to 23cm, plus CB, Marine, MURS, GMRS / FRS, Airband,
  LoRa.
- **Custom range:** start / stop, for anything not in the list.
- **Calibration wizard:** arrow at PORT 1, then OPEN, SHORT, LOAD, with
  wrong-part detection. Saved per range on the SD card.
- **All-HF scan:** best SWR and frequency in each band, for multiband antennas.
- **Settings:** theme, touch calibration, generator chip, 50 / 75 Ω.
- Powers up sweeping the last band used.

## 4. Release

- Web flasher on GitHub Pages, like DipStick-H's.
- Screenshots from the simulator, a short manual.
