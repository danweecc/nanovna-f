# HW3.1 memory review for base14.57

The writable application has 163,840 bytes of program flash and 65,536 bytes of SRAM. The bootloader, reserved flash pages and external FAT volume are outside this program budget.

| Build | Image bytes | Free flash | Free RAM |
| --- | ---: | ---: | ---: |
| base14.56 | 163,824 | 16 (0.01%) | 5,284 (8.06%) |
| base14.57 | 162,092 | 1,748 (1.07%) | 5,964 (9.10%) |

Use the length of update.bin and the ELF linker symbols `_program_free` and `_ram_free`. RAM includes reservations for a 12,288-byte FreeRTOS heap and a 2,048-byte main stack. The free figure measures unassigned SRAM. Check task stack margins separately under load on hardware.

## Changes

- Replacing the generic decimal converter initially saved 5,204 bytes of flash in isolation. The final converter uses two 400-byte work areas for the two application tasks. It supports the finite fixed and significant-digit conversions used by the firmware. Recheck buffer sizing and ownership before adding higher precision or new tasks that print floats.
- USB tile encoding reuses the 8,192-byte LCD buffer between draws, removing 3,592 bytes of dedicated scratch storage. Keep the encoder synchronous with drawing. Palette and frame history remain separate for repeat captures.
- The trace viewer keeps a separate 2,016-byte capture and uses disposable plot geometry for file validation. This preserves live data while a file is open.
- Removed the obsolete fixed-divider and offset tuning routines. The linker already discarded these functions, so removing them saved no image bytes.

## Remaining opportunities

The largest linked routines include antenna_draw (8,368 bytes), StartTask001 (5,024) and draw_menu (3,804). Each includes inlined helpers. The legacy draw_cell (2,220) still serves the fallback plot. Verify its callers before consolidating renderers. An experimental build extending link-time optimization to flash and CLI sources saved 484 bytes. Retest storage writes and USB on hardware before adopting it.

Large RAM allocations include plot geometry (4,800 bytes), current properties (4,576), two reference traces (4,064) and live samples (2,016). They retain independent state. Avoid overlapping them without proving their lifetimes. Measure stack use before shrinking the RTOS heap.

The linked ARM tests cover number formatting, trace file round trips, invalid files, USB capture, tuning, calibration, markers, hostscan and Saver. The viewer screenshot uses simulated data. On HW3.1 running base14.57, all three saved 501-point S1P files opened in SWR Analyzer. The selected readings matched spot checks against the USB downloads. The live 10 kHz to 2.7 GHz sweep remained enabled with 501 points, 4,377 ms acquisition and a 4,643 ms frame after the test.

| FreeRTOS task | Stack bytes | Minimum unused before viewing | Minimum unused after viewing |
| --- | ---: | ---: | ---: |
| Task001 (measurement and UI) | 2,048 | 944 | 912 |
| TaskCmd (USB commands) | 2,048 | 1,192 | 1,192 |
| Idle | 512 | 432 | 432 |

The USB task command reports minimum unused 32-bit words since startup. These figures cover the observed workload only. The interrupt stack is separate. No CSV was available on the unit for a Transmission test.
