# TB376FC UEFI Firmware for UniXNU (`uefi-tb376fc`)

English | [中文](README.zh-CN.md)

Standalone open-source EDK2 / Project Mu UEFI firmware platform package,
`Mu_Basecore` hardening patches, and deterministic two-pass build toolchain for
booting **UniXNU** (iPadOS 27.0.1 / build `24A446`, `arm64e`) on the **Lenovo
Xiaoxin Pad Pro 13 (TB376FC / Qualcomm SM8735P)**.

This repository contains **source code, EDK2 build descriptors, patches, and
verification scripts only**. It ships zero Qualcomm, Lenovo, or Apple
proprietary binaries and pairs directly with
[**`UniXNU-tb376fc`**](https://github.com/KremeCN/UniXNU-tb376fc).

> [!WARNING]
> **Experimental Firmware — Do Not Flash Boot Partitions**
> Intended exclusively for RAM-only booting (`fastboot boot`) on the Lenovo
> Xiaoxin Pad Pro 13 (`TB376FC` / `SM8735P`). Do **not** flash the resulting
> monolithic `boot.img` to Android `boot_a`/`boot_b` partitions, and back up
> your device before testing.

## Architecture & Key Capabilities

- **Two-Pass Contract-Bound Freestanding SEC (`MinimalSecEntry.S`, `GopCpuSec.c`, `MinimalDxeLayout.c`)**:
  - Validates EL1 entry state (MMU/caches off, `DAIF` masked), context pointer alignment, and disjoint bounds between the bootstrap stack, firmware volume, FDT, initrd, and ABL display framebuffer before touching memory or `VBAR_EL1`.
  - Binds the exact final PE32+ entry RVA and image size into fixed-width ARM64 machine instructions (`MinimalSecContractStart..MinimalSecContractEnd`) across a fail-closed two-pass build and verifies flat FV/FFS checksums and direct SEC PE32 identity.
- **4.5 GiB High-DRAM System-Memory Expansion (`HighDramWindowDxe`)**:
  - Maps and publishes `[0x8c0000000, 0x9e0000000)` (`4.5 GiB` WB system memory) into the UEFI GCD memory space after non-destructive boundary read/write verification, supplying `DarwinBoot`'s aligned `1 GiB` XNU load window at `0x8c0004000` alongside `3.5 GiB` of top-down UEFI `BootServicesData` headroom for compressed `MH_FILESET` kernel and addon payloads.
- **Trailing FAT32 ESP & FDT Initrd Discovery (`TrailingPayloadDiskDxe`)**:
  - Discovers the `TB376FCPAYLOAD1` 48 MiB trailing FAT32 ESP descriptor placed by the `UniXNU-tb376fc` `DynamicBoot` trampoline (as well as standard `/chosen/linux,initrd-*` FDT ranges) and exposes `EFI_BLOCK_IO_PROTOCOL` for `DiskIoDxe` + `EnhancedFatDxe`.
- **Board Console, Input, Reset & Menu Inspector**:
  - `GopConsoleDxe`: Linear `3504x2190` BGRX framebuffer `EFI_GRAPHICS_OUTPUT_PROTOCOL` and `SimpleTextOut` console over the inherited ABL scanout region.
  - `SpmiKeypadDxe`: PMK8550 SPMI `PON` / `GPIO6` hardware Volume Up, Volume Down, and Power key polling (`EFI_SIMPLE_TEXT_IN_PROTOCOL`).
  - `PsciResetDxe`: ARM64 PSCI SMC system reset and shutdown runtime driver (`EFI_RESET_ARCH_PROTOCOL`).
  - `InspectorPluginDxe`: Interactive `UniXNU` boot-menu hardware & protocol inspector card.
- **Path-Independent Reproducible Builds (`tools/build_uefi.py`)**:
  - Stages `Mu_Basecore@64f4789` + `patches/mu_basecore/0001..0003` and `UniXNUPkg` / `DarwinBootPkg` inside an isolated temporary directory without modifying any input checkout, strips PE32+ CodeView debug host paths and timestamps via `GenFw --zero`, scans final binaries for zero leaked host paths, and verifies 2x bit-exact SHA-256 determinism across distinct build paths (`--verify-determinism`).

## Quick Start

### 1. Clone with Submodules & Run Host Verification Suite

```bash
git clone --recurse-submodules https://github.com/KremeCN/uefi-tb376fc.git
cd uefi-tb376fc

# Run repository hygiene gate
python3 -B tools/check_hygiene.py

# Run all 7 host verification targets (hygiene, patch --fuzz=0 dry-run, ASan+UBSan C11 suites, SEC contract tests)
python3 -B tools/test.py
```

### 2. Build Deterministic UEFI SEC & DXE Firmware Volume

Prerequisites on Linux: Python 3.11+, Clang/LLD/LLVM (`clang`, `ld.lld`,
`llvm-nm`, `llvm-ar`, `llvm-objcopy`), GCC/G++ + `make` + `uuid-dev` (for
compiling EDK2 `BaseTools` C utilities), GNU `patch`, and a `UniXNU@7b12379`
checkout (if unpatched, place `UniXNU-tb376fc` in a sibling directory or pass
`--unixnu-patches-dir /path/to/UniXNU-tb376fc/patches/unixnu`).

```bash
python3 -B tools/build_uefi.py \
  --unixnu-root /path/to/UniXNU \
  --out-dir /tmp/tb376fc-uefi \
  --verify-determinism
```

Outputs written to `/tmp/tb376fc-uefi/`:

- `TB376FCMinimalSec.efi` — Two-pass contract-bound AArch64 SEC PE32+ image
- `TB376FC_MINIMAL_DXE.fd` — `5,242,880`-byte (`5 MiB`) UEFI SEC + DXE firmware volume
- `uefi-build-manifest.json` — Redacted SHA-256 & SEC contract verification manifest

Pass these directly to `UniXNU-tb376fc/tools/pack.py`:

```bash
python3 -B /path/to/UniXNU-tb376fc/tools/pack.py \
  --unixnu-root /path/to/UniXNU \
  --uefi-sec /tmp/tb376fc-uefi/TB376FCMinimalSec.efi \
  --uefi-fd /tmp/tb376fc-uefi/TB376FC_MINIMAL_DXE.fd \
  ...
```

## Repository Layout

| Path | Description |
|---|---|
| `Platforms/Lenovo/TB376FCPkg/` | TB376FC SEC, DXE Core entry, 4.5 GiB High-DRAM GCD driver, trailing FAT32 payload disk, GOP console, SPMI keypad, PSCI reset, and menu inspector |
| `Resources/Configs/TB376FC.toml` | Board firmware volume & Android v4 boot-image layout metadata |
| `Mu_Basecore/` | Pinned upstream Microsoft Project Mu `mu_basecore` (`64f4789`) git submodule |
| `patches/mu_basecore/` | Clean `--fuzz=0` patches for PrePi HOB/FwVol hardening, Arm `CpuDxe`/`TimerDxe`, and `DxeCore` RAM trace / safe exit ([README](patches/README.md)) |
| `tools/` | `build_uefi.py`, `test.py`, and `check_hygiene.py` |
| `tests/` | Host ASan+UBSan C11 unit tests (`test_minimal_dxe_layout.c`, `test_cpudxe.c`, `test_timerdxe.c`) and Python unit tests (`test_sec_contract.py`, `test_check_hygiene.py`) |

## Legal Notice

This project is an independent open-source firmware enablement effort and is
not affiliated with Apple Inc., Qualcomm Technologies, Inc., Microsoft
Corporation, or Lenovo Group Ltd.

## License

All original source code, build scripts, patches (modifying upstream Project Mu
`mu_basecore` under `BSD-2-Clause-Patent`), and documentation in this
repository are licensed under the **BSD-2-Clause-Patent** license (see
[LICENSE](LICENSE)).
