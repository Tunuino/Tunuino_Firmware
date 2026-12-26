# Tunuino Firmware Updater 0.1.0

A separate native Windows x64 C++/Qt 6 application. The tuning console is unchanged.
The initial target is the Proteus STM32F427 (full deliverable binary with OpenBLT),
not Proteus F7/H7 or UAefi.

## Install and use

1. Download the Windows Setup from the **Firmware Updater - Windows Setup** Actions workflow and install it.
2. Install the official [STM32CubeProgrammer and DFU driver](https://www.st.com/en/development-tools/stm32cubeprog.html) **once** if they are not already installed. The updater discovers the installed CLI automatically. If necessary use **Locate programmer** to select the trusted STM32_Programmer_CLI.exe. The application does not open the ST GUI. The third-party programming runtime/driver is not redistributed in this initial installer; a licensed deployment of the full CLI runtime under `programmer/bin` is also supported.
3. Download and extract the [matching Tunuino firmware build](https://github.com/Tunuino/Tunuino_Firmware/actions/workflows/proteus-f4.yml). Keep BUILD-INFO.json, Tunuino_Proteus_F4.bin and Tunuino_Proteus_F4.ini together. Do not accept packages from untrusted sources; hashes verify integrity, not publisher authenticity.
4. Save the existing tune/project before updating. Confirm the physical Proteus revision. Disconnect injectors, coils, throttle motor and other actuators. Use a stable bench power supply.
5. Enter manual DFU mode using the board's PROGRAM button and power/reconnect sequence as described in the [rusEFI DFU documentation](https://wiki.rusefi.com/HOWTO-DFU/). Release PROGRAM after entering DFU. Disconnect all other DFU devices.
6. In the updater click **Detect ECU**, browse to BUILD-INFO.json and read the package validation result. Confirm the safety checkbox and press **Flash Firmware**.
7. Wait for programming and verification. Never unplug power or USB during this operation. The application checks that a single DFU device is present, rechecks its serial and MCU family/capacity, stages the validated firmware bytes, writes at the internal flash base and requests a full verify. The DFU ID alone cannot distinguish all boards sharing that MCU family.
8. Only after successful verification, release PROGRAM / restore normal boot mode and power-cycle. Check that the normal USB ECU interface appears and that the Console reads the matching ECU signature before connecting outputs or operating an engine.

A full firmware replacement may erase configuration. No automatic reboot, mass erase, option byte change, or flash cancellation is exposed. Do not use the ECU after a failed or unconfirmed write; restore it on the bench in DFU and check the log. Some versions of the ST CLI may report different device information or verification text; the updater rejects unrecognized output rather than guessing.

## Build and tests

```powershell
cmake -S updater -B updater/build -A x64 -DBUILD_TESTING=ON
cmake --build updater/build --config Release
ctest --test-dir updater/build -C Release --output-on-failure
```

The Windows workflow packages only the installer using windeployqt and Inno Setup.
Tests exercise package validation, corruption, board rejection, invalid boot vectors,
DFU identity/capacity checks, and verification success/failure recognition. They use
synthetic inputs, not a real ECU. Physical Proteus testing is required before a
production release.

Reference: ST [STM32CubeProgrammer command-line documentation](https://dev.st.com/stm32cube-docs/prog/2.24.0/en/docs/markup/CubeProg_Command_Lines.html).
