# Calibration and recovery on HW3.1

Back up files on the bootloader drive before upgrading. Keep the original firmware for your exact hardware revision. See the [installation and rollback instructions](README.md#installation).

The USB drive exposes external storage. It does not provide a complete backup of internal flash or all calibration slots. Reading active coefficients over USB is also insufficient to reconstruct all slots. Stock and alternative firmware may use different layouts. Recalibrate after changing firmware and verify readings against known standards.

For the application layout and build requirements see [development notes](DEVELOPMENT.md#build-and-verify). For the hardware checks see [bench notes](HARDWARE-TEST.md).
