# NanoVNA-F firmware development

The target is the original Deepelec NanoVNA-F HW3.1 with an STM32F103VET7,
512 KiB internal flash and 64 KiB SRAM. See the [operating manual](MANUAL.md) for current features. The following design notes include historical prototypes.

The NanoVNA-F specification lists a 4.3-inch IPS LCD with 800 × 480 physical
pixels. The HW3.1 renderer uses 400 × 240 logical coordinates and typically
expands them by two on each axis; some LCD routines draw at native pixel
resolution. The touch mapping uses the logical dimensions.
[Deepelec NanoVNA-F manual](https://www.deepelec.com/files/NanoVNA-F_Handheld_Vector_Network_Analyzer_Incomplete_Manual_v1.0.pdf#page=4).

## Menu redesign

Show one measurement and one grid at a time. MODE offers three entries:

- **Antenna SWR** is the default. Connect the antenna to S11, choose a band or sweep range, and use the minimum marker to find the best match.
- **Filter S21** plots transmission magnitude in dB with the filter between S11 and S21. The existing BANDS and stimulus controls select the sweep. Peak and delta markers help examine the passband.
- **Smith S11** gives impedance its own circular view for antenna matching.

A **Spectrum sweep** is planned for examining external signals by frequency.
The VNA sweep currently calculates complex reflection and transmission ratios.
Prototype a receiver-level sweep with the stimulus disabled and the receive LO
running, then measure spurious responses and level repeatability with a known
source. Start with relative levels. An absolute dBm scale needs calibration.

## Antenna analyser design

Proposed screen for the 800 × 480 panel, shown with illustrative data. The connected instrument runs base9.

![Antenna SWR concept with a live measurement and saved reference](Img/antenna-swr-concept.png)

**Normal operation.** Antenna SWR selects Port 1 reflection. One status row carries the mode, port, sweep preset, point count and trace legend. The 800 × 400 plot occupies rows 37–436. The frequency ticks and selected marker readout sit directly below it. The lever moves a selected manual marker by one sample.

**Menu.** A short press of the centre/menu button opens a temporary panel over the right edge. Sweep, Markers, References, Pause/Resume and Change mode are available by touch or lever. The selected action has a visible focus outline. Use Close or tap the plot outside the panel to dismiss it. While a menu is open, an outside tap only dismisses it. Applying a setting or choosing Pause/Resume returns to the chart. Show Paused in the header while acquisition is paused. Opening the menu leaves the chart scale and acquisition state intact. On dismissal, redraw the covered tiles. The measurement view reserves no pixels for controls.

![Antenna SWR with the temporary menu open](Img/antenna-swr-menu-concept.png)

**Sweep.** A single setup page shows Start / Stop or Centre / Span, with a shared underlying range. Presets include the configured amateur bands, a custom range and HF (1–30 MHz). A preset fills the range and remains editable. The same page accepts either Points or Maximum step. For N points including both endpoints, nominal spacing is span/(N−1). For a requested maximum step, choose N = ceil(span/step)+1. Preview the resulting point count, actual spacing and estimated full-sweep time before Apply. Reject unsupported counts with the available range. Round intermediate frequencies to integer Hz, preserve both endpoints, and exclude duplicate-frequency samples.

**Time and capacity.** Time complete sweeps on the instrument. Use recent timings for comparable ranges and settings, accounting for setup and RF band changes. Mark the preview as an estimate and show the observed duration after acquisition. A short base9 check on COM10 took about 6.58 s for three completed 101-point full-range sweeps (about 2.2 s each). That measurement is specific to the 50 kHz–1 GHz range. Initially support counts up to 101 after separating the active count from buffer capacity and auditing marker limits, interpolation, save/recall and CLI. Base9 requires exactly 101 in stored records. Larger counts require a calibration storage and SRAM budget, including stack measurements.

**Reference traces.** Capture the last complete S11 sweep with a name or slot, chosen colour, frequency grid and calibration context. Keep Live prominent and draw references with thinner dashed lines, with matching legend samples. Provide show/hide, rename, replace and delete. Two proposed slots allow comparison before and after an antenna adjustment. Use overlap-only interpolation for display across compatible frequency grids, leave gaps outside the captured span, and flag a calibration change. Save the original samples so a zoom or scale change can redraw the comparison. At 101 points, one linear reference needs 808 bytes for complex float S11 samples plus metadata if its integer frequency grid can be reproduced. Persistent references need dedicated storage separate from calibration slots. Base9 suppresses persistent settings writes in the diagnostic build.

**Markers.** Target seven visible slots, M1–M7, shared by manual and automatic markers. Assign a stable colour to each ID throughout the plot, marker list and footer. Proposed RGB565-friendly colours are sky blue, orange, violet, mint, pink, lemon and white. Keep a dark outline and a printed ID on each flag. Add a bright outer ring to the selected marker. Check all seven colours against both trace styles on the actual panel.

Touch or lever input snaps a manual marker to a measured point. Under Markers → Auto, choose Type (DIPS, PEAKS or BOTH) and Count. Count is the total number of automatic markers requested across the selected types, bounded by the remaining free slots. Preserve manually placed markers and report how many slots are available. Treat a plateau as one feature and suppress nearby shallow fluctuations. DIPS ranks qualifying minima by lowest SWR. PEAKS ranks qualifying maxima by highest SWR. For BOTH, the proposed ordering uses prominence in SWR units: compare each peak with its surrounding valleys and each dip with its surrounding shoulders, then take the most prominent features of either kind. Use the lower frequency to break ties on the first sweep. Return fewer markers when fewer extrema qualify. Match tracked features to their previous IDs so their colours stay stable as their relative depths change. Identify a minimum at an endpoint as a band edge.

Keep each marker tip at its measured coordinate. Stagger colliding flags above or below the trace and use short leader lines. If flags still overlap, prioritize the selected ID and use a count badge for the remaining group. Tapping a group opens its members. The footer shows only the selected ID, frequency and SWR. The temporary Markers list shows all seven readings, one row per ID. Close it to recover the full chart.

Base9 stores four marker records. Supporting seven requires updating plot and search loops, touch selection, menus, USB marker bounds, and the save/recall format. Read older four-marker records with M5–M7 disabled and preserve their calibration data.

**Graphics.** Draw the grid in physical coordinates with one-pixel lines. Use contrast for major versus minor divisions. Label frequency ticks with units and SWR major ticks as ratios. Keep endpoints visible. Offer Auto and fixed vertical scales with a floor of 1.0, and indicate clipped values at the top. Default the live trace to two physical pixels. Benchmark thin and thick paths on the same sweeps before deciding on a speed preference. Keep the tile buffer and dirty-region redraw. Use the existing sharp bitmap font for the small labels on hardware. For the heading and selected marker, trial a limited 2-bit coverage font. For example, 40 glyphs of at most 16 × 24 pixels need 3,840 bytes of uncompressed glyph coverage plus metrics. Check the actual glyph set in the linker map and inspect it on the panel.

**Line type.** Offer two choices in the Line type setting: **Linear** (default) connects consecutive measured points with straight segments, and **Sinc** uses windowed-sinc interpolation. Keep stroke width independent, with two physical pixels as the initial setting. Prototype Sinc using a short kernel on evenly spaced samples. For antenna SWR, interpolate complex S11 before converting to SWR. Pass through each measured sample, use straight segments at the sweep ends where the kernel lacks support, and break the line at invalid samples. Apply the same display setting to live and saved traces. Store original samples and compute markers and peak/dip rankings from them. Widen dirty regions to cover the kernel's span. Compare with a denser sweep of the same antenna around a narrow resonance and measure redraw time on HW3.1 before enabling Sinc on the instrument. Check for spurious dips or peaks from ringing.

**Battery.** The green voltage comes from bat_adc_display in Usr/appvna.c. It samples the battery ADC and internal reference and assumes a 2:1 divider. Verify HW3.1's sensing path and scale against the battery before displaying voltage. Move a validated reading to instrument status, explicitly labelled Battery. Keep an unavailable reading out of the plot.

## Native graphics

The HW3.1 rectangular grid uses all 800 physical columns. Endpoint marker bodies lean inward. The Smith grid stays centered and circular.

MODE → NATIVE PLOT toggles one-pixel traces. CONFIG → SAVE CONFIG retains
the selection. Standard rendering is the default. Menus, grid layout, and
marker hit areas use logical coordinates. CONFIG → TOUCH TEST draws in native
coordinates when enabled. The 101 measurement samples keep their original
frequency spacing in either mode.

The native NT35510 entry points use physical pixels with origin at the top left.
Use nt35510_pixel and nt35510_line for individual points and inclusive lines,
nt35510_fill for solid rectangles, nt35510_bulk for row-major RGB565 tiles up
to 4096 pixels in lcd_buffer, and nt35510_drawstring for native bitmap text.
Native plotting expands each dirty grid tile in place, draws the traces at
physical resolution, then composites the marker and label overlays.

## Redraw behavior

Sweeps compare old and new trace coordinates, including native-pixel fractions.
Changed segments mark both paths for repaint. Marker readout strings are
formatted once per redraw and changes invalidate the header. The battery
voltage sampling and its display update run at most once per second.

With one 101-point REAL trace, the steady plot writes two tiles (base4 wrote
27). Moving one interior sample writes six (base4 wrote 28). These are emulator
tile counts in both resolution modes. RF acquisition and physical LCD timing
remain part of the bench test.

## Build and verify

Use Python 3.9+, Arm GNU Toolchain 14.2.Rel1 and STM32CubeF1 v1.8.0
(commit `441b2cbdc25aa50437a59c4bffe22b88e78942c9`). Pass the toolchain's `bin` path when it is outside PATH.

```powershell
git clone --branch v1.8.0 --depth 1 https://github.com/STMicroelectronics/STM32CubeF1.git ../STM32CubeF1
python tools/build.py --sdk ../STM32CubeF1 --toolchain <bin>
python tools/build.py --sdk ../STM32CubeF1 --toolchain <bin> --read-only-storage --output build/readonly
```

The regular image in `build/update.bin` supports settings and calibration
writes. The diagnostic build allows reads and rejects writes. Both builds
check the vectors and fit within the original application slot
`0x08010000–0x08037FFF`. Internal storage uses one settings page at
`0x08075000` and seven `0x1800`-byte slots starting at `0x08075800`.
Records use magic `0x4e460201` and are specific to this firmware family.

Use `--test-hooks` for simulated flash writes so the linker retains the functions the emulator intercepts. Omit this option for release images.

The storage tests execute the linked Thumb code under Unicorn with simulated
flash operations. Install `unicorn` and `pyelftools` in your test environment.

```powershell
python tools/test_redraw.py build/nanovna-f.elf
python tools/test_display.py build/nanovna-f.elf
python tools/test_traces.py build/nanovna-f.elf
python tools/build.py --sdk ../STM32CubeF1 --test-hooks --output build/hooks
python tools/test_auto_cal.py build/hooks/nanovna-f.elf
python tools/test_storage.py build/hooks/nanovna-f.elf
python tools/test_storage.py build/readonly/nanovna-f.elf --read-only
git diff --check
```

The tests cover seven slots, RAM reset and recall, saving over a recalled slot,
unlock/erase/program failures, read-back corruption, neighboring slot isolation,
clear-all and the read-only build. Synthetic trace tests cover 50 Ω impedance,
phase wrapping, undefined delay, directional extrema, tracking and record
compatibility. The writable image is 140,272 bytes. Static data and BSS occupy
44,192 bytes, leaving 21,352 bytes between the end of
BSS and the initial stack pointer. Stack high-water marks and physical flash
writes still need hardware checks.

## HW3.1 receiver evidence

On the HW3.1 test unit, base8 returned 101 pairs of NaNs on each channel, twice, with S11 SWR selected and calibration inactive. Direct gamma measurements on both mux inputs at 14 MHz also returned NaNs. The gamma command waits for fresh audio DMA callbacks. Acquisition returned to sweep mode afterward.

The reference is the HW2.3/HW3.1 application inside Deepelec's v1.0.5 ZIP, SHA256 `3c912b08260764c5336a6f5fe421802f555d383732502586391e4139b8b91823`, loaded at 0x08010000.

| Function | Stock binary evidence | Comparison |
|---|---|---|
| Codec reset and control | 0x08024704 pulses PB11. 0x080246dc writes to address 0x18. 0x0801e068 drives PB8 (SCL) and PB9 (SDA) with delays between edges. | The inherited pin assignments match. The inherited empty delay loop can disappear under optimization. Base9 retains explicit NOPs. |
| Codec startup | 0x08024704 applies 89 register/value pairs at 0x08029042, then four at 0x0802903a. | Base9 reproduces the stock coefficients and ADC control value 0xc2. It then selects page zero for compatibility with local register readers. Emulation compared both linked binaries with all 93 pairs. |
| Input selection | 0x0802434c calls the mux with 0, 0x080243d4 with 1. The helper at 0x08024750 writes page-1 registers 0x37–0x39 as 04 00 04 or 40 00 10. Left reference routing is 0x34=0x10 and 0x36=0x10. | Consistent with the inherited reflection/transmission selection. Base9 writes the middle register explicitly. Physical RF continuity remains a bench check. |
| Audio bus | 0x0801f31a configures SPI2 as master receiver, Philips I2S, 16-bit, MCLK enabled, nominal 48 kHz. 0x08012a3c uses PB12/13, PB15 and PC6 with DMA1 channel 4. | Matches the local firmware configuration. Actual clock frequency and sampled signal still require measurement. |
| RF clock | 0x08023ae4 walks a Si5351 setup table at 0x08029023. Register 183 receives 0x40. Band transitions write output mask 0xf8 at 0x08023d18. Stock also selects frequency-dependent gain tables. | The inherited driver writes 0x80 and 0xfc respectively and uses its own gain schedule. These differences are documented for follow-up. Base9 isolates the codec and I2C timing changes. |

Use `rfdiag` twice to compare completed sweep and DMA counts, chip acknowledgments, ADC power, synthesizer output mask, and the last block's reference and signal ranges. Repeat `data 0` and `data 1` before evaluating the plot.

## Stock v1.0.5 parity

The [Deepelec menu guide](https://www.deepelec.com/files/vna101/DeepVNA_101_Quick_start_guide_Firmware_1.0.5_20221028_EN.pdf)
and English strings in the supplied HW2.3/HW3.1 stock application establish
these stock features. Addresses below are binary offsets and identify text
evidence, which by itself does not establish the stock algorithms.

| Area | Stock evidence | Development status |
| --- | --- | --- |
| Save/recall and CONFIG | Guide shows slots 0–6. Binary strings at `0x229f0`, `0x22a80` and `0x23168–0x23194` identify SAVE, RECALL, SAVE CONFIG, TOUCH CAL, VERSION, BRIGHTNESS and TOUCH TEST. | Seven slots, touch calibration, settings save, version and five brightness presets in the menus. USB accepts 1–100%. Touch test is accessible in CONFIG and by USB. |
| Trace formats | Type selector at `0x18a51` includes real, imag, R, X, Z and Q. | All six formats and group delay are available. DELAY displays ns and takes the local phase slope. Phase changes of 180° or more between adjacent samples are ambiguous. |
| Markers and transforms | L/C match output at `0x89bb`, menu entry at `0x23040` and transform command help at `0xa390`. | Maximum/minimum, left/right, tracking, frequency delta and five Smith readout modes are implemented. L/C matching and time-domain controls remain open. |
| Sweep and RF | Scan help and 301-point limit at `0x9e57` and `0x9eb0`; bandwidth menu at `0x22d78`. | Base11 antenna mode supports 2–501 points on a uniform grid. Above 101 it uses one-port acquisition and packed SOL calibration. Stock point counts, bandwidth, power settings and HW3.1 RF gain/accuracy remain open. Revisit RAM and slot layout before increasing points. |
| Capture and files | USB capture command at `0x226a0`; S1P/S2P paths at `0x1424f` and `0x14270`. | Screenshot, Touchstone export and file listing remain open. |

English is the only UI language, and the Hanzi font and renderer were removed.
The existing English font remains in use. The shared guide's RTC SET entry
applies to the DeepVNA 101. Remaining CONFIG work includes checking stock beep, frequency display and
threshold controls.

## Windows USB probe

With the unit connected in normal operation and NanoVNA Saver closed, run
`./tools/Probe-NanoVna.ps1` or supply `-Port <verified COM port>`.
`-Calibration` records the active frequency grid and exposed coefficients.
See [CALIBRATION-RECOVERY.md](CALIBRATION-RECOVERY.md) for optional backup
details and [HARDWARE-TEST.md](HARDWARE-TEST.md) for bench checks.
