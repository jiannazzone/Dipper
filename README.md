# Dipper

**An antenna analyzer firmware for the 2.8" NanoVNA-H.** Turn it on, plug in
your antenna, read the SWR.

Dipper turns the NanoVNA-H into a single-purpose SWR analyzer, the kind you
hand to someone at Field Day: portrait with the ports on top, big buttons,
a clear SWR curve, and nothing else to get lost in. No Smith charts, no
S21, no TDR, no menus nine levels deep.

<p>
<img src="doc/screens/menu.png" width="180" alt="Menu">
<img src="doc/screens/swr-20m.png" width="180" alt="SWR on 20 m">
<img src="doc/screens/cal-open.png" width="180" alt="Calibrating">
<img src="doc/screens/scan.png" width="180" alt="All-HF scan">
</p>

> **Status: alpha.** Works on the H; being tried by a few testers. Read the
> **[manual](doc/manual.md)**, and report problems with the version and build
> from Settings → About. See [ROADMAP.md](ROADMAP.md) for the plan.

## The idea

- **Power on to a short menu:** Band, All-HF scan, Tune, Calibrate, Settings, Help. The
  band on show is highlighted when you pick a band: since power-on, the one
  you used last; at power-up, the one calibrated last.
- **One main screen:** the SWR curve across the band, the dip marked, and the
  numbers that matter in large type: SWR, frequency, R + jX, 2:1 bandwidth.
- **Pick a band with big tiles:** HF, VHF, UHF, then the band.
- **Calibrate with a wizard:** an arrow points at the port, then OPEN, SHORT,
  LOAD. Or every band at once: OPEN on all of them, then SHORT, then LOAD.
- **Multiband antennas:** one scan across every HF band.

## Install

Open **<https://jiannazzone.github.io/Dipper/>** in Chrome, Edge or Opera on a
computer and follow the steps: put the H in update mode (hold the jog in while
switching it on: the screen stays white), connect it with USB, save a backup of
what is on it, then flash. The page always has the firmware built from `main`,
and checks it before writing. On Windows the bootloader may need the WinUSB
driver ([Zadig](https://zadig.akeo.ie/)). Flashing with "Erase settings and
calibrations" on starts Dipper fresh, with first boot (touch calibration, the
generator check, an offer to calibrate every band); off, it keeps them.

Then see the **[manual](doc/manual.md)**: first boot, bands, calibrating,
the SWR screen, Tune, the all-HF scan, settings, and USB.

The page's source is [`flasher/`](flasher) (WebUSB DFU, from DipStick-H's);
CI builds the firmware and publishes both on GitHub Pages.

## Versions

Settings → About shows Dipper's version and the build: the commit it was built
from, as on the web flasher page (`-dirty` for a build with uncommitted
changes). Give both when reporting a problem. Over USB, `info` shows the same.

Dipper is numbered MAJOR.MINOR.PATCH, with `-alpha.N` for test releases and
`-dev` between releases. Each release is tagged `v` plus its number (such as
`v0.1.0-alpha.1`) and has a [GitHub release](https://github.com/jiannazzone/Dipper/releases)
with its firmware; the web flasher always has the latest build from `main`. The number is `DIPPER_VERSION` in
`nanovna.h`; the build comes from git at `make` time.

The `version` command answers `1.2.52`, the NanoVNA-D core Dipper is built on,
not Dipper's own number: NanoVNA-Saver picks its sweep commands from it (it
needs 0.7.1 or later to sweep with `scan` and a mask), and NanoVNA-App keeps it
as it is.

## Credits

Dipper is built on [NanoVNA-D](https://github.com/DiSlord/NanoVNA-D) by
DiSlord, which is based on the original
[NanoVNA](https://github.com/ttrftech/NanoVNA) by edy555. The portrait
interface draws on [DipStick](https://github.com/HamRadioDude/NanoVNA-DipStick)
by HamRadioDude (Dude Tested) and its
[2.8" NanoVNA-H port](https://github.com/jiannazzone/NanoVNA-DipStick-H).
NanoVNA-D's own README is in [doc/README-NanoVNA-D.md](doc/README-NanoVNA-D.md).
The screens use the Atkinson Hyperlegible typeface by the Braille Institute
(SIL Open Font License), converted to bitmaps: see
[gfx/FONTS-LICENSE.md](gfx/FONTS-LICENSE.md).

Licensed under the GNU GPL v3 or later, like NanoVNA-D ([LICENSE](LICENSE)).

## Building

```
make            # build/Dipper-H.bin
make flash      # with the H in DFU mode (hold the jog in at power-on)
```

Needs `arm-none-eabi-gcc` and `dfu-util`.

Every push to `main` and every pull request is built by
[GitHub Actions](.github/workflows/build.yml) with the Arm GNU Toolchain
15.2.rel1. The build fails on compiler warnings in Dipper's own code (warnings
from the vendored ChibiOS are allowed), the job summary shows flash and RAM
use, and the firmware (`Dipper-H.bin`, `.hex`, `.elf`) is attached to the run.
Run the same check locally after a build:

```
make 2>&1 | tee build.log && tools/ci-check.sh build.log
```

`make test` builds and runs the host tests (calibration slots in flash)
with the computer's own C compiler; CI runs them too.

`make sim` draws Dipper's screens on the computer, through the same drawing
code as the H, for a set of simulated sweeps and jog / touch events, and
saves them as `build/sim/*.png` (CI attaches them to each run). It fails if a
screen's display list overflows, two texts overlap, a text has a character
its font lacks, or a band group has more than the 10 bands the picker shows.
`tools/sim/doc-screens.sh` then copies the frames the manual uses into
`doc/screens`; run it after changing a screen they show.
