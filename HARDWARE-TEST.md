# Base10 sweep timing on HW3.1

COM10 reported 0.2.0-base10 with the read-only storage build. Two independent runs used 101 points from 50 kHz to 1 GHz with the test antenna setup. Each trial was bracketed by sweeps at the default waits. The instrument timed acquisition before sending the 17 evenly distributed complex samples. For this sample size the nearest-rank 95th percentile is the largest deviation.

| Waits, S11/S21 DMA blocks | Sweep, seconds | Worst S11 complex deviation from preceding default in runs 1 / 2 |
| --- | --- | --- |
| 4 / 5 | 2.163 | 0.0034 / 0.0062 |
| 3 / 4 | 1.958–1.959 | 0.2012 / 0.0047 |
| 2 / 3 | 1.754–1.755 | 0.0096 / 0.0121 |
| 2 / 2 | 1.653 | 0.0097 / 0.0108 |
| 1 / 1 | 1.448–1.449 | 0.7596 / 0.7486 |

At default speed the first pass spent 1056 ms in tuning and gain setup, 280 ms selecting codec inputs and 827 ms waiting for and processing samples. The 3/4 trial saved 204–205 ms. In its first run the two surrounding default sweeps also differed by 0.2048. In the repeat run they differed by 0.0042. The two-block reflection wait raised the error above typical repeatability. One block severely distorted both channels. Keep 4/5 as the default pending a stable termination and a known S21 through test. Actual PLL lock time was not measured directly.

## Historical bench test for 0.2.0-base9

Target is the test Deepelec NanoVNA-F HW3.1 with STM32F103VET7.
On 2026-12-10 COM10 reported base9 after staging the read-only firmware. The plot was working. With S11 SWR selected, the 101-point sweep from 50 kHz to 1 GHz advanced from sweep 17 to 19 and DMA count 37736 to 42199. Both chips acknowledged, ADC power read 0xc2 and synthesizer output disable read 0xfc. S11 and S21 each returned 101 distinct finite complex readings. This establishes live acquisition. Absolute SWR accuracy and through-port response still require bench checks.
Switch between MODE → ANTENNA SWR, FILTER S21 and SMITH S11. Check the channel and confirm that exactly one trace and grid are visible.
On base9, check the left and right endpoints, marker dragging, footer labels,
and right-edge restoration after closing a menu in both trace modes.

Run rfdiag twice on COM10. Check advancing sweep and DMA counts, both chip acknowledgments, ADC power, and reference sample range. Repeat data 0 and data 1. Verify a finite S11 response changes between an open port and the antenna before calibration.

## Before updating

1. Connect the unit in normal operating mode and identify its USB serial
   interface. Run `./tools/Probe-NanoVna.ps1 -Port <verified COM port>`.
   Record version, LCD profile and any calibration data needed for comparison.
2. Keep the known-good `0.1.2-lcd` image and the official HW2.3/HW3.1 v1.0.5
   rollback package in separate host directories. Recalibrate after updating.
   See [CALIBRATION-RECOVERY.md](CALIBRATION-RECOVERY.md) for optional backup.
3. Confirm the bootloader volume before staging a hardware test image. Use
   the diagnostic read-only build first to check startup and the menus.
   Stage one image at a time and avoid overwriting callsign or bootloader assets.

## Checks

1. Confirm `version` reports `0.2.0-base9` and `info` reports
   `LCD profile: HW3.1 stock`. Verify orientation, touch, lever/buttons,
   English text, bottom-row BACK/CLOSE, frequency footer and the CONFIG menu.
2. Check CONFIG brightness presets (10%, 25%, 50%, 75% and 100%) and the USB
   `brightness` command. Run Touch Cal and check the corners and menus.
   Run TOUCH TEST, draw several strokes and exit with the center button.
3. Once the read-only image passes, repeat on the writable build. Save CONFIG,
   power-cycle, and confirm brightness and touch settings. Exercise all seven
   slots with distinct sweeps. Check `frequencies` after recall and after
   power-cycling. Save over a recalled slot and compare a known load and through
   before and after. Verify an empty slot shows a recall error.
4. Test CW and a narrow span. Verify the displayed sweep and the USB frequency
   grid. Test the six existing BANDS presets and shifts between low and high
   frequencies.

   | Band | Start MHz | Stop MHz |
   | --- | ---: | ---: |
   | 80 m | 3.5 | 3.8 |
   | 40 m | 7.0 | 7.2 |
   | 20 m | 14.0 | 14.35 |
   | 10 m | 28.0 | 29.7 |
   | 2 m | 144.0 | 146.0 |
   | 70 cm | 430.0 | 440.0 |

5. Recalibrate with known standards, then compare S11 and S21 measurements
   with stock using the same setup. Record power cycles, USB output and any
   failures. If startup, display or measurements regress, use the preserved
   rollback image to resume bench work.

6. Check MODE → FORMAT and both MORE pages. At the calibration plane a
   matched load should read near 50 Ω in R and |Z|, with X and Q near zero.
   Test S21 DELAY with a cable of known electrical length, using a sweep
   spacing that keeps the phase step below 180°. Confirm a CW delay reads
   unavailable and the analyzer remains responsive.
7. Use a trace with multiple extrema to check maximum/minimum, directional
   search and tracking. Check DELTA with two enabled markers and cycle
   through all five Smith marker readouts. Recheck the deepest BACK path
   with both touch and buttons.

8. Toggle MODE → NATIVE PLOT in each measurement mode. Check line thickness, trace alignment with markers, touch-test diagonals, redraw speed, and mode persistence after SAVE CONFIG and a power cycle.

9. Compare complete sweep-to-screen times with base4 using the same sweep, traces, marker and cable. Check quiet and moving traces, menu dismissal, Smith chart and marker tracking for trails or stale labels.

## Base11 dense S11 timing on HW3.1

On COM10, base11 acquired 501 frequencies from 50 kHz to 1 GHz (1,999,900 Hz spacing). Each trial was bracketed by separate default four-block passes. No physical calibration standard was characterized. The readings below use the 95th percentile of the pointwise complex distance in raw S11. The elapsed times exclude USB, calibration and chart drawing.

| DMA blocks | Acquisition (s) | Trial vs preceding default | Trial vs following default | Difference between defaults |
|---:|---:|---:|---:|---:|
| 4 | 6.862 | 0.064 | 0.162 | 0.171 |
| 3 | 6.315 | 0.065 | 0.115 | 0.096 |
| 2 | 5.849 | 0.347 | 0.320 | 0.200 |
| 1 | 5.343 | 0.116 | 0.023 | 0.111 |

The fastest tested setting yielded 93.8 points/s. Results were nonmonotonic, with material differences even between default passes. A repeat on fixed known loads and a resonant DUT is needed before selecting a faster default. On the fastest pass tuning and gain took 4.034 s, codec input selection 0.985 s and DSP wait and calculation 0.318 s. The firmware uses fixed waits on gain and synthesizer band transitions plus DMA block counting. It does not poll PLL lock. Normal sweeps continue to use four reflection blocks.

The operator confirmed normal touch response after the USB diagnostic finished. Base11.1 checks pending input between diagnostic points and during the 501-row USB dump, releases the display/acquisition mutex and reports an interrupted pass. The host script stops the benchmark on interruption.

## Base11.2 Port 1 tuning comparison

COM10 confirmed 501 points at 50 kHz to 1 GHz. All profiles used four reflection DMA blocks. Reported times include acquisition and exclude USB transfer and rendering. Each trial was bracketed by optimized 40/40 ms passes. There were six completed trials in `base11.2-tuning-controlled.json`. The operator reported that nearby movement affects the connected antenna. This is a repeatability experiment and does not establish calibrated accuracy.

| Skip redundant writes | PLL settling | Gain settling | Acquisition (s) | 95th percentile trial deviation / bracketing spread in raw complex S11 |
|---|---|---|---:|---|
| No | 40 ms | 40 ms | 6.861 | .0084 / .0053 |
| Yes | 40 ms | 40 ms | 4.447–4.448 | Bracketing reference |
| Yes | 10 ms | 40 ms | 4.175 | .0047 / .0052 |
| Yes | Poll | 40 ms | 4.119 | .0041 / .0048 |
| Yes | 40 ms | 10 ms | 4.326 | .0043 / .0055 |
| Yes | Poll | 10 ms | 3.994 | .0152 / .0278 |
| Yes | 0 ms | 0 ms | 3.935 | .0118 / .0264 |

Trial deviation is distance from the complex midpoint of the two bracketing passes. Bracketing spread is their full distance. Each poll trial checked nine PLL band transitions; both reported zero timeouts and a maximum confirmation time of 3 ms. On the poll/10 ms trial, maximum deviation at the first samples after band or gain changes was .0199 (maximum bracketing spread .0431). On the poll/40 ms trial the largest such deviation was .0072 vs .0026 maximum bracketing spread. The 40/40 defaults remain enabled. The instrument returned to the operator's 1–30 MHz, 501-point grid after testing.

## Base12 power-cycle and controls

Select Slate or Amber, set an identifiable sweep range and point count, and power-cycle after applying. Verify the chosen mode, range, points and palette on restart. From a menu, move above the first item and below the last item. In Sampling > Points, type a different number and touch outside the editor. Confirm the previous setting is still shown. The linked image regression in tools/test_session.py exercises both boundaries, all four frame edges, both grid formats and fallback after truncating the newer settings file.

## Base12.14 normal SWR sweep timing

COM10, 50 kHz to 1 GHz, running with calibration off. The live application timed acquisition (including per-point UI service) and the whole iteration through chart redraw, excluding diagnostic USB output. Default PLL/gain transition waits and the four-block S11 wait were identical. Four alternating groups (101, 501, 101, 501) each discarded the first observed completion and recorded three distinct completions.

| Points | Acquisition median | Through redraw median | Through redraw range |
| --- | ---: | ---: | ---: |
| 101 | 1.478 s | 1.533 s | 1.360–1.869 s |
| 501 | 4.470 s | 4.545 s | 4.484–5.479 s |

The median redraw-inclusive speed ratio was 2.96. Both grids reported s11_only=1. The unit returned to a running 101-point sweep on the original range. The preferences diagnostic reported save_error=1 before and after the update, so session persistence was unverified. The handoff includes all 12 measurements in base12.14-normal-sweep.json.

## Base14.36 S11 sweep timing

On 11 December 2026 the HW3.1 reported base14.36, 50 kHz–1 GHz, 501 points, S11 only and no active calibration. We read the firmware’s acquisition and frame counters over USB with `rfdiag`, leaving the front-panel setup unchanged. Each row is a distinct completed sweep. The counters exclude the time spent sending the diagnostic response. Frame time includes chart redraw.

| Sweep counter | Acquisition (ms) | Through redraw (ms) |
| ---: | ---: | ---: |
| 115 | 4091 | 4381 |
| 116 | 4352 | 4630 |
| 117 | 4147 | 4437 |
| 118 | 4203 | 4481 |
| 120 | 3853 | 3994 |
| 122 | 4182 | 4462 |
| **Median** | **4164.5** | **4449.5** |

The median including redraw was **4.45 seconds**. The [earlier base12.14 test](#base1214-normal-swr-sweep-timing) measured both 101 and 501 points on one build. Its 101-point median of 1.533 seconds is the historical figure in the README. A 501-point sweep exceeds stock 1.0.5’s point limit. A direct stock comparison would require timing the same 101-point range on both builds with matching calibration, acquisition bandwidth and display conditions. The base10 measurements are from this project and cannot stand in for stock.
