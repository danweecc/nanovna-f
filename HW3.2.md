# DeepVNA 101 HW3.2 experimental target

Base14.67 is a separate build from the HW3.1 source tree. HW3.2 is still experimental. The application origin and 160 KiB slot are based on the HW3.1 build and a comparison of the [two stock 1.0.5 images](https://www.deepelec.com/en/2022/10/31/deepvna_101_nanovna-f-1_0_5/). Verify the MCU, bootloader limit, recovery path and storage map on a physical board before installing. Do not use an HW3.2 image on HW3.1.

## Changes in base14.67

Encoder reversal now applies only to menu navigation. Check that turning down moves the menu selection down and that marker movement follows the original direction. In the writable build, move a fixed marker continuously, then wait at least two seconds before powering off. The instrument waits for 1.5 seconds of chart inactivity before saving the latest position. Turning off power before the save completes can lose the last adjustment. Please compare touch response and marker movement with the diagnostic build, both while sweeping and paused.

## Changes in base14.66

Base14.66 reversed all encoder movement. Base14.67 limits this change to menus. The centre switch and USB key commands are unchanged.

The HW3.2 battery routine follows the stock 1.0.5 code at `0x080188f8`. PA15 starts low and goes high for sampling. The code sums 100 ADC2 readings, divides by 10, multiplies by 3663 and divides by 4095 to give millivolts. It reports unavailable if conversion fails or the result is outside 2500 to 4400 mV. Compare **System > Version** against the same instrument running stock firmware. If the reading is missing, include `battery_adc` and `battery_mv` from USB `rfdiag` when reporting the issue. These changes have been tested in emulation and need confirmation on hardware.

## First hardware test

**Use at your own risk.** A wrong image or an incompatible memory layout can prevent startup or destroy calibration and settings. A diagnostic build still replaces the application firmware. It does not guarantee recovery. Keep the RF ports disconnected for the initial checks.

1. Verify that the hardware is a DeepVNA 101 HW3.2. Back up files, record your settings and obtain the original **HW3.2** image and a verified procedure to restore it. Stop if you cannot confirm the bootloader and application layout.
2. In [base14.67 release assets](https://github.com/danweecc/nanovna-f/releases/tag/v0.2.0-base14.67), select **HW3.2-diagnostic.bin** and its matching SHA-256 file. The plain `update.bin` download is for HW3.1. Verify the checksum before renaming.
3. If your board's bootloader accepts a staged `update.bin`, rename only the verified HW3.2 diagnostic image to `update.bin`. Follow your board's documented update and eject procedure. Do not copy multiple images.
4. Check display corners, touch alignment, encoder direction, centre press, brightness and USB. Confirm `info` reports `target=HW3.2 rtc=read`. Check `time` twice to see whether the seconds advance. Do not trust measurements until checked against known standards.
5. Only after checking storage addresses and recovery, repeat the procedure with **HW3.2-experimental.bin** to test saving. Confirm `target=HW3.2 rtc=write`. Check the time after a restart, then compare a saved trace and screenshot timestamp with local time.

Please [report results](https://github.com/danweecc/nanovna-f/issues) with the board revision, image filename, version, symptoms and steps to reproduce. Remove identifying details from photos and logs.

## Building

Follow the [toolchain instructions](README.md#build-from-source), then choose a separate output directory for each variant.

```sh
python tools/build.py --sdk ../STM32CubeF1 --hw32 --read-only-storage --output build/hw32-readonly
python tools/build.py --sdk ../STM32CubeF1 --hw32 --output build/hw32-writable
```

The first build disables persistent storage and clock writes and leaves the tone pin unconfigured. It can still generate RF during sweeps. Use this variant first for hardware validation.

| Target | Image bytes | Free flash bytes | Free SRAM bytes |
| --- | ---: | ---: | ---: |
| HW3.1 writable | 162,572 | 1,268 | 5,964 |
| HW3.2 writable | 162,748 | 1,092 | 6,080 |
| HW3.2 diagnostic | 155,556 | 8,284 | 6,156 |

SRAM is the linker margin after heap and main stack reservations. Runtime stack margins on HW3.2 are unknown.

## USB protocol

Send ASCII commands terminated by CR. Strip the command echo and read through the `ch> ` prompt. The target identifies the **compiled firmware**. It cannot verify the physical board.

| Command | Response |
| --- | --- |
| `version` | HW3.2 variants end in `-hw32` |
| `info` | One line gives `target=HW3.2 rtc=write`, `target=HW3.2 rtc=read` or `target=HW3.1 rtc=none` |
| `time` | HW3.2 replies with `YYYYMMDD HHMMSS` or `UNSET` |
| `time 20261213 080705` | Set local time on a writable HW3.2 build. Returns the readback or `ERR time` |

Require an explicit write capability before synchronizing. Treat older or missing identifiers as unknown. Use local civil time in the range 2000 to 2099. Send all digits including leading zeros. Allow for a sweep and up to two seconds of oscillator startup. Query again to confirm. The front panel uses [the same date and time format](MANUAL.md#date-and-time-on-experimental-hw32-builds).

## Hardware assumptions to verify

- Stock 1.0.5 initializes the RTC at 0x08015B58. The driver reads backup DR1 marker 0x32F2, binary year offset from 2000 in DR2, month in DR3 and day in DR4. It adds elapsed whole days from the RTC counter without writing back on reads. It never resets the backup domain. An explicit set uses a 32,768 Hz LSE and rejects a different configured clock source. Verify time retention across midnight and power loss, including a return to stock firmware.
- PC7 and PC9 use pull-ups and quadrature decoding. PC8 remains the push switch. Verify physical rotation direction, detents and long press. PA10 is left alone. The writable build uses PD12 for remapped TIM4 channel 1, sharing the existing 1 ms timer without changing its period. TIM2 channel 3 drives PA2 backlight.
- Verify LCD identity, touch, USB, flash and RF channels. Shared LCD transactions and codec programming in stock images suggest compatibility. Gain, calibration, battery scaling and analog performance still require measurements.

## Reproducing the simulation checks

Install pyelftools, unicorn, Pillow and pyserial. Use a new local file for the FAT16 fixture. The scripts simulate flash in memory.

```sh
python tools/blank_volume.py build/clock-test.img
python tools/test_clock32.py build/hw32-writable/nanovna-f.elf build/clock-test.img
python tools/test_clock32.py build/hw32-readonly/nanovna-f.elf build/clock-test.img
python tools/test_capture.py build/hw32-writable/nanovna-f.elf build/clock-test.img
python tools/test_trace_view.py build/hw32-writable/nanovna-f.elf
```
