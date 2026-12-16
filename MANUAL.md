# NanoVNA-F operating manual

**Base14.73** · [Installation and recovery for HW3.1](README.md#installation) · [HW3.2 guide](HW3.2.md)

The [SWR Analyzer example](#swr-analyzer) is a USB capture from HW3.1 running base14.35. The master calibration confirmation is a USB capture from HW3.1 running base14.73. Other illustrations use simulated data. Earlier illustrations may differ in small details.

[User interface](#user-interface) · [Style menu](#style-menu) · [Sweep setup](#sweep-setup) · [Calibration](#calibration) · [Markers](#markers) · [SWR](#swr-analyzer) · [Smith](#smith-s11) · [Transmission](#transmission-s21) · [Signal generator](#signal-generator) · [LCR](#lcr-meter) · [Saved traces](#save-and-retrieve-trace-data) · [HW3.2 clock](#date-and-time-on-hw32) · [Miscellany](#miscellany) · [USB drive](#mounted-drive-layout) · [Screenshots](#screenshots)

## Quick start

1. Check the board revision and open **System > Version** on the SWR screen. The HW3.2 builds have a `-hw32` suffix. The suffix identifies the firmware loaded on the unit. Check the physical board separately.
2. Tap the title to choose a mode. For an antenna, choose **SWR Analyzer** and use Port 1. For a filter, choose **Transmission** and connect the filter between Port 1 and Port 2 after calibration.
3. Tap the horizontal axis to set the [range](#sweep-setup). Use **Sweep > Sampling** to choose the number of points. If upgrading from base14.50 or earlier, [recalibrate](#calibration) because the tuning and gain settings have changed.
4. Wait for a complete sweep. Open **Markers** to find a dip or peak. To keep the result, use **Sweep > Save Trace**. To inspect the file later, open **Sweep > Load Trace**.

## User interface

Tap the chart with a fingertip or a blunt stylus. **Tap the title to change modes. Tap an empty part of the chart to change settings in the current mode.** The main menu also opens with a short press of the middle physical button.

![SWR screen showing reference A visible, reference B hidden, two automatic tags and a selected manual marker](docs/images/touch-map.png)

### Where to tap

The example above has two references and three markers. Some shortcuts only appear after you capture a reference or enable markers.

| Screen area | Tap here | What happens |
| --- | --- | --- |
| Top left | **SWR Analyzer**, **Smith Chart**, **Transmission** or a source title | Opens **Mode**. Choose **Utilities** for the signal generator and the LCR meter. |
| Top centre | Battery icon | Opens **Version** with voltage, firmware, timing and free space. |
| Top right, SWR only | **– A** or **– B** | Toggles that reference. In the example A is visible as a dotted line. B is grey and hidden. Tapping B shows it again. |
| Far top right | ⏸ or ▶ button | Pauses or resumes a measurement. **RUNNING** is green and **PAUSED** blinks red. Tap the icon, not the status text. In Signal Generator the button starts or stops RF output. |
| Left edge, SWR only | Vertical scale numbers | Opens **SWR Scale**. Choose a preset or enter custom limits. |
| Plot | A coloured marker tag | Selects the marker for the readout. Drag a solid manual tag to move it. An outlined automatic tag stays under automatic control. |
| Plot | Unoccupied chart space | Opens the current mode’s main menu. Tap **Style** for [display options](#style-menu). |
| Below the plot | Frequency tick labels or **Frequency (MHz)** | Opens **Range** directly. To change point count, use **Sweep → Sampling** instead. |
| Bottom left | Active marker readout, e.g. **M3 12.500 000 MHz** | Opens the [marker list](#markers). |
| Bottom right | **Hide tags** or **Show tags** | Hides or restores the chart tags without clearing the markers. This button appears when markers exist. |
| Far bottom right | **Markers** | Opens the marker list even if every marker is off. Tap an enabled row to select it without leaving the list. |

If a marker covers an axis shortcut, tap **Hide tags**, then tap the axis. Band names, shading, the point count and the run status are indicators. Use **Range → Bands** to select a band.

### Menus and physical buttons

- **Back** moves up one level. When you open a menu directly from the chart, **Back** returns straight to the chart. For example, tap the frequency scale, then **Back** to return without going through Sweep.
- **Close** or a tap on unused space outside the menu dismisses it. Many choices keep the menu open so you can adjust another setting.
- **Up / down** move through menu choices and wrap at the ends. On the chart, they move the selected manual marker one sample at a time.
- **Middle button** selects the highlighted item. Hold it for about half a second to [save a screenshot](#screenshots) from a normal chart or menu.

**HW3.2 controls.** Turn the rotary encoder to move the selection and press the centre switch to choose an item. The menu direction correction leaves marker movement in its original direction.

### Entering numbers

![Start-frequency keypad with unit buttons, arrows, delete and cancel](docs/images/touch-keypad.png)

The first digit replaces the displayed value. For 14.175 MHz, enter **14.175** and tap **MHz**. Use **OK Hz** for a frequency in hertz or **OK** for a point count. The unit button commits the entry immediately. No second Apply step is needed.

Use **▲ / ▼** to adjust the number or **Del** to remove a digit. For example, type **14.175** and tap ▲ once to get **14.176** before choosing MHz. Tap **Cancel** or outside the keypad to discard the entry and stay in the menu you opened it from.

## Style menu

Tap an empty part of a measurement screen and choose **Style**. The available controls depend on the chart. Changes appear immediately. Use **Back** to return. The regular firmware saves the settings automatically.

| SWR Analyzer | Smith S11 | Transmission S21 |
| --- | --- | --- |
| ![SWR Style menu with Ham Bands and Marker Info](docs/images/style-swr.png) | ![Smith Style menu with Touch Test and Marker Info](docs/images/style-smith.png) | ![Transmission Style menu](docs/images/style-s21.png) |
| Line type, SWR scale, theme, ham bands and marker info | Line type, theme, touch test and marker info | Line type, theme, ham bands and marker info |

**Marker Info** adds a [table of readings](#markers) to the landscape chart. **Ham Bands** includes 30 m, 17 m and 12 m. These bands no longer have a separate switch.

### Themes

Choose **Style → Theme** and tap a palette. Dark uses a pure black background from base14.68 onwards. The examples below show the same sweep in all four themes on earlier firmware. The theme carries over when you switch modes. To change the backlight independently, use **SWR Analyzer → System → Config → LCD Brightness**.

| Dark | Light |
| --- | --- |
| ![Dark theme with a gold trace on a dark background](docs/images/theme-dark.png) | ![Light theme with a dark trace on warm grey](docs/images/theme-light.png) |
| **Slate** | **Amber** |
| ![Slate theme with a cyan trace](docs/images/theme-slate.png) | ![Amber theme with a gold trace and warm grid](docs/images/theme-amber.png) |

### Line type and SWR scale

| **Style → Line Type** | **Style → SWR Scale** |
| --- | --- |
| ![Sinc and 2 Pixels selected together](docs/images/style-line.png) | ![SWR scale with 1 to 5 selected](docs/images/style-scale.png) |

**Line Type** has two independent choices. First choose **Linear** to connect samples directly, or **Sinc** on SWR and **Smooth** on Smith or Transmission for a smoother curve. Then choose **1 Pixel** for a fine line or **2 Pixels** for a heavier trace. The example has both **Sinc** and **2 Pixels** selected. Smoothing affects the drawing only. Increase the point count to measure more detail.

**SWR Scale** changes the visible vertical range. **Auto** chooses an upper limit of 2, 4, 10 or 20 from the sweep. A fixed preset such as **1–5** keeps the same scale while you adjust an antenna. For a closer look, choose **Custom → Upper** and **Lower**. Limits run from 1.0 to 99.9 in tenths, and Lower must stay below Upper. If a peak is clipped, increase Upper or switch back to Auto.

### Linear vs Sinc and Smooth

Each pair below uses the **same 11 simulated samples**, axis limits and two-pixel line width. We deliberately used few points to make the drawing differences easy to see. Tap a screenshot to inspect it at full size.

| SWR · Linear | SWR · Sinc |
| --- | --- |
| ![Straight segments meet at M3 in the first SWR dip](docs/images/line-swr-linear.png) | ![Sinc rounds the two dips and the peak between them](docs/images/line-swr-sinc.png) |

Look at the first dip. **Linear** joins adjacent readings with straight segments. **Sinc** uses nearby complex reflection samples to estimate the curve between readings. M3 still reads **1.22 at 14.105 MHz** in both views. An interpolated minimum can appear between samples. Narrow the sweep and measure more points before treating it as a real dip.

| Smith · Linear | Smith · Smooth |
| --- | --- |
| ![Smith trace with straight chords around the left side of the loop](docs/images/line-smith-linear.png) | ![Smith trace with intermediate vertices rounding the bend near M3](docs/images/line-smith-smooth.png) |

On the Smith chart, compare the bends above and below M3. **Smooth** adds an intermediate point along each segment using its neighbours. The impedance at the marker is unchanged.

| Transmission · Linear | Transmission · Smooth |
| --- | --- |
| ![Linear filter response with straight slopes below the passband](docs/images/line-s21-linear.png) | ![Smooth filter response showing rounded steps on the same slopes](docs/images/line-s21-smooth.png) |

On Transmission, **Smooth** flattens the line as it approaches each sample. With widely spaced points this can make a steady slope look stepped, as shown here. Switch to **Linear** to check the slope or increase **Sweep → Sampling → Points** to resolve it.

To compare on the instrument, pause a completed sweep, open **Style → Line Type** and alternate between the two options. Leave the width unchanged. Resume when you are ready to take fresh readings.

### Band highlights

On SWR and Transmission, tap **Style → Ham Bands** to show or hide the 160, 80, 40, 30, 20, 17, 15, 12, 10, 6 and 2 m bands and the 70 cm band. Zoom in using **Range** if a band is too narrow to see.

Highlighting leaves the sweep endpoints unchanged. To change the sweep itself, choose **Sweep → Range → Bands**.

### Smith touch test

Use **Style → Touch Test** to check where a press registers. Press the **physical middle button** to exit. If touches land in the wrong place, use **SWR Analyzer → System → Config → Touch Cal**.

## Sweep setup

1. Open **Sweep → Range**. Choose **Start** and **Stop**, or **Centre** and **Span**. Centre moves the sweep while retaining its width. Span changes the width around the current centre.
2. For a shortcut, open **Range → Bands** and tap **80 m**, **40 m**, **20 m**, **10 m**, **2 m**, **70 cm** or **HF 1–30 MHz**. A single tap applies the preset. **Max Range** selects the full range of the mode.
3. Open **Sweep → Sampling**. Choose **Points** to keep both endpoints, or **Step** to keep a particular frequency interval. Check the resulting stop frequency before returning to the chart.

| Sweep menu | Sampling limits |
| --- | --- |
| ![Sweep menu showing Range, Sampling, Markers, Save Trace and Load Trace](docs/images/sweep.png) | ![Sampling a 20 m sweep at 3500 Hz intervals with limits of 501 points and 2700 MHz](docs/images/sampling.png) |

**Points** includes the start and stop. For 14.000–14.350 MHz, 101 points give 100 intervals of 3.5 kHz. With 501 points the interval becomes 700 Hz. **Step** uses only whole intervals and lowers Stop if the requested spacing needs too many points. For example, 500 Hz steps over that range would need 701 points. With a 501-point limit, the sweep ends at 14.250 MHz.

| Mode | Frequency limits | Points |
| --- | --- | --- |
| SWR Analyzer and Smith S11 | 10 kHz–2.7 GHz | 2–501 |
| Transmission S21 | 10 kHz–2.7 GHz | 2–101 |
| Signal Generator | 10 kHz–270 MHz | One frequency |

**Experimental range since base14.51.** Use **Range > Max Range** to try the full sweep. Existing saved sweeps keep their limits. Earlier builds covered 50 kHz to 1 GHz in analyzer modes. Recalibrate over the range you intend to measure because the clock and gain settings have changed. Check a known standard before relying on the result, especially above 1.5 GHz.

The HW3.1 stock 1.0.5 tuning plan changes transmit harmonics above 280, 840, 1400, 1960 and 2520 MHz. Above 1400 MHz the synthesizer rounds down to multiples of 252 Hz, then 396 Hz above 1960 MHz and 528 Hz above 2520 MHz. Markers and exported data retain the requested grid. Very small steps can therefore repeat the same physical frequency.

**Est. acquisition** is an estimate for a sweep. Display updates and USB transfers can add time. Tap the battery to compare acquisition and chart redraw times. After changing the range, wait for the first complete sweep before capturing a reference or looking for automatic markers.

## Calibration

Choose the final range, point count, cables and adapters first. Attach the standards where the antenna or component will connect. Keep the same cables and adapters in place during measurements.

Open **System → Cal** in SWR Analyzer, or **Cal** directly in Smith or Transmission. If you need the existing calibration, use **Save Slot** before starting over. Use **Reset** to clear the working correction for a fresh calibration, then open **Calibrate**.

![Short calibration prompt with an arrow to Port 1 and a CAL button](docs/images/calibrate.png)

Choose each step, follow its picture and press **Cal** once the standard is fitted. Wait for acceptance before changing the connection.

| Step | Connection |
| --- | --- |
| **Open** | Leave the Port 1 measurement end open. |
| **Short** | Fit the short standard there. |
| **Load** | Fit a 50 Ω load there. |
| **Isolation** · Transmission | Terminate both ports separately with 50 Ω loads. |
| **Thru** · Transmission | Remove the loads and join the two measurement ends directly. |

For SWR and Smith, complete Open, Short and Load. For Transmission, also complete Isolation and Thru. Above 101 points only the one-port steps are available.

### Checking the standards

Both guided calibration and **LCR > Fixture Cal** take three quick readings on Port 1 at 1 MHz. This check is independent of the sweep range or meter frequency. The instrument uses the selected frequencies for the calibration itself.

![Warning for a stable load reading outside the usual range](docs/images/cal-warning.png)

- **Retry** measures again. Check the connection and the standard first.
- **Accept Anyway** is available only for a stable, plausible reading outside the usual range. Use it only if you have verified the standard. The instrument measures again and checks the new reading before accepting it. This decision applies once.
- **Back** cancels the attempt and keeps the previous captures.

The instrument compares each new standard with the others in the same set, in any order. Open and Short must point in opposing directions. The magnitude of the Load reflection must be less than half that of both Open and Short. Conflicting standards, obvious mix-ups and unstable readings cannot be overridden. If a conflict persists, recheck the earlier standards too. These checks cannot identify every incorrect connection.

### Applying and saving sweep calibration

- The guide applies correction automatically when all required steps are accepted, in any order. Look for **Correction on** on the summary page. Only builds before base14.53 require **Use Cal** after a complete calibration.
- **Correction partial** means the required steps are incomplete for this mode. Check the step list and the correction state. **Correction** switches the computed correction on or off.
- **Save Slot → Save 0–6** stores a reusable calibration. Choose an expendable slot. **Load Slot** recalls one. Check the range, point count and correction after recall or restart. The age display may be unknown after a restart.
- Recalibrate after changing the measurement setup. A saved reference and the [LCR fixture calibration](#fixture-calibration) serve different purposes.

### Auto Cal

**Cal > Auto Cal** selects the source of correction. The instrument remembers this choice. Choosing a source applies it to your current sweep. It is checked again when you change the range, band, step or point count. Your sweep and marker settings stay in place.

| Choice | Behaviour |
| --- | --- |
| **Slots** (default) | Select the best compatible saved slot. If none covers the whole sweep, the screen shows **UNCAL**. |
| **Master** | Use `FILE/MASTER.CAL` for SWR and Smith, even when an exact slot exists. Transmission continues to use two-port slots. |
| **Off** | Stop automatic selection. Keep the current correction until you change the grid. Use **Correction** to switch it off immediately. |

| Calibration with Master active | Auto Cal source selection |
| --- | --- |
| ![Calibration menu showing Master](docs/images/menu_cal.png) | ![Auto Cal with Master selected](docs/images/cal_sources.png) |

- **CAL 2** in green means slot 2 matches every frequency in the sweep. **CAL** without a number means correction is active without an identified slot, for example after a fresh calibration.
- **CAL MASTER** in amber means correction is derived from the master file.
- **CAL 3 INT** in amber means the instrument used slot 3 to calculate coefficients for a different grid. Extra sweep points do not add measurements to the original calibration.
- **UNCAL** in red means correction is off. Check that a complete saved calibration covers the entire requested range.

In **Slots** mode, Auto Cal checks slots 0 to 6. It prefers an exact grid, then the smallest frequency spacing among slots covering the whole range. A tie goes to the lower slot number. SWR and Smith require Open, Short and Load. Transmission also requires Isolation and Thru. Auto Cal skips previously interpolated copies and never extends a calibration beyond its endpoints.

**Load Slot** still recalls the saved range and point count. Turn Auto Cal off if your slots use different cables or fixtures. The instrument cannot detect which setup is connected. With Auto Cal off, changing the grid clears the working correction. Use **Load Slot** or recalibrate. The LCR fixture presets stay independent.

### Create and install a master calibration

Use the same instrument, leads and reference plane that you will use for measurement. The file belongs to that setup. The firmware cannot identify a different cable or instrument from the file. Finish or save any local calibration before selecting a different source.

#### On the instrument

1. In **SWR Analyzer**, choose **System > Cal > Create Master**. In **Smith Chart**, choose **Cal > Create Master**. Each standard covers 2,204 frequencies from 10 kHz to 2.7 GHz regardless of the current sweep. Allow about 64 KiB of free disk space for the work files. Back up an existing `FILE/MASTER.CAL` first if you want to keep a copy.
2. Leave Port 1 open and press **Cal**. Wait for the progress bar to finish before changing the connection.
3. When **Short** appears, fit the short and press **Cal** again. At **Load**, fit the 50 ohm load and press **Cal**. If a standard fails a check, correct the connection and retry that step.
4. Wait for **Master saved and applied**. The instrument checks the completed file, replaces the old master and selects **Auto Cal > Master**. Your seven slots stay intact. Check **CAL MASTER** on the chart and verify a known standard. Select **Auto Cal > Slots** to return to the saved sets.

| First step | Successful calibration on HW3.1 |
| --- | --- |
| ![Open Port 1 prompt](docs/images/menu_cal_step.png) | ![All three standards captured with Master saved and applied](docs/images/master_complete.png) |

Press the physical middle button to stop a pass. Press **Cal** to retry or **Back** to discard the draft. Keep power connected while saving. The instrument reserves `FILE/MCAL1.TMP` and `FILE/MCAL2.TMP` for the draft and `FILE/MCAL.BAK` for recovery during replacement. If power is interrupted, restart the procedure from Open. An existing valid master remains usable without recalibration.

#### Averaging by frequency

The instrument tunes once at each frequency and averages the complex readings before solving for calibration coefficients. Each standard uses the same schedule. The extra measurements take place during **Create Master**. Normal sweeps keep their base14.72 timing.

| Frequency | On-device master | Live S11 and desktop master via USB |
| --- | ---: | ---: |
| Through 1.40 GHz | 1 | 1 |
| Above 1.40 through 1.96 GHz | 2 | 2 |
| Above 1.96 through 2.52 GHz | 8 | 4 |
| Above 2.52 through 2.70 GHz | 16 | 4 |

#### With a computer

1. Connect the instrument in normal USB mode and select SWR Analyzer. Close Studio and any other serial program. Use Python 3 with pyserial installed.
2. From the project directory, run `python tools/master_cal.py COM10` in a terminal. Substitute your own serial port. Archive an older local `MASTER.CAL` first. The tool refuses to overwrite it.
3. Follow the prompts for OPEN, SHORT and a 50 ohm LOAD on Port 1. Leave each standard attached until the next prompt. The utility temporarily pauses the local sweep and saves the result on the computer.
4. Start the instrument in bootloader mode by holding the middle button while powering up. Back up any existing master file. Copy the new file to **FILE/MASTER.CAL** on the mounted drive. Keep its name and leave the firmware update file alone.
5. Safely eject the drive and restart. Choose **Cal > Auto Cal > Master** and check for **CAL MASTER**. Confirm the result on a known standard. Choose **Slots** to return to the seven saved sets.

If selection reports **Check FILE/MASTER.CAL**, the previous source stays in effect. If an active master file disappears or fails validation on restart or a grid change, correction is disabled. Replace the file and select **Master** again. A manual slot recall or fresh calibration can override automatic selection for the current sweep.

The 2,204-point grid uses steps of 10 kHz up to 1 MHz, 250 kHz to 30 MHz, 2 MHz to 300 MHz, 5 MHz to 1 GHz and 1 MHz to 2.7 GHz, with extra samples at hardware transitions. The file uses 35,280 bytes. In bench tests on one HW3.1, repeatability deteriorated above 1.96 GHz even with direct calibration. Check critical results against known standards and use a local calibration when appropriate.


## Markers

Tap **Markers** or choose **Sweep → Markers**. There are eight colour-coded slots, M1–M8. Tap a row or tag to select it. The active readout follows that marker. Selection alone leaves its type unchanged.

**EDGE** beside the bottom readout means the selected marker uses the first or last sample of the sweep. To check whether a dip or peak continues beyond the chart, extend the range on that side. A fixed marker keeps its requested frequency even when the nearest sample is at the edge.

![Two outlined automatic dip tags and one solid manual tag on a simulated 20 m antenna sweep](docs/images/tags.png)

![Marker list showing the matching frequencies, types, SWR values and unused slots](docs/images/markers.png)

M1 and M2 track dips at 14.105 and 14.2555 MHz. M3 stays at 14.175 MHz. The purple bar marks M3 as the selected row. Tap **Type** to change its behaviour or **Sets** to save the setup.

| Type with M3 selected | Three empty preset slots |
| --- | --- |
| ![Type menu offers Auto M3 for the selected fixed marker](docs/images/type.png) | ![Marker sets showing three Save buttons and greyed-out Load buttons](docs/images/sets.png) |

In the left example, **Auto M3** is the action available for M3. Its current type is **Fixed**, shown in the list. The **Dips**, **Peaks** and **Both** choices apply to all automatic markers.

| Task | How to do it |
| --- | --- |
| Track minima or maxima | Choose **Type → Dips**, **Peaks** or **Both**, then **Auto Count → 1–8**. The search applies to all automatic markers. Choosing a type while the count is off starts one automatic marker. |
| Set a fixed frequency | Choose **Manual →** an unused slot, enter an in-range frequency and tap its unit. The frequency stays exactly as entered or loaded. A **~** before a finite reading means it comes from the nearest sweep point. Narrow the sweep or increase the point count to bring samples closer together. |
| Move a manual marker | Drag its solid tag, or choose **Manual → M3 → Frequency** to edit M3 precisely. The physical arrows move a selected manual marker one sample at a time. On Smith, drag along the trace. |
| Freeze an automatic result | In **Type**, tap the M1 row and choose **Manual M1**. You can also use **Manual → Pin M1**. The outlined tag becomes solid and you can drag it. The automatic count drops by one. |
| Restore automatic tracking | In **Type**, tap the M1 row and choose **Auto M1**. The next search can move it to a different frequency. |
| Step through nearby features | Select a manual marker, then use **Find → Prev Dip**, **Next Dip**, **Prev Peak** or **Next Peak**. Pin an automatic marker first. |
| Hide clutter | **Hide tags** hides the chart labels while retaining the markers. **Show tags** brings them back. |
| Remove markers | **Delete → M1** removes one slot. **Auto Count → Off** leaves manual markers. **All Off** clears both kinds. |
| Reuse a setup | **Sets → Save 1**, **Save 2** or **Save 3** stores the current setup. **Load** replaces the current markers with the chosen set. |

A manual marker shows **Manual dip** or **Manual peak** when its nearest sample is a local minimum or maximum. Elsewhere it shows **Fixed**. The label can change as the trace moves while the marker frequency stays fixed.

Turn on **Style > Marker Info** for a compact table in the upper right of the landscape chart. Live and reference traces draw over the table so you can follow the curve through the text. Each row uses the marker colour and shows the marker number, frequency in MHz rounded to the nearest kHz, and SWR, reflection magnitude (Smith), or the selected transmission reading. A tilde marks the nearest sweep sample. Select a tag for the full frequency in the footer. **Hide tags** temporarily hides the table too.

![Optional compact marker table with eight colour-coded readings on a simulated SWR sweep](docs/images/marker-info.png)

Automatic tags cannot be dragged. The search favours distinct valleys and crests, so fewer than the requested number may qualify. Each unmatched automatic marker shows **Searching** in the frequency column until a sweep finds a match. **Off** means the slot is unused. Manual markers also occupy slots. On Smith the search uses reflection magnitude, and on Transmission it uses the selected view.

A set stores manual frequencies and automatic search settings. It does not store the measured trace. When loading a set, manual frequencies outside the current range are skipped. Restore the original range and load the set again to recover them. Automatic positions are found again from new data.

### Export or import a marker set over USB

USB transfers work with the three saved presets. To export the markers on the chart, first choose **Markers > Sets > Save 1**, **Save 2** or **Save 3**. Connect the instrument in normal operating mode and close any application using its serial port.

From the firmware source folder, run the following commands with Python 3 and pyserial. Substitute your port for `COM10`. This example exports preset 1 and imports it into preset 3.

```shell
python -m pip install pyserial
python tools/marker_sets.py export 1 antenna.json --port COM10
python tools/marker_sets.py import 3 antenna.json --port COM10
```

Use a new filename for each export. The JSON file lists M1 through M8 in order. Each manual pin has a frequency in Hz, and a null entry means the slot has no manual pin. The file also contains the automatic search type, requested count and excluded slots. Each set holds up to eight markers. Import replaces the destination preset and verifies it by reading it back. If the Sets page is open, the corresponding Load button becomes available as soon as a valid set is written. Choose **Markers > Sets > Load 3** when you want to apply it to the chart.

## SWR Analyzer

![Live 501-point SWR sweep captured on HW3.1](docs/images/swr.png)

This hardware capture spans 50 kHz to 1 GHz. To try the wider experimental range, choose **Sweep > Range > Max Range** and recalibrate.

**Mode → SWR Analyzer** measures reflection at **Port 1**. Use it to find the frequency where an antenna presents the best match to 50 Ω. A lower SWR is a closer match. SWR alone cannot tell you how efficiently the antenna radiates.

1. Choose the band or range and point count. [Calibrate](#calibration) at the end of the feed line you want to use as the measurement plane.
2. Connect the antenna. Keep nearby objects and your hand clear while comparing sweeps.
3. Choose **Markers → Type → Dips**, then set **Auto Count**. For a multiband antenna start with two or three. Narrow the range around a dip for more detail.
4. Tap the left scale or open **Style → SWR Scale**. Choose **Auto**, a preset upper limit of 2, 4, 5, 10 or 20, or **Custom → Lower / Upper**. A clipped trace can be above the displayed limit. Increase the upper limit to see it again.

### Compare antenna adjustments

![Reference A showing its frequency range, visibility and unsaved status](docs/images/reference.png)

1. Wait for a complete sweep, then open **Reference → Ref A → Capture**. The current curve becomes the comparison trace. **Trace not saved** means the capture is still temporary.
2. Tap **Save** to retain it across restarts. A new capture replaces the working copy in that slot. Use **Ref B** for a second comparison.
3. Adjust the antenna and watch the live line against the reference. Use **Colour** to cycle the reference colour. Tap **Hide** or **Show**, or tap the **A** or **B** legend at the top of the chart. Grey means hidden.
4. An asterisk indicates that the calibration status differs from the live sweep. For the most useful comparison, keep the same calibration, cables and frequency range. **Delete** clears the slot.

If Capture is unavailable, let a complete sweep finish on the current range. **Sweep → Save Trace** creates a separate measurement file for a computer. It does not fill a reference slot.

## Smith S11

**Mode → Smith S11** uses the same Port 1 reflection measurement as SWR and shows impedance as **R + jX** in ohms. Use **Sweep** for range, sampling, markers and trace files. There is no SWR scale or reference overlay here.

![Smith chart with M3 at 14.175 MHz, reading 55.3 ohms and zero reactance](docs/images/smith.png)

- The centre is **50 + j0 Ω**. The horizontal line represents zero reactance. A crossing can still be a poor match if the resistance is far from 50 Ω.
- The upper half is inductive, the lower half capacitive. Short is on the left and open on the right.
- Place a manual marker at the frequency of interest. Here M3 shows 55.3 Ω with nearly zero reactance. To identify the best match automatically, search for a dip in reflection magnitude.

Smith uses the 800 × 480 landscape display. Older portrait sessions reopen in landscape. Choose **Style → Marker Info** for a compact table or [Touch Test](#smith-touch-test) to check the touchscreen.

## Transmission S21

**Mode → Transmission S21** sweeps a signal from **Port 1** and measures what arrives at **Port 2**. Use it to check a passive filter, cable or attenuator.

![Simulated filter with a minus 0.44 dB reading at 14.175 MHz](docs/images/transmission.png)

1. Set **Sweep → Range** around the passband and choose up to 101 points. Complete the [transmission calibration](#calibration).
2. Connect Port 1 to the filter input and the filter output to Port 2.
3. Choose **View → Log Mag** for magnitude in dB or **Phase** for phase in degrees. A reading of −0.44 dB in the example means approximately 0.44 dB of insertion loss relative to the reference.
4. Use manual markers to compare the centre and band edges. Automatic peaks can locate passbands, and dips can locate notches.

### Zero against a through connection

Connect the test cables directly together. After a complete sweep choose **Reference → Save Trace** to store the single transmission baseline. Insert the device under test, then choose **Reference → Zero On**. The display subtracts the saved magnitude in dB or the saved phase at each frequency. **Zero Off** restores the absolute display with the matching baseline overlaid.

Zero requires the same start, stop, point count and calibration status. If it is unavailable, restore those settings or save a new through measurement. Keep the same physical setup. Zeroing is a relative comparison and does not replace calibration.

## Signal Generator

**Mode → Utilities → Signal Generator** supplies a continuous signal at one frequency on **Port 1**. The display calls this **Signal source**.

![Signal source set to 14 MHz with output off](docs/images/cw.png)

1. Confirm **Output Off**. Connect the intended load or test equipment and check its input limits.
2. Open **Frequency**, enter the value and tap the unit. The example uses **14 → MHz**.
3. Choose **Start Output** or tap ▶. Verify **Output On**. Stop with **Stop Output** or ⏸ before disconnecting.

The signal generator starts with output off after selection or restart. Closing a settings menu leaves the signal running. Changing mode stops the generator. An analyser or the LCR meter can then generate its own measurement signal, so changing mode does not guarantee a silent Port 1.

## LCR Meter

**Mode → Utilities → LCR Meter** estimates the series-equivalent value of a component from its Port 1 impedance. Use only **unpowered, discharged components** disconnected from the circuit.

![LCR meter with a simulated 10 microhenry inductor at 1 MHz](docs/images/lcr.png)

1. Fit a short test fixture to Port 1. Select **100 kHz**, **1 MHz**, **10 MHz** or enter a custom **Frequency**. Start at 1 MHz if unsure.
2. Perform [fixture calibration](#fixture-calibration), then connect the component. Keep leads short and in the same position.
3. Read the large value and its unit. Positive reactance indicates inductive behaviour and negative reactance capacitive behaviour. Check the series resistance, reactance and Q below it. The example shows a 10 µH inductor with 2 Ω series resistance at 1 MHz.
4. Use **Pause** to hold the reading and **Run** to resume. Check another frequency if the reading is unstable or the apparent component type changes. The display rounds to one decimal place. Read the unit alongside the value, especially when changing test frequency.

### Fixture calibration

This calibration accounts for the fixture at a single test frequency. The sweep calibration covers a frequency range. Check the **Correction** row to see which correction the meter is using.

With the meter running, open **Fixture Cal**. Leave the fixture terminals open and tap **Open**. Short the terminals and tap **Short**. Fit a known 50 Ω load at the terminals and tap **50 Ω**. Wait for each capture to be accepted. See [Checking the standards](#checking-the-standards) if a warning appears. Remove the standard before measuring a component.

The three presets have independent persistent calibrations. A complete set is saved automatically for the selected preset. Repeat for each preset you use. A custom frequency has no dedicated persistent slot. **Reset** clears the current fixture calibration. Recalibrate if the fixture changes.

### Resonance

Set the desired sweep range and sampling on the chart before opening the meter. Tap **Resonance** to scan that range for the first confirmed reactance sign change. **Rescan** repeats it. If no crossing is found, widen the range or increase the point count. Narrow the range to isolate a particular crossing. The scan uses sweep correction where available, separate from the single-frequency fixture calibration.

## Miscellany

### Display and saved settings

- See the [Style menu](#style-menu) for theme previews, trace width, smoothing, SWR limits, band highlights and the Smith touch test.
- From SWR, **System → Config** provides **LCD Brightness**, **Touch Cal** and **Touch Test**. Follow the targets during calibration. Press the physical middle button to leave the touch test. **System → Port Config** selects S11 reflection or S21 through for the trace. For the dedicated analyser screens, use **Mode**.
- **System → Version** shows the build, target, display, sweep size, acquisition and redraw times, battery, preference status and available program, RAM and file space. Only file space is available for exported traces and PNGs.
- The regular build automatically saves changed preferences, including mode, range, sampling, style and marker settings. Moving a fixed marker or tapping a chart control restarts a 1.5-second autosave timer. Allow a few seconds after the last adjustment before switching off. Analysers restart running. Signal Generator restarts with output off. If you upgrade from a saved Sweep Generator session, Signal Generator opens at the former start frequency with output off. Save reusable calibrations and SWR references explicitly.

### Date and time on HW3.2

![Simulated HW3.2 clock page with Date, Time and Set Clock buttons](docs/images/clock.png)

In SWR Analyzer, choose **System > Date/Time** to see the local date and time at menu entry. Reopen the page to refresh it. If the clock is unset, enter both fields.

1. Choose **Date**, enter eight digits in YYYYMMDD order and press **OK**. For example, 20261213 means 13 December 2026.
2. Choose **Time**, enter HHMMSS in 24-hour time and press **OK**. For example, 080705 means 08:07:05.
3. Choose **Set Clock**. Check for **Clock set**. Leaving with **Back** discards uncommitted edits. If the clock cannot be set, check the date and the RTC hardware.

The writable build uses this local clock for new traces and screenshots. Open the drive in your file manager to see each file's modification time. FAT stores seconds in two-second increments without a time zone. Setting the clock leaves earlier files unchanged. A clock without a valid date cannot provide a timestamp.

**USB clock check.** Connect in normal serial mode. Send `info` and look for `target=HW3.2 rtc=write` or `target=HW3.2 rtc=read`. Send `time` to read the local date and time. An unconfigured clock returns `UNSET`. On a writable build, `time 20261213 080705` sets the same example as the steps above. Replace both numbers with the current local date and time. Send `time` again to check the result.

Older diagnostic firmware can display the clock but cannot set it. HW3.1 has no clock menu. See [HW3.2 development notes](HW3.2.md) for USB clock commands and test status.

### Mounted drive layout

To open the USB drive, connect a USB data cable, switch the instrument off, then hold the **middle physical button** while switching it on. Release the button when the bootloader appears. Open the new removable drive. Its letter varies by computer. The normal running firmware uses USB serial instead.

Here is an example. The drive may show `file` in lowercase. It is the same folder as `FILE`.

```text
NanoVNA-F drive/
├── file/
│   ├── TR0001.S1P       SWR or Smith measurement
│   ├── TR0002.CSV       Transmission measurement
│   └── MASTER.CAL       Optional master S11 calibration
├── SCREEN/
│   └── SC0001.PNG       Screenshot saved with the middle button
├── callsign.txt         Optional call sign
└── update.bin           Only when staging a firmware update
```

| Location | What belongs there |
| --- | --- |
| **FILE** | **Sweep → Save Trace** writes numbered measurement files here. Each `.S1P` contains complex S11 and each `.CSV` contains complex S21. Use these files to analyse the measurements on a computer. Older firmware may have left other filenames here. The optional `MASTER.CAL` holds the [master calibration](#create-and-install-a-master-calibration). Keep the folder itself. |
| **SCREEN** | A long press of the middle button saves a numbered PNG of the visible display. The firmware creates this folder on the first successful save. Direct USB capture writes to the computer instead. |
| **Drive root** | Place `update.bin` here only when [installing firmware](README.md#installation). Leave it out when copying measurements or screenshots. Keep an existing `callsign.txt` if you use it. |

Copy the files you need to your computer and check the copies before deleting any originals. The firmware uses the first available number, so a deleted number can be reused. The [USB trace tool](#save-and-retrieve-trace-data) lists measurement files only. To retrieve previously saved PNGs, open **SCREEN** on the drive.

**Leave firmware-managed files alone.** You may see `PREFS0.BIN` / `PREFS1.BIN` or `SWR_A0.BIN`, `SWR_A1.BIN`, `SWR_B0.BIN` and `SWR_B1.BIN` in the root. These are alternating copies of preferences and saved SWR references. Some units store these internally, so their absence is normal. Reference A and B are independent of the exports in **FILE**. Copying the drive does not back up internal calibration slots. Leave operating-system folders such as `System Volume Information` untouched.

Safely eject the drive, then switch off and on without pressing a button to return to normal operation.

### Save and retrieve trace data

After a completed sweep choose **Sweep → Save Trace**. Files go into `FILE` with numbered names. SWR and Smith save complex S11 in 50 Ω Touchstone format, for example `TR0001.S1P`. Transmission saves frequency in Hz and real and imaginary S21 in a CSV file. These files contain measurement data. To preserve the exact appearance of the display, take a screenshot.

**View a saved measurement**

1. Choose **Sweep > Load Trace**. SWR and Smith list S1P files, so you can view the same reflection measurement in either mode. Transmission lists CSV files. Set **View** to log magnitude or phase before opening the file.
2. Tap a filename. Each page holds five matching files. A sixth file enables **Next Page**. **Prev Page** returns to the earlier files.
3. The preview opens without a selected point. Check **Range** and **Step** below the plot. A tilde (~) marks an approximate average when the span does not divide evenly into whole Hz. The vertical grid lines on SWR and Transmission show frequency in MHz.

| Choose a file | Check the saved range and spacing |
| --- | --- |
| ![S11 file browser with TR0001.S1P and inactive paging controls](docs/images/trace-files.png) | ![Saved sweep from 0.010 to 2700 MHz before selecting a point](docs/images/load-trace.png) |

4. Tap the plot. The blue cursor moves to the nearest saved sample. **Prev Pt** and **Next Pt** step through adjacent samples. The reading appears beside the filename. The Smith preview reports the magnitude of the reflection coefficient.
5. Press **Back** to return to the file list. The live range, calibration, markers and references stay unchanged.

![Selected sample at 5.409980 MHz and SWR 7.35 in the preview header](docs/images/trace-point.png)

In this example the first sample is at 10 kHz. Moving one step of 5,399,980 Hz gives the selected point at 5.409980 MHz. SWR values above 20 are clipped on the preview grid. Select a point to read its value in the header.

The viewer accepts the evenly spaced files produced by **Save Trace**. Other Touchstone and CSV layouts may be rejected. Transmission displays the saved data without subtracting the current zero reference.

Copy saved files from the bootloader drive using steps 2–4 of [Installation](README.md#installation), then safely eject and restart without staging an update. Alternatively, use the running instrument’s USB serial connection.

From the project root, install the Python dependencies once. Replace `COM10` in the examples with the actual port. Use a USB data cable and close any other application using that port.

```sh
python -m pip install pyserial Pillow
python -m serial.tools.list_ports
python tools/trace_usb.py --port COM10 info
python tools/trace_usb.py --port COM10 list
python tools/trace_usb.py --port COM10 get TR0001.S1P --output antenna.s1p
```

Use a new destination name. The download tool checks length and checksum. The `save` action creates a file on the device. To copy the current completed sweep directly to the computer use `python tools/trace_usb.py --port COM10 live sweep.s1p` or use a `.csv` name in Transmission. To remove a file **after checking your backup**, use `python tools/trace_usb.py --port COM10 delete TR0001.S1P --confirm` with the exact listed name.

### Screenshots

**Save on the NanoVNA-F**

1. Display the chart or menu you want. For a stable reading, pause the sweep first.
2. Hold the **middle physical button for about half a second**, then release. **One beep** means saved. **Two beeps** mean the save failed. Check available file space on the Version page. No popup is drawn over the image.
3. To copy images, switch off, connect USB and power on while holding the middle button. Open the bootloader drive’s **SCREEN** folder. Copy `SC0001.PNG` and any later numbered PNGs to the computer.
4. Safely eject and restart normally. No firmware file is needed to retrieve screenshots.

The shortcut works on normal displays and most menus. Numeric editors and menus with their own long-press actions can intercept it. Older read-only firmware supports direct USB capture only.

**Capture straight to a computer**

With the firmware running normally and the Python packages above installed, open the desired screen and run the following command.

```sh
python tools/capture_usb.py --port COM10 screen.png
```

Choose a fresh filename. Wait for **checksum OK** before using the controls. The command reads the current display, saves a PNG on the computer and leaves the instrument’s files and run/pause setting unchanged. A transfer can occupy the instrument for several seconds. Close a numeric editor if the command is waiting. Screenshots are 800 × 480 pixels.

**Repeated USB captures**

For a series of frames, use the tile capture tool. It requests a complete first frame, then transfers changed tiles. The example below takes five frames and writes the last one to the computer.

```sh
python tools/capture_tiles.py --port COM10 --count 5 --interval 0.5 --output last-frame.png
```

### Troubleshooting

| Symptom | What to check |
| --- | --- |
| Load Trace looks empty | Check the mode and file extension. Open S1P files in SWR or Smith and CSV files in Transmission. Check the `FILE` directory. |
| File times are missing or incorrect | On HW3.2, check **System > Date/Time** and create a new file. HW3.1 has no RTC menu. |
| A dip disappeared after changing range | Wait for a full sweep. Check **Type**, **Auto Count**, the new limits and **Show tags**. Zoom in or increase the point count. |
| A marker will not move | An outlined tag is automatic. Use **Manual → Pin** for that slot first. |
| The sweep ends earlier than requested | Check **Step** and the mode’s point limit. Set both endpoints again, then use **Points** to preserve the span. |
| A reference cannot be saved | Check that Capture succeeded, that the build supports writes and that the storage status is healthy. Keep the unit powered while a capture remains unsaved. |
| USB commands time out | Bootloader mode presents a drive. Serial commands need a normal restart, the correct port and exclusive access to it. |
| The generator is silent | Check **Output Off**, the frequency and the Port 1 connection. Start output explicitly after each mode change. |

[Back to the project and installation instructions](README.md)
