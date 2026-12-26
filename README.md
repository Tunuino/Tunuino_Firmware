# Tunuino Firmware — Proteus F4

Independent **firmware build repository** for the rusEFI Proteus F4 board. The Windows tuning application is maintained separately at [Tunuino/Tunuino](https://github.com/Tunuino/Tunuino).

## Firmware package 0.1.1

- Board target: upstream `proteus_f4` (STM32F4 Proteus), not Proteus F7/H7 or the previous custom Tunuino firmware.
- Upstream source: [rusEFI](https://github.com/rusefi/rusefi), pinned as the `rusefi` Git submodule. The build uses the upstream implementation with Tunuino branding, not a bespoke ECU communication protocol.
- Toolchain: ARM GNU 14.2.Rel1, Java 17 and Linux.
- Generated configuration and signature come from the same source revision and build as the compiled firmware.
- The published branding patch sets the Tunuino ECU signature, firmware title, USB product/interface names, and USB storage label and INI filename. It does not change the engine-control algorithms, pin mapping, or safety behavior. USB identifiers and protocol command bytes are unchanged.

## Output

On each push to `master`, or through the **Actions** tab, the workflow builds the board and publishes one artifact containing:

| File | Purpose |
| --- | --- |
| `Tunuino_Proteus_F4.bin` | Upstream full deliverable binary including OpenBLT |
| `Tunuino_Proteus_F4.ini` | Generated ECU definition for Tunuino or TunerStudio |
| `BUILD-INFO.json` | Package version, exact ECU signature, pinned source revision and checksums |
| `SHA256SUMS` | Integrity checks |
| `LICENSE` | GPL-3.0 license |

The workflow fails if the generated header, INI and signature embedded in the binary do not match. The binary and INI must be kept together. Firmware building does not flash the ECU. The separate [Tunuino Firmware Updater](updater/README.md) provides the Windows USB DFU workflow and has its own installer build.

## Build locally

Clone the repository with Git, install the upstream-supported toolchain and Linux build dependencies, and run:

```bash
git clone https://github.com/Tunuino/Tunuino_Firmware.git
cd Tunuino_Firmware
bash scripts/build-proteus-f4.sh
```

The result is written to `out/`. The build script initializes the pinned upstream source and its required dependencies. To change the firmware source, update the upstream gitlink deliberately and commit it on `master`; never mix an INI from a different revision or board.

## Source and validation

The upstream rusEFI source and its submodules are available through the pinned Git revision; source license and attribution remain unchanged. The branding patch is provided in this repository. The build automation is GPL-3.0 licensed. Each artifact identifies its corresponding source commit and this build pipeline commit.

**Development build.** Pairing and build tests are not hardware validation: confirm board revision and flash image type with the upstream documentation, then validate on a safe bench before any engine operation. The separate [Firmware Updater](updater/README.md) implements explicit, user-confirmed DFU flashing; hardware verification is still required.
