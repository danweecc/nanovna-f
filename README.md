# NanoVNA-F HW3.1 and DeepVNA 101 HW3.2 · Alternative firmware

This is open-source alternative firmware for the **NanoVNA-F HW3.1** and **DeepVNA 101 HW3.2** vector network analysers. It uses the 800 × 480 display for one measurement at a time, with touch shortcuts for the settings you change most often.

**HW3.1 is the primary tested board.** DeepVNA 101 users should follow the [HW3.2 installation guide](HW3.2.md). The HW3.1 download is for HW3.1 only. Check your hardware revision and read the [compatibility notes and disclaimer](#disclaimer) before installing.

[Download HW3.1.bin](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.1.bin) · [Download HW3.2.bin](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.2.bin) · [Screenshots](#screenshots) · [New in base14.73](#new-in-base1473) · [Operating manual](MANUAL.md) · [Memory limits](#memory-limits) · [Compared to 1.0.5](#compared-to-105) · [Installation](#installation) · [Restore the original firmware](#restore-the-original-firmware) · [USB tools and marker sets](#usb-tools-and-marker-sets) · [Desktop compatibility](#desktop-software-compatibility) · [HW3.1 findings](#hw31-hardware-findings) · [Build from source](#build-from-source)

## Screenshots

Select any image to see it at full resolution. The first screen is a USB capture of a 50 kHz to 1 GHz sweep on a NanoVNA-F HW3.1 running base14.35. The other screens show the firmware with simulated measurements.

| [SWR Analyzer](MANUAL.md#swr-analyzer) | [Smith chart](MANUAL.md#smith-s11) |
| --- | --- |
| ![501-point antenna sweep captured on HW3.1](docs/images/swr.png) | ![Smith chart with a fixed marker at 14.175 MHz](docs/images/smith.png) |
| **[Transmission](MANUAL.md#transmission-s21)** | **[LCR Meter](MANUAL.md#lcr-meter)** |
| ![Filter response with a marker at the centre of the passband](docs/images/transmission.png) | ![LCR meter showing a 10.0 microhenry inductor](docs/images/lcr.png) |
| **[Signal Generator](MANUAL.md#signal-generator)** | **[Calibration checks](MANUAL.md#checking-the-standards)** |
| ![14 MHz signal generator with output off](docs/images/cw.png) | ![Calibration warning for an unusual load reading](docs/images/cal-warning.png) |

## New in base14.73

You can now create one Port 1 calibration for **10 kHz to 2.7 GHz** and reuse it across sweep ranges. In SWR Analyzer choose **System > Cal > Create Master**. In Smith Chart choose **Cal > Create Master**. The [guided procedure](MANUAL.md#create-and-install-a-master-calibration) checks Open, Short and Load, measures 2,204 frequencies per standard, then verifies and applies `FILE/MASTER.CAL`. A [desktop tool](tools/master_cal.py) is also available.

[Auto Cal](MANUAL.md#auto-cal) offers **Slots** (default), **Master** and **Off**. Master adapts the correction to the new range and point count without overwriting your seven slots. Transmission continues to use two-port slots.

S11 averaging increases with frequency. Above 1.96 GHz the instrument averages eight readings per standard during master calibration, rising to sixteen above 2.52 GHz. Live and USB S11 scans use at most four. Existing master files still work. Run **Create Master** again on the instrument to benefit from the extra averaging.

We tested the full master procedure on HW3.1 and checked the HW3.2 build in ARM emulation. Expect more variation near the top of the range. Verify the result with a known standard before relying on measurements there.

| Calibration sources | Guided master calibration |
| --- | --- |
| ![Calibration menu](docs/images/menu_cal.png) | ![Open prompt for Port 1](docs/images/menu_cal_step.png) |

## New in base14.69

The DeepVNA 101 download is now **HW3.2.bin**. **System > Version** shows **HW3.2** and the USB version retains its `-hw32` suffix. The NanoVNA-F download is **HW3.1.bin**. For either board, rename the matching image to `update.bin` before installation. Measurement and storage behaviour are unchanged.

## New in base14.68

Dark now uses a pure black background for charts and panels. Choose **Style > Theme > Dark**. Light, Slate and Amber keep their existing colours. The separate diagnostic download has been retired.

## New in base14.67

- **Marker movement and chart taps.** Both writable builds wait for 1.5 seconds of chart inactivity before saving preferences. In simulation, 12 consecutive marker moves produced one verified save instead of 12. The last frequency survived restart. Allow a few seconds after your last adjustment before switching off.
- **HW3.2 encoder.** The direction change from base14.66 now applies only to menus. Moving a marker uses the original direction. See the [HW3.2 test guide](HW3.2.md) for checks on the instrument.

[Compare with base14.66](https://github.com/danweecc/nanovna-f/compare/v0.2.0-base14.66...v0.2.0-base14.67)

## New in base14.66

**[Auto Cal](MANUAL.md#auto-cal)** is on by default. When you change the range or point count, the instrument checks all seven saved slots for a calibration suitable for the measurement. It prefers an exact match, then the finest grid covering the full sweep. It never extrapolates. Turn Auto Cal off if you use different cables or fixtures across slots.

| Cal menu | SWR Analyzer with interpolated calibration |
|---|---|
| ![Auto Cal enabled](docs/images/auto-cal.png) | ![CAL 3 INT on the chart](docs/images/auto-cal-chart.png) |

The simulated screens show how to check the selection. **CAL 3 INT** means the instrument interpolated slot 3. **UNCAL** means correction is off.

- **[Calibration checks](MANUAL.md#checking-the-standards)** compare Open, Short and Load with each other during sweep and LCR fixture calibration. Stable but unusual readings get a second check.
- **Load Trace** shows frequency ticks below the plot. Select a point to bring up the cursor.
- **[HW3.2](HW3.2.md)** reverses the encoder direction and updates battery sensing. Both changes still need confirmation on hardware.
- **Utilities and Smith** now use less program space. Smith runs in landscape only. The timed Sweep Generator has been removed. Saved generator sweeps reopen in Signal Generator at the previous start frequency with output off. Measurement sweeps and LCR resonance scans remain available.

[Compare the source with base14.61](https://github.com/danweecc/nanovna-f/compare/v0.2.0-base14.61...v0.2.0-base14.66)

## New in base14.61

These changes cover the [releases since base14.50](https://github.com/danweecc/nanovna-f/compare/v0.2.0-base14.50...v0.2.0-base14.61).

- **Wider sweeps.** Choose **Sweep > Range > Max Range** to try **10 kHz to 2.7 GHz**. The harmonic and gain settings have changed. Recalibrate after upgrading and check known standards. Accuracy above 1.5 GHz remains unverified. The signal generator retains its 270 MHz limit.
- **Guided calibration.** The [calibration guide](MANUAL.md#calibration) checks the connected standard against revised tolerances and automatically applies correction once all required steps are complete.
- **Marker readings on the chart.** Enable **Style > Marker Info** to see up to eight colour-coded readings in the upper right. The trace draws over the table. [See the marker display](MANUAL.md#markers).
- **View saved measurements on the instrument.** Open **Sweep > Load Trace** to browse five files per page. SWR and Smith open S1P files. Transmission opens CSV files. Tap a point to inspect it while keeping the live sweep settings and references intact. [How to save and view traces](MANUAL.md#save-and-retrieve-trace-data).
- **Desktop integration.** USB clients can query `hostscan limits` for the supported sweep range and `info` for the firmware target and clock capabilities.
- **DeepVNA 101 HW3.2 support.** The [separate HW3.2 builds](HW3.2.md) support rotary encoder input and clock reading. The writable build adds **System > Date/Time**, USB clock setting and timestamps for saved traces and screenshots. HW3.2 hardware validation is still in progress.

| [Marker readings on the plot](MANUAL.md#markers) | [Saved trace viewer](MANUAL.md#save-and-retrieve-trace-data) |
| --- | --- |
| ![Eight colour-coded marker readings over the SWR curve](docs/images/marker-info.png) | ![Saved SWR trace with frequency ticks, range and step size](docs/images/load-trace.png) |
| **[Style controls](MANUAL.md#style-menu)** | **[HW3.2 date and time](MANUAL.md#date-and-time-on-hw32)** |
| ![SWR Style menu with Ham Bands and Marker Info](docs/images/style-swr.png) | ![Simulated HW3.2 clock editor with Date, Time and Set Clock](docs/images/clock.png) |

The [manual](MANUAL.md) also shows [all four themes](MANUAL.md#themes), [Smith controls](MANUAL.md#smith-s11) and [linear versus smoothed traces](MANUAL.md#linear-vs-sinc-and-smooth).

## What you can do

| Mode | Typical use |
| --- | --- |
| [SWR Analyzer](MANUAL.md#swr-analyzer) | Tune an antenna, find dips and compare two saved references. |
| [Smith S11](MANUAL.md#smith-s11) | Read complex impedance on the Smith chart. |
| [Transmission S21](MANUAL.md#transmission-s21) | Measure a filter’s magnitude and phase, or zero the display against a through connection. |
| [Signal Generator](MANUAL.md#signal-generator) | Generate a continuous signal at one frequency. |
| [LCR Meter](MANUAL.md#lcr-meter) | Estimate component values, resistance, reactance, Q and resonance. |

The [manual](MANUAL.md) includes a [touchscreen guide](MANUAL.md#user-interface), [Style menu and theme previews](MANUAL.md#style-menu), calibration, eight colour-coded markers, [trace saving and viewing](MANUAL.md#save-and-retrieve-trace-data) and [taking screenshots](MANUAL.md#screenshots).

## Compared to 1.0.5

| Feature | Original firmware 1.0.5 | This project · base14.73 |
| --- | --- | --- |
| Measurement layout | Up to four traces with independent formats, scales and channels | One main measurement at a time, with optional comparison traces |
| SWR and Smith sampling | 51, 101, 201 or 301 points | **2–501 points** or choose the frequency step |
| SWR sweep time · 50 kHz–1 GHz, including redraw | No matched 101-point timing on HW3.1. Stock supports up to 301 points. | **1.53 s at 101 points** (base12.14) and **4.45 s at 501 points** (base14.36). [Timing details](HARDWARE-TEST.md#base1436-s11-sweep-timing) |
| Transmission sampling | Sweep presets up to 301 points | **2–101 points** for S21, with log magnitude and phase |
| Frequency range | Guide shows 10 kHz–1.5 GHz | 10 kHz–2.7 GHz for analyzer sweeps (experimental since base14.51), up to 270 MHz for CW output |
| Markers | Four markers, maximum/minimum, search, tracking and delta | **Eight colour-coded markers**, automatic dips, peaks or both, manual pins, dragging and a list of readings |
| Marker memory | Named marker sets are not listed in the guide | Three saved sets with [USB import and export](#export-and-import-markers) retain exact manual frequencies and automatic search settings |
| Settings after power-off | Save Config and numbered save/recall slots | Automatically restores mode, sweep, display and marker settings. Analysers start running and the signal generator starts off |
| SWR comparisons | Reference position and value adjust the display scale | **Reference A and B** each retain a captured curve across restarts after **Save**. Show, hide or recolour either trace |
| Transmission reference | Thru and isolation calibration | Also save a through baseline and zero magnitude or phase against it |
| Calibration | Open, short, load, isolation and thru. Slots 0–6 | Seven slots, full-range S11 master calibration, automatic selection, guided connections and relative checks between standards |
| Display | Landscape trace controls and brightness adjustment | Four themes, [line width and smoothing examples](MANUAL.md#linear-vs-sinc-and-smooth), labelled band highlights and direct axis shortcuts |
| Sources and components | CW frequency, Smith R+L/C readings and L/C matching | Dedicated CW signal generator, plus an LCR meter with three saved fixture calibrations and a resonance scan |
| Files and screenshots | S1P and S2P storage, file listing and USB capture | Save and view S11 Touchstone and S21 CSV traces on the instrument, USB file tools and PNG screenshots on the device or computer |
| Other stock functions | Time-domain transforms, bandwidth and power menus, multiple UI languages | English interface. The redesigned menus omit those controls, L/C matching, marker delta and S2P export |

The timing row gives measured medians for this project. We have no equivalent stock 1.0.5 measurement on this unit, so the table makes no claim about a speedup over stock.

The stock column follows the [1.0.5 quick-start menu map](https://www.deepelec.com/files/vna101/DeepVNA_101_Quick_start_guide_Firmware_1.0.5_20221028_EN.pdf) and [stock image notes](DEVELOPMENT.md#stock-v105-parity). The guide covers two products. Its settings describe the documented controls, not a guarantee of measurement accuracy. See [desktop compatibility](#desktop-software-compatibility) before switching firmware for use with NanoVNA-Saver.

## Disclaimer

**We have tested this firmware only on the NanoVNA-F HW3.1.** A similar model name or a successful boot does not establish that the readings, RF output or saved settings are correct.

| Hardware | What we know |
| --- | --- |
| **HW3.1** | The only revision tested with this project. |
| **DeepVNA 101 HW3.2** | [Build and installation instructions](HW3.2.md). The writable build has been reported working on a DeepVNA 101. Confirm your board revision and recovery procedure before installing. |
| **HW2.3** | The most promising earlier revision. Deepelec supplies the same [stock 1.0.5 application](https://www.deepelec.com/en/2022/10/31/deepvna_101_nanovna-f-1_0_5/) for HW2.3 and HW3.1. Our build remains untested on HW2.3. |
| **HW2.2** | Higher risk. The stock package contains a separate image. Although the codec start-up tables match, Deepelec specifies [different gain tables](https://deepelec.com/2020/09/05/nanovna-f-0_2_1/) and [different RF output levels](https://deepelec.com/nanovna-f/). We do not recommend installing this build on HW2.2. |
| **Other revisions and models** | Compatibility is unknown. Use firmware intended for the exact hardware revision. |

We have done our best to make this firmware work reliably. **You install and use it at your own risk.** An incompatible image or interrupted update can leave the instrument unusable. Settings and calibration may be lost, and measurements may be inaccurate. Back up your files, keep a compatible original firmware image and check important readings against known standards. This project comes without warranty. See the [licence](LICENSE).

## Installation

**Check the board revision before downloading.** The [base14.73 release](https://github.com/danweecc/nanovna-f/releases/tag/v0.2.0-base14.73) includes separate files for the two boards.

| Hardware | Firmware | SHA-256 checksum |
| --- | --- | --- |
| NanoVNA-F HW3.1 | [HW3.1.bin](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.1.bin) | [HW3.1.bin.sha256](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.1.bin.sha256) |
| DeepVNA 101 HW3.2 | [HW3.2.bin](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.2.bin) | [HW3.2.bin.sha256](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.2.bin.sha256) |

**Both bootloaders expect `update.bin`.** Keep the original download under its board-specific name. Verify its checksum, then rename a copy to `update.bin` for installation.

**HW3.2 users** should follow the [HW3.2 test guide](HW3.2.md) before copying any files. The steps below describe HW3.1.

**[Download HW3.1.bin](https://github.com/danweecc/nanovna-f/releases/latest/download/HW3.1.bin)** for the NanoVNA-F HW3.1. No compiler or build tools are needed. The same file works for a first installation or an upgrade from an earlier build of this project.

These steps use the **existing USB bootloader** on the NanoVNA-F HW3.1. The normal USB serial connection and the bootloader drive are different operating modes.

1. **Download the firmware.** Use the direct link above or open the [latest release](https://github.com/danweecc/nanovna-f/releases/latest) and select **Assets → HW3.1.bin**. The source archives are for developers. The optional `HW3.1.bin.sha256` file lets you verify the download. Keep a compatible original HW3.1 firmware image in a separate folder for recovery.
2. **Prepare the instrument.** Charge the battery, disconnect anything attached to the RF ports, close any desktop software using the analyser and switch the unit off. Connect it to a computer with a USB data cable.
3. **Enter bootloader mode.** Hold down the **middle physical button** while switching the unit on. Release it when the bootloader screen appears. Wait for the computer to mount a removable drive.
4. **Check the drive.** Confirm it belongs to the NanoVNA-F. Back up any files you want to keep, including `FILE` and `SCREEN` if present. These files are not a complete backup of internal calibration or settings. Do not format the drive or remove bootloader files.
5. **Stage the update.** Rename a copy of `HW3.1.bin` to `update.bin` and copy it to the **root of the drive**. For example, if Windows assigned `F:`, the result should be `F:\update.bin`. Do not put it inside `FILE` or `SCREEN`. Check for a hidden second `.bin` extension. If an update is already present, identify it before replacing it.
6. **Install.** Wait for copying to finish, safely eject the drive and follow any instructions on the instrument. Switch off, then on again **without holding a button**. Allow the bootloader to finish installing. Do not interrupt power during programming. If the bootloader displays a completion message, power-cycle once more for normal operation.
7. **Verify.** In **SWR Analyzer → System → Version**, check the firmware version. Confirm touch operation, set the sweep range and [calibrate](MANUAL.md#calibration) before relying on measurements.

If no drive appears, try a known USB data cable, a direct USB port and the middle-button power-up sequence again. If the original application still starts, check the filename and location before retrying.

### Verify the download (optional)

Before renaming, compare the SHA-256 value of `HW3.1.bin` with the value in `HW3.1.bin.sha256` from the same release. In the download folder, run `Get-FileHash .\HW3.1.bin -Algorithm SHA256` in Windows PowerShell, `shasum -a 256 HW3.1.bin` on macOS or `sha256sum -c HW3.1.bin.sha256` on Linux. For HW3.2, substitute `HW3.2.bin` and `HW3.2.bin.sha256` throughout. If the values differ, download the image again. Only `update.bin` goes on the instrument.

## Restore the original firmware

Use the [Deepelec firmware download and hardware identification guide](https://www.deepelec.com/en/2022/10/31/deepvna_101_nanovna-f-1_0_5/) to obtain the original manufacturer’s `update.bin` for **your exact hardware revision**. Repeat steps 2–6 above, substituting that image for this project's image. Check the manufacturer's version screen after restart and recalibrate. Restoring the application does not necessarily restore the previous settings, files or calibration. This procedure requires a functioning bootloader.

## Build from source

For the regular writable image, use Python 3.9+, Arm GNU Toolchain 14.2.Rel1 and STM32CubeF1 v1.8.0. Run these commands from the project root with `arm-none-eabi-gcc` on your PATH.

```sh
git clone --branch v1.8.0 --depth 1 https://github.com/STMicroelectronics/STM32CubeF1.git ../STM32CubeF1
python tools/build.py --sdk ../STM32CubeF1
```

The result is `build/update.bin`. Use `--toolchain` followed by the compiler's `bin` directory if needed. The diagnostic `--read-only-storage` build disables persistent writes. See [development notes](DEVELOPMENT.md#build-and-verify) and [hardware tests](HARDWARE-TEST.md).

## Memory limits

**About 2% of program flash remains in either writable build.** The application has a 160 KiB flash budget and 64 KiB of RAM. Free space on the USB drive is available for files and cannot increase either limit.

| base14.73 build | Firmware size | Program flash free | RAM unassigned |
| --- | ---: | ---: | ---: |
| HW3.1 | 162,748 B | 1,092 B (0.67%) | 5,960 B (9.09%) |
| HW3.2 | 162,996 B | 844 B (0.52%) | 6,072 B (9.27%) |

Program space remains tight. Master-only averaging adds 64 bytes of flash over base14.72 on both targets with no increase in static RAM.

The RAM figures come from the linker after reserving the FreeRTOS heap and main stack. Individual tasks can still exhaust their own stacks.

A smaller number formatter and shared display and USB buffers recovered space for the trace viewer. Removing the timed generator and portrait layout recovered 4,940 bytes of program space on HW3.1 and 4,900 bytes on HW3.2 compared with base14.62. Larger features will likely require further code reductions. For example, another 501-point capture buffer would consume 2,016 bytes, about one third of the remaining HW3.1 RAM.

Contributors should check both writable builds and measure task stack margins under load before adding large buffers, fonts or libraries. The [memory review](MEMORY-REVIEW.md) explains the earlier optimizations and hardware measurements.

## USB tools and marker sets

Use the instrument in **normal operating mode** with a USB data cable. Close other programs using its serial port. Run the examples from the firmware source folder and replace `COM10` with your port, such as `/dev/ttyACM0` on Linux.

### Export and import markers

The three saved sets each hold **eight marker slots (M1–M8)**. Use these to move an antenna setup between instruments or keep a collection of profiles on your computer. A set contains exact manual frequencies in Hz, the automatic search type (dips, peaks or both), the requested count and excluded slots. Save the trace separately if you also need the measured values.

1. To back up the markers currently on the chart, choose **Markers → Sets → Save 1**. If slot 1 already holds the set you want, skip this step.
2. Export slot 1 to a new JSON file with [marker_sets.py](tools/marker_sets.py).

```sh
python -m pip install pyserial
python tools/marker_sets.py export 1 antenna.json --port COM10
```

3. Choose a destination slot. **Import replaces its saved contents.** Back up the destination first if needed. This example writes slot 3 and reads it back to verify the transfer.

```sh
python tools/marker_sets.py import 3 antenna.json --port COM10
```

4. Set the sweep range, then tap **Markers → Sets → Load 3** to apply the set. A successful import enables the corresponding **Load** button immediately. Frequencies outside the sweep are skipped. Widen the range and load the set again to include them.

In Studio, open **Manage markers**, choose the device slot and write source, then select **Write to slot**. **Read and load slot** brings the saved set into Studio. Use **Load** on the instrument to apply it there.

On the instrument, tap a row in **Markers → Type** to switch that marker between manual and automatic operation. **Dips**, **Peaks** and **Both** apply to the automatic search. **Searching** means a requested marker has no qualifying result yet. A manual marker keeps its exact frequency as the sweep changes. A `~` before a finite reading indicates the nearest available sample was used. See the [marker guide](MANUAL.md#markers) for pinning, dragging and finding nearby features.

### Other USB functions

| Task | Command or tool |
| --- | --- |
| Identify the build | Send `info` to check the compiled hardware target and clock capabilities. See [USB clock commands](HW3.2.md#usb-protocol). |
| Manage trace files | [trace_usb.py](tools/trace_usb.py) reports free space, lists, saves, downloads and deletes traces, and exports a completed sweep directly to the computer. [File examples](MANUAL.md#save-and-retrieve-trace-data) |
| Save one screenshot | [capture_usb.py](tools/capture_usb.py) reads the native display, verifies the checksum and saves a PNG. |
| Refresh a remote display | [capture_tiles.py](tools/capture_tiles.py) checks `capture codecs` for `tiles 1`, requests an initial frame with `capture tiles 0`, then uses the previous sequence number to request changed 32 × 32 tiles. Indexed colours and raw RGB565 fallback preserve the display colours. |
| Control the front panel | `capture panel` returns `panel 1`. Use `capture frame` for the LCD and `capture X Y` for a tap in native screen coordinates. With Y set to 0, X values `-1`, `-2`, `-3` and `-4` send Up, Down, centre and long centre respectively. |
| Acquire measurements | [Host scans and Saver compatibility](#desktop-software-compatibility) covers S11-only reads, two-channel scans and the Saver command sequence. |

The screenshot tools also require Pillow. The repeat example saves the last of five frames.

```sh
python -m pip install pyserial pillow
python tools/trace_usb.py --port COM10 list
python tools/capture_usb.py --port COM10 screen.png
python tools/capture_tiles.py --port COM10 --count 5 --interval 1 --output last.png
```

### Serial commands for marker sets

Send ASCII commands terminated by carriage return and read through the `ch> ` prompt. For slot numbers 1–3, `mset 1` returns `EMPTY` or `MSET1 flags hz1 hz2 hz3 hz4 hz5 hz6 hz7 hz8`. To write, send `mset 1 flags hz1 hz2 hz3 hz4 hz5 hz6 hz7 hz8 !` with decimal values. Require `OK`, then query the slot again to verify it. A rejected write returns `ERR`.

Use zero for a slot without a manual frequency. Bits 0–1 of `flags` select dips (0), peaks (1) or both (2). Bits 2–5 hold the automatic count (0–8), and bits 6–13 exclude M1–M8 from automatic placement. The [Python utility](tools/marker_sets.py) handles this encoding and converts empty manual entries to JSON `null`.

## Desktop software compatibility

**NanoVNA-Saver v0.7.3 live sweeps require base14.37 or later.** Earlier builds could identify themselves but lacked the `scan` command. Start in SWR Analyzer, Smith or Transmission, close other serial clients and select the instrument in Saver. Through base14.50, keep the range within **50 kHz to 1 GHz**. From base14.51, the firmware accepts 10 kHz to 2.7 GHz over USB. Desktop applications may impose their own limits. Measurement accuracy above the documented 1.5 GHz range remains unverified.

On HW3.1 we ran the tagged [NanoVNA-F driver](https://github.com/NanoVNA-Saver/nanovna-saver/blob/v0.7.3/src/NanoVNASaver/Hardware/NanoVNA.py) and [sweep reader](https://github.com/NanoVNA-Saver/nanovna-saver/blob/v0.7.3/src/NanoVNASaver/SweepWorker.py) over USB without the graphical interface. Detection and 11-, 51- and 101-point segments returned matching frequency, S11 and S21 counts. A 101-point segment from 50 kHz to 1 GHz took 2.72 seconds including USB readback.

- Each `scan start stop count` acquires both channels. Read `frequencies`, `data 0` and `data 1` in order. The snapshot expires after 10 seconds or the S21 read. **Calibrate in Saver** because these samples are raw.
- A single scan leaves the front-panel grid unchanged. After a multi-segment sweep Saver separately sends `sweep` and `resume`, which can change the instrument range, point count and run state.
- Local SWR and Smith sweeps remain S11-only. The separate `hostscan` and `hostscan point` probes and two-channel reads remain compatible.
- Saver expects a different screenshot format. Use [capture_usb.py](tools/capture_usb.py) for a verified PNG.

Studio can query the analyzer range with `hostscan limits`. The reply `limits 1 10000 2700000000` gives the protocol version and inclusive minimum and maximum in Hz. The query does not tune the instrument or change the current sweep. Generator limits are separate.

For raw reflection-only reads, first send `hostscan s11` and require the exact reply `s11 1`. Then use `hostscan s11 Hz` or `hostscan s11 start stop count` (2–64 points). Each row contains the frequency in Hz and two eight-digit hexadecimal float32 words for S11 real and imaginary components. These reads skip S21 and leave the front-panel grid and calibration unchanged. Older firmware can continue using the original two-channel commands.

For offline analysis, [export an S1P file](MANUAL.md#save-and-retrieve-trace-data) from SWR or Smith and open it in a Touchstone reader. Transmission exports complex S21 as CSV.

## HW3.1 hardware findings

The display specification comes from Deepelec. The details below combine observations on our HW3.1 unit, a comparison with the older open-source code and inspection of the original HW2.3/HW3.1 v1.0.5 application. They are useful for porting firmware, but do not establish compatibility with other boards.

### Display and touch

The **4.3-inch IPS panel has 800 × 480 physical pixels**. The original drawing code often used a 400 × 240 coordinate system with each logical pixel drawn as a 2 × 2 block. The distinction matters for thin grids, text, screenshots and touch targets. The new charts use native pixels. Touch controls use the landscape layout in every mode.

On our unit, the LCD reported `0x000A = 0x00` and `0x3A00 = 0x07` after reset. This pair selects the [HW3.1 start-up sequence](Usr/lcd_hw31_stock_init.h). The active format read back as `0x05`. A full RGB565 frame is 768,000 bytes, far larger than the MCU’s 64 KiB SRAM. We draw changed tiles and [read the LCD directly](Usr/nt35510.c) for screenshots.

### Receiver and input selection

An early build drew the chart but returned invalid readings on both channels. Live acquisition recovered after adopting the stock codec setup and retaining the software I²C delays under compiler optimisation. We changed both together, so the test does not isolate a single cause.

The [TLV320AIC3204 driver](Usr/aic3204.c) uses the following **page 1** register values. All numbers in the table are hexadecimal. The input numbers are codec inputs, not front-panel port numbers.

| Signal | Codec route | Register values |
| --- | --- | --- |
| Reference | Left ADC, IN2 pair | `0x34 = 0x10`, `0x36 = 0x10` |
| Port 1 reflection, S11 | Right ADC, IN3 pair | `0x37 = 0x04`, `0x38 = 0x00`, `0x39 = 0x04` |
| Port 2 transmission, S21 | Right ADC, IN1 pair | `0x37 = 0x40`, `0x38 = 0x00`, `0x39 = 0x10` |

The older source already selected IN3 and IN1 in this order. The stock sequence explicitly writes the middle byte and uses **page 0 register `0x51 = 0xC2`** for ADC control where the older setup used `0xC0`. The firmware reproduces the 93 stock start-up writes and returns to page 0. It skips redundant input selection on consecutive S11 points. See the [receiver comparison and binary offsets](DEVELOPMENT.md#hw31-receiver-evidence) and [acquisition code](Usr/appvna.c).

### Other practical differences

- **Sweep timing.** SWR and Smith acquire only S11. Transmission also acquires S21. The default 40 ms PLL-band and gain-change waits apply at transitions, not to every point. On the same 50 kHz–1 GHz sweep, historical base12.14 median times including redraw were 1.533 s at 101 points and 4.545 s at 501 points. See [bench measurements](HARDWARE-TEST.md#base1214-normal-swr-sweep-timing) for the conditions. These are not guaranteed timings.
- **Battery voltage.** The stock routine selects between two divider ratios according to the sensed voltage. Applying a single ratio could produce a misleading reading. The [battery routine](Usr/appvna.c) compares the ADC input with a reference and suppresses implausible results.
- **Flash layout.** The STM32F103VE has 512 KiB of internal flash, but the existing bootloader’s application window is only 160 KiB, from `0x08010000` through `0x08037FFF`. The build checks that boundary. Free space on the USB drive cannot increase it.
- **Spectrum analysis.** Transmission measures the response to the instrument’s own source. The experimental receiver sweep was removed. This build has no calibrated spectrum-analyser mode. The [tinySA technical description](https://tinysa.org/wiki/pmwiki.php?n=Main.TechnicalDescription) illustrates the different receiver design we considered.

## Further reading

- [Deepelec NanoVNA-F manual](https://www.deepelec.com/files/NanoVNA-F_Handheld_Vector_Network_Analyzer_Incomplete_Manual_v1.0.pdf) — display specification on page 4 and illustrated bootloader instructions on pages 16–18.
- [Deepelec firmware 1.0.5 and hardware identification](https://www.deepelec.com/en/2022/10/31/deepvna_101_nanovna-f-1_0_5/) and [original quick-start guide](https://www.deepelec.com/files/vna101/DeepVNA_101_Quick_start_guide_Firmware_1.0.5_20221028_EN.pdf) — stock images and original controls.
- [Texas Instruments TLV320AIC3204](https://www.ti.com/product/TLV320AIC3204) — codec datasheet and register documentation.
- [STM32CubeF1 source](https://github.com/STMicroelectronics/STM32CubeF1/tree/v1.8.0) and [ST flash programming manual](https://www.st.com/resource/en/programming_manual/pm0075-stm32f10xxx-flash-memory-microcontrollers-stmicroelectronics.pdf) — build dependencies and MCU flash programming.
- [NanoVNA-Saver](https://github.com/NanoVNA-Saver/nanovna-saver) — third-party desktop software. See the [compatibility notes](#desktop-software-compatibility) above.

## Credits and licence

This project builds on BH5HNU’s [NanoVNA-F](https://github.com/flyoob/NanoVNA-F) and edy555’s [NanoVNA](https://github.com/ttrftech/NanoVNA). The [original project README](https://github.com/flyoob/NanoVNA-F/blob/d572917/README.md) is preserved for attribution and historical context. Its product specifications, update links and build instructions refer to the original project.

Distributed under the [GNU General Public License v3](LICENSE).
