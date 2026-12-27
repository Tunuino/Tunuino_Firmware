# Tunuino Firmware Updater

A Windows x64 firmware utility for STM32F42x/F43x ECUs with 2 MiB of internal flash using USB DFU.

## Install and use

1. Download the Windows Setup from the **Firmware Updater - Windows Setup** Actions workflow and install it.
2. Install the official [STM32CubeProgrammer](https://www.st.com/en/development-tools/stm32cubeprog.html). The updater discovers the installed command-line tool automatically. Click **Install STM32 drivers** to install the USB DFU driver supplied by ST. The same button opens the official download page if the package is missing. A licensed deployment of the full CLI runtime under `programmer/bin` is also supported.
3. Use **Select .bin** to open a local binary built for the exact ECU hardware and linked at the internal flash base, `0x08000000`. The updater checks the image size and boot vector. Confirm the hardware against the image's documentation. Use the **Verified firmware package** filter to select a legacy `BUILD-INFO.json` and check its matching firmware and INI.
4. Save the existing tune and any needed data. Disconnect injectors, coils, throttle motor and other actuators. Use a stable bench power supply and follow the ECU manufacturer's procedure for entering USB DFU mode. Disconnect other DFU devices.
5. Click **Detect ECU**, check the detected serial number against the target, and confirm the bench setup. Choose **Flash Firmware** to write the selected image or **Full Erase** to erase the internal flash. The updater rechecks the selected DFU device, its MCU family and flash capacity before either operation.
6. Wait for the result with power and USB connected. A firmware write requests verification. A successful full erase removes the firmware, any bootloader installed in flash and settings stored there. Keep the ECU in DFU until a compatible image has been programmed.
7. After verified programming, restore normal boot mode and power-cycle the ECU. Check that the normal USB interface appears and that Tunuino reads the matching ECU signature before connecting outputs.

A full firmware replacement may overwrite configuration and the boot area. After a failed or unconfirmed operation, leave the ECU on the bench in DFU and inspect the log before using it. The updater requires an explicit success response from the programming engine.

## Build and tests

```powershell
cmake -S updater -B updater/build -A x64 -DBUILD_TESTING=ON
cmake --build updater/build --config Release
ctest --test-dir updater/build -C Release --output-on-failure
```

The Windows workflow packages only the installer using windeployqt and Inno Setup.
Tests exercise direct BIN selection, package verification, invalid boot vectors,
DFU identity and capacity checks, and recognition of programming and erase results.
They use synthetic inputs. Physical ECU testing is required before production use.

Reference: ST [STM32CubeProgrammer command-line documentation](https://dev.st.com/stm32cube-docs/prog/2.24.0/en/docs/markup/CubeProg_Command_Lines.html).
