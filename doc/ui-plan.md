# Dipper UI and UX plan

How Dipper looks and behaves on the 2.8" NanoVNA-H. This is the plan for
stages 2 and 3 of [ROADMAP.md](../ROADMAP.md); the issues it feeds are listed
at the end. Clickable mockups of every screen go with it (linked from the pull request
that added this file).

## Who it is for

Someone handed a NanoVNA-H at Field Day, or a ham checking an antenna on the
roof. They want one number, SWR, and to know whether it is good. They may never
have used a VNA, may be in sunlight or in the dark, and may have one hand on a
ladder.

## Principles

1. **The menu is home.** Dipper boots into the menu, the root of every
   screen, with Band highlighted: a band is three pushes away (Band, its
   group, the band; the band on show is highlighted at each step: the one
   used last since power-on, or at power-up the one calibrated last). Back
   always goes up a level, towards the menu.
2. **One answer first.** The biggest thing on the screen is the SWR, with a
   word that says what it means (GOOD, OK, HIGH, VERY HIGH). Details come
   after.
3. **Every screen works with the jog alone and with touch alone.** The
   resistive touch panel is imprecise and gloves happen; the jog is reliable.
4. **Big targets.** Rows and keys are at least 44 px tall; the title bar's
   back and help buttons are 40 x 32 px, with the jog's hold as the
   alternative.
5. **Say what the reading is, not what to do to the antenna.** Dipper reports
   facts (where the dip is, how wide the 2:1 band is) and leaves the fix to the
   person, who knows what kind of antenna it is (see "Lengthen or shorten",
   below).
6. **Colour is never the only cue.** Quality always has a word; Night red
   uses one colour and still reads.

## The device

- 240 x 320 portrait, ports on top, PORT 1 on the right (the H's LCD is
  mounted the other way from the H4's: [#11](https://github.com/jiannazzone/Dipper/issues/11)).
- Jog switch: up, down, push. Dipper also uses a held push (0.5 s).
- Resistive touch; calibrated on first boot ([#20](https://github.com/jiannazzone/Dipper/issues/20)).
- No backlight control, so themes do the work for sunlight and night.
- 16 KB RAM: the screen is drawn in strips by `dt_gfx` ([#7](https://github.com/jiannazzone/Dipper/issues/7)), so layouts should
  be simple rectangles, text and polylines.

## Interaction model

The same rules on every screen, so nothing has to be learned twice.

| Input | Lists, tiles, keypads | Main screen | Tune |
| --- | --- | --- | --- |
| Jog up / down | Move the highlight (wraps at the ends) | Move the marker (stops at the ends) | Change the frequency |
| Jog push | Choose the highlighted item | Marker back to the dip | Change the step (1, 10, 100 kHz) |
| Jog hold | Back | Back to the menu | Back |
| Tap | Choose | Tap the chart: marker there | − / STEP / + keys |

- Hold is back on every screen; on the menu, the root, it does nothing.
- Sub-screens have a title bar: **‹** goes back, **?** opens help for that
  screen. The main screen has a status bar instead, and **‹ MENU** as its
  third key.
- Soft keys sit along the bottom, at most three. A screen with one main action
  (MEASURE, DONE, USE IT ANYWAY) puts it on the right in the accent colour;
  the main screen's keys (BAND, CAL, ‹ MENU) are all plain.
- Settings has a jog direction setting (some people expect up to mean "lower
  in the list", others "higher frequency").

## Screens

```
first boot ──> touch calibration ──> generator chip ──┐
                                                       v
power on ──────────────────────────────────────────> MENU (the root)
                                                       │
   ┌────────────┬────────────┬───────────┬────────────┼───────────┐
   v            v            v           v            v           v
 Band        All-HF scan    Tune       Calibrate     Settings    Help
groups,      (no cal? ask:  (picks a   every band,   theme,      a page
tiles        SCAN ANYWAY /  band       a group in    chip, jog,  per screen
   │         CALIBRATE =    first)     one pass, or  touch
   │         the HF pass)              One band ->
   │         rows: a band ─┐           picker, wizard
   v         CAL HF BANDS  │
 MAIN SWR SCREEN <─────────┘
           BAND (picker, back returns here)
           CAL  (this band: OPEN SHORT LOAD, saved)
           ‹ MENU, or hold: back to the menu
```

Tune picks a band first, then tunes it; hold or ‹ goes back to the picker, and
from there to the menu.

### Main SWR screen ([#13](https://github.com/jiannazzone/Dipper/issues/13))

- **Status bar:** band name (tap: band picker), its range, calibration state,
  battery icon (four bars, see Decisions).
- **Readout:** "SWR @ the frequency", with DIP or MARKER at the right; SWR at
  the dip, or at the marker once moved, in 48 px; the quality word and its
  threshold.
- **Details:** R + jX, 2:1 width, return loss.
- **Dip line:** where the dip is relative to the band: "Dip in band, 40 kHz
  below centre", "Dip 140 kHz below the band", "Dip is below this sweep".
- **Chart:** SWR across the sweep (band plus 30 % either side), 1 to 3 (3+
  along the top: the low SWRs matter), labelled at the left; the band shaded,
  a dashed 2:1 line, dotted 1.5 and 2.5 lines, the dip dot and the marker
  line. Ticks and dotted lines at round frequencies (1, 2 or 5 x 10^n Hz
  apart), labelled where they fit. Tap to move the marker.
- **Compact** (Settings, SWR screen): no details and no dip line; the chart
  takes their room (158 px tall, not 92). A dip out of the band or the sweep
  goes in the chart's top corner on its side ("‹ Dip 71 kHz below band"), or
  the bottom one if the curve runs through the top.
- **Keys:** BAND, CAL, ‹ MENU (back up to the menu, as is a held jog). A jog
  push puts the marker back on the dip.

Quality words: GOOD up to 1.5, OK up to 2, HIGH up to 3, VERY HIGH above.

States to design for:

- **No calibration for this band:** status bar shows NO CAL in amber, and the
  readout still shows (it is roughly right); CAL is one tap.
- **Calibration interpolated** (the range differs from the calibrated one):
  CAL ~, and help explains.
- **Nothing connected:** SWR over 10 across the sweep. Show "Nothing on PORT
  1?" in place of the details.
- **Flat response** (dummy load, long lossy coax): low SWR everywhere, no dip.
  Say so, rather than calling it GOOD.
- **Dip outside the sweep:** the dip line says so; the 2:1 width reads "over …".

### Band picker ([#14](https://github.com/jiannazzone/Dipper/issues/14)) and custom range ([#15](https://github.com/jiannazzone/Dipper/issues/15))

- Opened from the menu (Band) or the main screen (BAND, or a tap on the band
  name); back returns to whichever opened it.
- Four group tiles (HF, VHF, UHF, Other), then a band tile grid, two columns.
- Each band tile shows its name, range and "cal" when a calibration is saved
  for it.
- Custom range: start and stop in MHz on a keypad, then OK. Limits 0.05 to
  2700 MHz, stop above start.
- Picking a band returns to the main screen, sweeping it, with its
  calibration loaded.

### Calibration wizard ([#16](https://github.com/jiannazzone/Dipper/issues/16))

- Three pills (OPEN, SHORT, LOAD), a drawing of the top edge with PORT 1
  highlighted and the part going onto it, one instruction, one MEASURE key.
- **Wrong part:** after each measurement, check the reading looks like the
  part asked for (open near +1, short near −1, load near 0, allowing for
  connector delay at higher frequencies). If not: "Reads like an OPEN, not a
  SHORT. Check the part on PORT 1." with TRY AGAIN and USE IT ANYWAY.
- **Done:** "20m calibrated", the sweep range and points, "Saved". Each band
  has its own slot in flash; no SD card needed ([#10](https://github.com/jiannazzone/Dipper/issues/10)).
- CAL on the main screen calibrates the band on show, nothing else.

### Calibrate ([#43](https://github.com/jiannazzone/Dipper/issues/43))

From the menu: Every band, HF bands, VHF bands, UHF bands, Other (each with
how many of its bands have their own calibration, "7 of 10"), and One band...
(the band picker, then the wizard for that band; back returns to the picker).

- **A pass** (every band, or a group): OPEN on PORT 1, MEASURE, and Dipper
  sweeps each band in turn ("Measuring 40m, 4 of 10..."); then SHORT; then
  LOAD. Each band's three readings are worked out into its own calibration,
  as the wizard's are. Three swaps for all 23 sweep ranges (33 cm and LoRa 915
  share one).
- **Wrong part:** each band is checked as in the wizard (the SHORT and LOAD
  against that band's own OPEN). A wrong one stops the part at that band:
  "40m reads like an OPEN." TRY AGAIN carries on from that band; USE IT
  ANYWAY keeps it and goes on.
- **Storage:** each band's raw readings wait in a flash slot of their own,
  marked so they never count as a calibration, until its LOAD is in; then its
  error terms replace them and its old calibration goes. A power cut or back
  part-way leaves the old calibrations, except where there were too few free
  slots: then a band waits in its own slot, and the pass says before it
  starts ("Stopping part-way loses 10 bands' old ones."). Rounding the raw
  readings to half floats as well costs at most 0.0005 in SWR for an SWR 1.5
  load (host test).

### Tune ([#28](https://github.com/jiannazzone/Dipper/issues/28))

One frequency, live: for tuners, whips and matching networks. Menu, Tune opens
the band picker ("Tune: pick a band", the band on show highlighted), so Tune
always runs on a real band. It sweeps the band once ("Finding the dip...") and
starts at the dip, the best match, to the nearest kHz: the adjusting happens a
few kHz either side of it. It stays within the band's sweep, so its
calibration holds (CAL OK / CAL ~ / NO CAL as on the main screen), and sweeps
the one frequency 11 times over, averaged.

- **Readout:** the frequency (22 px) and step; SWR (48 px) and its quality
  word; a meter from 1 to 3+ with a tick at the best SWR since Tune opened
  ("best 1.14 at 14.125 MHz"); R + jX, |Z|, series L or C (what the reactance
  looks like), return loss.
- **Jog:** the frequency, by the step, landing on its multiples (from 14.119 at
  100 kHz: up 14.200, down 14.100); up is lower, as on the chart. Push:
  the step, 1, 10, 100 kHz. Hold or ‹: back to the picker (the band's sweep
  back), to tune another band or back out to the menu. Touch: − / STEP / +.

### All-HF scan ([#17](https://github.com/jiannazzone/Dipper/issues/17))

Sweeps each HF band in turn, one row per band: name, a bar, best SWR and its
frequency, coloured and worded by quality. Each band uses its own calibration
(a wide one covering it, if one is saved, as a fallback).

- **Before the scan,** if some HF band has none, it says so ("17m, 12m have no
  calibration", or "9 of 10 HF bands ..." when there are many) and offers
  [SCAN ANYWAY] [CALIBRATE]. CALIBRATE runs the HF-bands pass (Calibrate,
  above) and then scans; back from it returns to the question.
- **Rows** of bands scanned without a calibration say **no cal** in words, in
  place of the bar.
- **After the scan:** [CAL HF BANDS] (the pass, then a new scan) and [SCAN
  AGAIN]. Tap a row, or jog and push, to open that band. While it runs: [STOP].
- Back goes to the menu; the band swept before comes back.

### Menu

The root: Dipper powers up here, and back from the main screen, All-HF scan
and Settings comes here. Rows, in this order: Band, All-HF scan, Tune,
Calibrate, Settings, Help, with Band highlighted at power-up. Its title bar
has the battery icon where other screens have **?**; the menu redraws when
the icon would change, as it does not redraw on a sweep.

### Settings ([#18](https://github.com/jiannazzone/Dipper/issues/18))

Theme, reference impedance (50 / 75 Ω), SWR screen (Full / Compact), generator
chip, jog direction, touch calibration, About. A tap or a jog push changes the row; there are no
sub-pages except touch calibration and About.

### Help ([#29](https://github.com/jiannazzone/Dipper/issues/29))

A few short lines per screen, one fact each (no paragraphs), from the **?** at the right of its title bar
(band picker, calibration, All-HF scan, Settings). Menu, Help lists every
page, so the main screen's (it has a status bar, not a title bar) and the
menu's are there, and the jog reaches them all. Back returns to the screen
the page was opened from. The texts sit in one table in `screens.c`; make
sim fails a page that runs off the screen.

### First boot ([#20](https://github.com/jiannazzone/Dipper/issues/20))

No saved Dipper config: a welcome page (tap anywhere to start, or push the
jog to skip), touch calibration (two corner targets, drawn in portrait like
every other screen), then a check target; a tap more than 20 px off offers to
line it up again. A jog push skips at any point and keeps the screen's
default. Then the generator chip: Si5351, MS5351, SWC5351, or **CHECK FOR
ME** (highlighted), which finds it (Decisions 7). Then an offer to calibrate,
since nothing is yet: "Readings need a calibration to be right", [LATER]
[**CALIBRATE ALL**], the every-band pass (Calibrate); either way, then the
menu. The config is saved after the touch check and after the chip. Settings → Generator chip opens
the same page.

## Visual system

- **Font:** Atkinson Hyperlegible ([#8](https://github.com/jiannazzone/Dipper/issues/8)). Sizes: 48 px SWR, 22 px Tune
  frequency, 16 to 17 px headings and row labels, 13 px details, 11 to 12 px
  notes, 9 px chart labels. Numbers tabular.
- **Themes** ([#18](https://github.com/jiannazzone/Dipper/issues/18)):

  | Token | Dark (default) | Daylight | Night red |
  | --- | --- | --- | --- |
  | Background | `#0B0E12` | `#FFFFFF` | `#000000` |
  | Text | `#F4F6F8` | `#0D1117` | `#FF7A63` |
  | Dim text | `#9AA4AF` | `#4B5563` | `#E85A45` |
  | Accent | `#46C8E8` | `#006E8C` | `#FF7A63` |
  | GOOD | `#5BE39A` | `#0F7A3E` | text colour |
  | OK | `#FFC85C` | `#8A5A00` | text colour |
  | HIGH | `#FF8A7A` | `#B42318` | text colour |

  Text and dim text meet 4.5:1 on their background in every theme. Dipper's
  cyan accent sets it apart from DipStick's black and yellow.
- **Layout:** status or title bar on top (24 / 32 px), soft keys at the
  bottom (44 px), content between; 8 to 10 px margins.

## Lengthen or shorten?

DipStick shows "SHORTEN 0.9%". The arithmetic doesn't need the antenna type:
a resonant element's frequency goes as 1 / length, so moving the dip from
f_dip to f_target takes the length times f_dip / f_target. But the advice is
only right for a full-size resonant element (a plain dipole or quarter-wave
vertical), trimmed evenly. It is wrong or misleading for loaded verticals and
mobile whips (coils), trap and fan dipoles, magnetic loops (tuned by the
capacitor), end-fed half-waves (the transformer moves the dip), beams (the
driven element interacts), and anything matched by a tuner or network. And the
SWR dip is not exactly resonance when R is not 50 Ω.

So Dipper states the fact ("Dip 140 kHz below the band") and leaves what it
means for the antenna to the person. No percentages.

## Not carried over from DipStick-H

Smith and R + jX charts, Cable Check, saved results and compare, star ratings,
the lengthen / shorten percentage, Buy-me-a-coffee QR codes. Dipper's README
promises "no Smith charts, no S21, no TDR, no menus nine levels deep"; any of
these can come back later as a Menu item if people ask.

## Decisions

1. **One band table for everyone.** Ham bands use the widest edges any IARU
   region allocates (40 m 7.0 to 7.3, 80 m 3.5 to 4.0, 2 m 144 to 148, 70 cm
   420 to 450, and so on), so a dip that is in band anywhere reads as in band.
   Most people tune near the centre, and the sweep runs 30 % past each edge
   anyway. Services keep their usual allocation (Marine, Airband, CB, LoRa
   433 / 868 / 915). MURS and GMRS / FRS are US-only and stay in Other; PMR446
   could join them for Europe.
2. **Every band its own calibration** (#43): Calibrate does every band, or a
   group, in one pass. The wide "All HF" calibration (1.5 to 31 MHz) is gone
   from the screens: calibrating the HF bands in one pass takes the same three
   swaps and is exact for each. A wide calibration already saved still serves
   as a fallback (CAL ~) for a range inside it without its own.
   Every calibration lives in flash, no card needed: a slot keeps the error
   terms at 51 points as half floats (660 B), 27 slots in 18 KB (#10). For an
   SWR 1.5 load that reads within 0.0003 of the full 101-point calibration.
3. **Hold is back everywhere,** the main screen included (back to the menu);
   there, push returns the marker to the dip. (Was: push opened the menu and
   hold returned the marker, which made hold mean two things.)
4. **One set of thresholds** for every band: GOOD up to 1.5, OK up to 2, HIGH
   up to 3, VERY HIGH above.
5. **Battery as an icon with four bars,** plus a low warning, not a
   percentage. The firmware reads the cell through a diode on the MCU's VBAT
   pin and adds a fixed 420 mV for the diode, which drifts with temperature
   and current. A Li-ion cell's voltage is flat between about 20 % and 80 %
   and sags under the analyzer's load, so a percentage would look more exact
   than it is. Either costs a few hundred bytes; the icon is the honest one.
   NanoVNA-D drew bars between 3.2 and 4.1 V.
6. **Help is a few lines per screen.**
7. **Generator chip: Dipper checks it.** Almost nobody knows which chip their
   H has (it is under the case and a shield), and the registers don't tell
   them apart. But the three chips' frequency plans ask different things of
   the chip, and a plan the chip can't keep up with drops out over the
   frequencies it can't make, whatever is on PORT 1. So the check sweeps
   50-900 MHz with each plan, reading the reference channel's level, counts
   dropouts (points 12 dB under the plan's upper quartile), and takes the most
   demanding plan that runs cleanly (SWC5351, then MS5351, then Si5351). It
   shows the three level curves with the verdict ("Runs cleanly with
   MS5351"), and USE sets it. It finds which plans the chip runs, not which
   chip it is: many Si5351s run past their rated PLL range, and then run the
   MS5351's plan cleanly too, so past Si5351 it adds "Odd readings when hot
   or cold? Try Si5351." Without a clean plan the list is there.

8. **The menu is the root, and Dipper powers up into it.** Dipper does
   several jobs (one band, a scan, Tune, Settings), so the SWR screen is one
   destination, not a home with everything hanging off it; back from it goes
   up to the menu rather than landing in a sweep. Going back to the band
   swept last is Band, push, push: the picker highlights it at each step
   (at power-up, the band calibrated last: the backup registers are off by
   default).
   Nothing new to remember through a flat coin cell. (Replaces powering up
   into the band menu, #19, which replaced powering up sweeping the last
   band; an "SWR: last band" row at the top of the menu came and went.)

### Still open

- **Generator check thresholds.** The 12 dB dropout rule and "most demanding
  clean plan" come from how the plans differ. First H tried (thought to be an
  Si5351): Si5351 and MS5351 plans 0 dropouts, SWC5351 71: "Runs cleanly
  with MS5351". Check boards with each chip, and whether an Si5351 on the
  MS5351 plan holds lock when hot or cold. The config default (used only
  until first boot asks) is MS5351.

## Issues

| Area | Issue |
| --- | --- |
| Drawing engine, fonts, input layer | [#7](https://github.com/jiannazzone/Dipper/issues/7), [#8](https://github.com/jiannazzone/Dipper/issues/8), [#9](https://github.com/jiannazzone/Dipper/issues/9) |
| Screen orientation, DFU, generator chip | [#11](https://github.com/jiannazzone/Dipper/issues/11) |
| Calibration slots in flash | [#10](https://github.com/jiannazzone/Dipper/issues/10) |
| Main SWR screen | [#13](https://github.com/jiannazzone/Dipper/issues/13) |
| Band picker, custom range | [#14](https://github.com/jiannazzone/Dipper/issues/14), [#15](https://github.com/jiannazzone/Dipper/issues/15) |
| Calibration wizard | [#16](https://github.com/jiannazzone/Dipper/issues/16) |
| All-HF scan | [#17](https://github.com/jiannazzone/Dipper/issues/17) |
| Settings, themes | [#18](https://github.com/jiannazzone/Dipper/issues/18) |
| Power up into the menu | [#19](https://github.com/jiannazzone/Dipper/issues/19) |
| First boot | [#20](https://github.com/jiannazzone/Dipper/issues/20) |
| Tune mode | [#28](https://github.com/jiannazzone/Dipper/issues/28) |
| Help pages | [#29](https://github.com/jiannazzone/Dipper/issues/29) |
