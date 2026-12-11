# Dipper manual

Dipper is an SWR analyzer firmware for the 2.8" NanoVNA-H. Hold it with the
ports on top. Your antenna goes on **PORT 1, the right-hand port**. PORT 2 is
not used.

You can work Dipper by touch or with the jog switch:

| Jog | Does |
|---|---|
| Up / down | Moves through a list, the marker, or Tune's frequency |
| Push | Picks the row; on the SWR screen, puts the marker back on the dip |
| Hold | Goes back, from anywhere |

A **?** on a title bar opens a short help page for that screen. Menu → Help
has all of them.

Screenshots come from Dipper's PC simulator, so the readings in them are made up.

- [Install](#install)
- [First boot](#first-boot)
- [The menu](#the-menu)
- [Picking a band](#picking-a-band)
- [Reading the SWR screen](#reading-the-swr-screen)
- [Calibrating](#calibrating)
- [Tune](#tune)
- [All-HF scan](#all-hf-scan)
- [Settings](#settings)
- [Over USB: NanoVNA-Saver and NanoVNA-App](#over-usb-nanovna-saver-and-nanovna-app)
- [Reporting a problem](#reporting-a-problem)
- [Going back to other firmware](#going-back-to-other-firmware)

## Install

1. Open **<https://jiannazzone.github.io/Dipper/>** in Chrome, Edge or Opera
   on a computer.
2. Put the H in update mode: switch it off, hold the jog switch in, and switch
   it on. The screen stays white.
3. Connect it with USB, then click Connect.
4. Save a backup. It holds the firmware, settings and calibrations that are on
   the H now.
5. Flash. Leave "Erase settings and calibrations" on if the H has other
   firmware on it now.
6. Switch the H off. Wait about 5 seconds, then switch it on. If you switch it
   straight back on, it may not start.

On Windows, if Connect lists nothing, install the WinUSB driver for "STM32
BOOTLOADER" with [Zadig](https://zadig.akeo.ie/). Do this with the H in update mode.

## First boot

Dipper takes you through three steps, once.

<p>
<img src="screens/first-boot-welcome.png" width="200" alt="Welcome">
<img src="screens/first-boot-chip-check.png" width="200" alt="Generator check">
<img src="screens/first-boot-calibrate.png" width="200" alt="Calibrate offer">
</p>

1. **Touch screen.** Tap two targets, then a third to check. If the touch
   screen already works, push the jog to skip.
2. **Generator chip.** NanoVNA-H boards are built with one of three oscillator
   chips. If you don't know which yours has, tap **CHECK FOR ME**. Dipper
   sweeps 50–900 MHz with each chip's settings and counts the dropouts, then
   picks the most demanding settings that run cleanly. To use those settings,
   tap **USE …**.
3. **Calibrate.** Readings are only right once a band is calibrated.
   **CALIBRATE ALL** does every band in one pass: you fit OPEN, SHORT and LOAD
   once each. It takes a few minutes. **LATER** skips it, and Menu → Calibrate
   does it any time.

## The menu

<img src="screens/menu.png" width="200" align="right" alt="Menu">

Dipper starts here, and the menu is home. Hold the jog on any other screen to
come back to it. The battery is at the top right, as on the SWR screen.

- **Band:** pick a band and see its SWR.
- **All-HF scan:** the best SWR on every HF band, in one list.
- **Tune:** one frequency, measured live.
- **Calibrate:** every band, a group of bands, or one band.
- **Settings:** theme, impedance, SWR screen, generator chip, jog direction,
  screen orientation, touch calibration, About.
- **Help:** every help page.

<br clear="right">

## Picking a band

<p>
<img src="screens/band-groups.png" width="200" alt="Band groups">
<img src="screens/band-hf.png" width="200" alt="HF bands">
</p>

Pick a group (HF, VHF, UHF, Other), then a band. Dipper has 24 bands: the
amateur bands from 160 m to 23 cm, plus CB, MURS, marine VHF, airband,
GMRS/FRS and LoRa. **cal** on a tile means that band has its own calibration.

## Reading the SWR screen

<p>
<img src="screens/swr-20m.png" width="200" alt="SWR screen">
<img src="screens/swr-marker.png" width="200" alt="Marker moved">
<img src="screens/swr-no-cal.png" width="200" alt="No calibration">
<img src="screens/swr-compact.png" width="200" alt="Compact SWR screen">
</p>

- **The big number** is the SWR at the dip, the point of best match. Above it
  is the dip's frequency (SWR @ 14.119 MHz), with DIP or MARKER at the right.
- **The word** grades it: GOOD up to 1.5, OK up to 2, HIGH up to 3, then VERY HIGH.
- **R + jX** is the impedance at that point. **2:1 width** is how much of the
  band around the dip is under 2:1 ("over" when it runs past the edge of the
  sweep). **Return loss** is
  the same match, in dB.
- **The line under them** says where the dip is: in the band, how far from its
  centre, or below or above it. If it's below the band, the antenna is too long.
  If it's above, it's too short.
- **The chart** is SWR across the band, from 1 at the bottom to 3 at the top:
  anything over 3 runs along the top (3+). The shaded part is the band itself,
  the dashed line is 2:1, and the dotted lines are 1.5, 2.5 and round
  frequencies.
- **The marker.** Jog or tap the chart to move it, and the numbers follow it
  (MARKER at the top right). Push to put it back on the dip.
- **Compact** (Settings → SWR screen) drops R + jX, 2:1 width, return loss and
  the dip line, for a chart twice as tall. When the dip is out of the band or
  the sweep, a note in the chart's corner on its side says by how much.
- **The top bar** shows the band, its range, and the battery. It also shows
  the calibration:

  | Label | Means |
  |---|---|
  | CAL OK | Calibrated for this band |
  | CAL ~ | Using a calibration over a wider range |
  | NO CAL | Not calibrated: the readings are rough |

- **BAND** picks another band. **CAL** calibrates this band. **‹ MENU** goes
  to the menu.

## Calibrating

Calibration measures three known parts and takes out the H's own errors (and,
if you calibrate at the end of it, a cable's). Each band keeps its own, and it
loads whenever you pick that band. Use the OPEN, SHORT and LOAD parts that came
with the H.

<p>
<img src="screens/cal-hub.png" width="200" alt="Calibrate">
<img src="screens/cal-open.png" width="200" alt="OPEN on PORT 1">
<img src="screens/cal-done.png" width="200" alt="Calibrated">
</p>

**Menu → Calibrate** shows how many bands in each group are calibrated:

- **Every band**, or one group (HF, VHF, UHF, Other), in one pass. Fit OPEN,
  measure. Dipper sweeps every band with it. Then SHORT, then LOAD. That's
  three swaps in all.
- **One band…**: pick the band, then OPEN, SHORT and LOAD.

**CAL** on the SWR screen calibrates that band only.

<p>
<img src="screens/cal-every-band.png" width="200" alt="Every band">
<img src="screens/cal-wrong-part.png" width="200" alt="Wrong part">
</p>

- **The arrow** points at PORT 1. Screw the part on there, then MEASURE.
- **Wrong part?** If what's on PORT 1 doesn't look like the part asked for,
  Dipper says so. Check it and **TRY AGAIN**. **USE IT ANYWAY** is for a
  measurement you trust.
- **To stop**, hold the jog. Each band keeps its old calibration. If a pass
  has to write over some bands' old calibrations, it warns you first that
  stopping part-way loses them.

**Tip:** to read the antenna rather than the feedline, calibrate at the far
end of the coax: screw the parts onto the cable's end, not onto PORT 1.

## Tune

<img src="screens/tune.png" width="200" align="right" alt="Tune">

Tune measures one frequency over and over. Use it while you adjust a tuner, a
whip or a matching network.

- Pick a band. Tune finds the band's dip and starts there.
- **Jog** or **− / +** changes the frequency. **Push** or **STEP** cycles
  between 1, 10 and 100 kHz steps.
- **The meter** shows SWR from 1 to 3+. Its tick, and the "best" line, mark
  the best SWR since Tune opened.
- **Series L or C** tells you what the antenna's reactance looks like: an
  inductor (too long) or a capacitor (too short).

Hold the jog or tap ‹ to go back to the band list.

<br clear="right">

## All-HF scan

<p>
<img src="screens/scan.png" width="200" alt="All-HF scan">
<img src="screens/scan-prompt.png" width="200" alt="Uncalibrated bands">
</p>

The best SWR on each HF band, 160 m to 10 m, for a multiband antenna. Each
band is swept with its own calibration. Tap a band, or jog to it and push, to
open it on the SWR screen.

If some HF bands aren't calibrated, Dipper asks first. **CALIBRATE** does
every HF band in one pass, then scans. **SCAN ANYWAY** scans now, and those
bands read roughly. **CAL HF BANDS**, under the results, does the same pass
later.

## Settings

<p>
<img src="screens/settings.png" width="200" alt="Settings">
<img src="screens/theme-daylight.png" width="200" alt="Daylight theme">
<img src="screens/theme-night-red.png" width="200" alt="Night red theme">
</p>

Tap a row, or push the jog on it, to change or open it. Changes save at once.

- **Theme:** Dark, Daylight (for sunlight), or Night red (keeps your night
  vision).
- **Impedance:** 50 Ω or 75 Ω, the reference for SWR and return loss. Use 75 Ω
  for 75 Ω coax and antennas.
- **SWR screen:** Full, or Compact: the SWR screen without the details, for a
  taller chart.
- **Generator chip:** the oscillator chip's settings. **CHECK FOR ME** finds
  them, as at first boot.
- **Jog direction:** which way up moves through lists and the marker.
- **Screen:** Normal, or Flipped for an H whose screen is fitted upside down.
  Flipped turns the picture over and swaps the jog and touch to match; the
  touch calibration still holds.
- **Touch calibration:** the two targets again.
- **About:** Dipper's version and build, and the credits.

## Over USB: NanoVNA-Saver and NanoVNA-App

Dipper keeps NanoVNA-D's USB shell, so
[NanoVNA-Saver](https://github.com/NanoVNA-Saver/nanovna-saver) and
NanoVNA-App can still sweep it. Only S11 is measured:

- S11 (PORT 1) works as before.
- S21 always reads as zero, so plots of S21 are flat. Dipper doesn't measure
  PORT 2.
- `version` answers `1.2.52`, the NanoVNA-D version Dipper is built on.
  Saver needs that number to pick how it sweeps. `info` shows Dipper's
  version and build.
- The shell commands are: `scan`, `scan_bin`, `data`, `frequencies`, `freq`,
  `sweep`, `power`, `offset`, `bandwidth`, `time`, `sd_list`, `sd_read`,
  `sd_delete`, `saveconfig`, `clearconfig`, `dump`, `touchcal`, `touchtest`,
  `pause`, `resume`, `cal`, `save`, `recall`, `edelay`, `vbat`, `tcxo`,
  `generator`, `reset`, `smooth`, `config`, `vbat_offset`, `threshold`,
  `help`, `info`, `version`, `si`. NanoVNA-D's commands for traces, markers,
  TDR and screen captures are gone.

Known problem: now and then the H stops answering over USB
([#36](https://github.com/jiannazzone/Dipper/issues/36)). Switch it off, wait
5 seconds, and switch it on.

## Reporting a problem

Open an issue at <https://github.com/jiannazzone/Dipper/issues>. Say what you
did, what you expected and what happened, and give the version and build from
**Settings → About** (for example "0.1.0-alpha.1, build 1a2b3c4"). A photo of the
screen helps.

## Going back to other firmware

Flash your backup from the web flasher page: put the H in update mode, open
"Use a .bin file instead", and pick the backup. That puts back the firmware,
settings and calibrations as they were. You can also flash any NanoVNA-H
firmware, such as [NanoVNA-D's](https://github.com/DiSlord/NanoVNA-D/releases).
For other firmware, leave "Erase settings and calibrations" on.
