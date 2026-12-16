"""Build the public NanoVNA-F application with GNU Arm Embedded."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
APP_START = 0x08010000
APP_SIZE = 0x28000

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sdk", type=Path, required=True, help="STM32CubeF1 v1.8.0 checkout")
    parser.add_argument("--toolchain", type=Path, help="directory containing arm-none-eabi-gcc")
    parser.add_argument("--output", type=Path, default=ROOT / "build")
    parser.add_argument("--read-only-storage", action="store_true", help="disable configuration/calibration writes for diagnostics")
    parser.add_argument("--hw32", action="store_true", help="DeepVNA 101 HW3.2 target")
    parser.add_argument("--test-hooks", action="store_true", help="retain ARM emulator entry points for flash, sweep and workspace tests")
    args = parser.parse_args()
    if args.hw32 and args.output == ROOT / "build":
        args.output /= "hw32"
    sdk = args.sdk.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if args.toolchain:
        env["PATH"] = str(args.toolchain.resolve(strict=True)) + os.pathsep + env["PATH"]

    target = ET.parse(ROOT / "MDK-ARM/NanoVNA-F.uvprojx").find(".//Target")
    options = target.find(".//Cads/VariousControls")

    def project_path(value):
        value = value.strip().replace("\\", "/").replace("/RVDS/", "/GCC/")
        cube = "/STM32Cube_FW_F1_V1.6.1/"
        return (sdk / value.split(cube)[1] if cube in value else ROOT / "MDK-ARM" / value).resolve()

    includes = list(dict.fromkeys(
        project_path(value) for value in options.findtext("IncludePath").split(";") if value.strip()
    ))
    includes.append(sdk / "Drivers/CMSIS/DSP/Include")
    defines = [f"-D{value}" for value in options.findtext("Define").split(",") if value != "__CC_ARM"]
    defines.append("-DNANOVNA_DEVELOPMENT_BUILD")
    if args.hw32:
        defines.append("-DNANOVNA_HW32")
    if args.read_only_storage:
        defines.append("-DNANOVNA_CAL_STORAGE_READONLY")
    cpu = ["-mcpu=cortex-m3", "-mthumb", "-mfp16-format=ieee"]
    # Keep __FILE__ diagnostics useful without embedding local user directories.
    prefix_maps = [f"-fmacro-prefix-map={sdk}=STM32CubeF1", f"-fmacro-prefix-map={ROOT}=."]
    flags = cpu + defines + prefix_maps + [f"-I{path}" for path in includes]
    # CubeF1 1.8.0 implements the SPI HAL without the old spi_ex source file.
    # The device opens only fixed 8.3 paths, so the LFN codec is unused.
    sources = [
        project_path(node.text) for node in target.findall(".//FilePath")
        if node.text.lower().endswith(".c") and not node.text.endswith(("stm32f1xx_hal_spi_ex.c", "ccsbcs.c"))
    ]
    sources.append(sdk / "Drivers/CMSIS/Device/ST/STM32F1xx/Source/Templates/gcc/startup_stm32f103xe.s")
    missing = [str(source) for source in sources if not source.is_file()]
    if missing:
        parser.error("missing SDK or project sources\n" + "\n".join(missing))

    def tool(name):
        path = shutil.which(f"arm-none-eabi-{name}", path=env["PATH"])
        if not path:
            parser.error(f"arm-none-eabi-{name} was not found")
        return path

    gcc, objcopy, size = map(tool, ("gcc", "objcopy", "size"))

    def run(command):
        result = subprocess.run(command, env=env, capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        return result.stdout + result.stderr

    def compile_source(entry):
        index, source = entry
        obj = out / f"{index:02d}-{source.stem}.o"
        language = ["-std=gnu11", "--specs=nano.specs"] if source.suffix == ".c" else []
        # Keep the RTOS assembly port and drivers with strong application
        # overrides of weak HAL callbacks outside the LTO group. Otherwise
        # the compiler can resolve a live callback to its empty default.
        middleware = sdk / "Middlewares" in source.parents and source.name not in ("port.c", "diskio.c")
        glue = source.name in ("fs_funs.c", "fatfs.c", "user_diskio.c", "usbd_conf.c",
                               "usbd_desc.c", "usbd_cdc_if.c", "usb_device.c", "appcmd.c", "serial.c")
        drivers = (source.name.startswith("stm32f1xx_hal_") and
                   source.name not in ("stm32f1xx_hal_gpio.c", "stm32f1xx_hal_i2s.c", "stm32f1xx_hal_tim.c"))
        glue |= source.name in ("stm32f1xx_ll_usb.c", "main.c", "stm32f1xx_it.c",
                               "plot.c", "nt35510.c", "board.c", "dsp.c", "ui.c", "antenna.c", "appvna.c")
        glue |= source.name in ("flash.c", "touch_rtp.c", "spi_flash.c", "FreeRTOS_CLI.c")
        vendor_flags = ["-flto"] if middleware or glue or drivers else []
        run([gcc, *flags, *language, *vendor_flags, "-Oz", "-ffunction-sections", "-fdata-sections",
             "-c", str(source), "-o", str(obj)])
        return str(obj)

    elf = out / "nanovna-f.elf"
    image = out / "update.bin"
    image.unlink(missing_ok=True)
    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
        objects = list(pool.map(compile_source, enumerate(sources)))
    hooks = []
    if args.test_hooks:
        for name in ("config_recall", "config_save", "caldata_ref", "clear_all_config_prop_data",
                     "HAL_FLASH_Unlock", "HAL_FLASH_Lock", "HAL_FLASHEx_Erase", "HAL_FLASH_Program",
                     "cal_capture_guided", "sweep", "antenna_store_sample", "antenna_leave_dense",
                     "plot_into_index", "cal_collect", "antenna_collect", "antenna_reference",
                     "antenna_ref_visible", "antenna_restore_refs", "caldata_recall", "antenna_read_sample"):
            hooks.extend(["-u", name])
    run([gcc, *cpu, "--specs=nano.specs", "--specs=nosys.specs",
         f"-T{ROOT / 'tools/nanovna-f.ld'}", "-Wl,--gc-sections",
         # Keep the SPI flash and plot entry points available to the ARM tests.
         "-u", "W25QXX_Read", "-u", "W25QXX_Erase_Sector", "-u", "W25QXX_Write_NoCheck",
         f"-Wl,-Map={out / 'nanovna-f.map'}", *objects, *hooks, "-u", "draw_cell", "-u", "trace_value",
         "-Wl,--wrap=_dtoa_r", "-u", "_printf_float", "-lm", "-o", str(elf)])
    # Fail closed if a toolchain change drops an interrupt override.
    symbols = {line.split()[-1] for line in run([tool("nm"), "--defined-only", str(elf)]).splitlines()
               if " T " in line}
    required = {"HAL_GPIO_EXTI_Callback", "HAL_I2S_RxHalfCpltCallback", "HAL_I2S_RxCpltCallback",
                "HAL_TIM_PeriodElapsedCallback", "HAL_TIM_PWM_PulseFinishedCallback", "HAL_InitTick",
                "EXTI9_5_IRQHandler", "DMA1_Channel4_IRQHandler", "USB_LP_CAN1_RX0_IRQHandler",
                "SysTick_Handler", "TIM4_IRQHandler"}
    if args.hw32:
        # TIM4 channel 1 needs no tone DMA callback.
        required.remove("HAL_TIM_PWM_PulseFinishedCallback")
    if required - symbols:
        raise RuntimeError(f"Missing hardware handlers: {sorted(required - symbols)}")
    run([objcopy, "-O", "binary", str(elf), str(image)])
    binary = image.read_bytes()
    if b"hostscan 1" not in binary or b"point 1" not in binary:
        image.unlink()
        raise RuntimeError("firmware is missing the desktop hostscan protocol")
    if b"CAPTURE 1 " not in binary or b"capture\0" not in binary:
        image.unlink()
        raise RuntimeError("firmware is missing USB screen capture")
    stack, reset = struct.unpack_from("<II", binary)
    if (len(binary) > APP_SIZE or not 0x20000000 < stack <= 0x20010000
            or reset % 2 == 0 or not APP_START <= (reset & ~1) < APP_START + len(binary)):
        image.unlink()
        raise RuntimeError("image does not match the original STM32F103 application layout")
    print(run([size, str(elf)]).strip())
    print(f"{image} ({len(binary):,} bytes, reset vector 0x{reset:08x})")

if __name__ == "__main__":
    try:
        main()
    except (OSError, RuntimeError) as error:
        sys.exit(str(error))
