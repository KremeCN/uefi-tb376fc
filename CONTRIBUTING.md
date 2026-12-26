# Contributing to `uefi-tb376fc`

Thank you for contributing to the open-source UEFI firmware platform package
for the **Lenovo Xiaoxin Pad Pro 13 (TB376FC / Qualcomm SM8735P)**.

## Legal & Zero-Blob Policy

This repository contains **source code, EDK2 package descriptors, unified
patches, and build/test scripts only**. Pull requests must **never** include:

- Qualcomm, Lenovo, or OEM firmware binaries (`.mbn`, `.elf`, `.bin`, `.fv`, `.fd`, `.efi`, `.img`).
- Proprietary Apple OS payloads, kernelcaches, or TrustCaches.
- Local workstation paths, hardware serial numbers, MAC addresses, or credentials.

## Licensing & SPDX Headers

- All files are licensed under **BSD-2-Clause-Patent** (see [LICENSE](LICENSE)).
- Every new source, header, assembly, EDK2 (`.inf`, `.dsc`, `.fdf`, `.dec`),
  TOML, Python, or workflow file must carry an `SPDX-License-Identifier:
  BSD-2-Clause-Patent` header on line 1 (or line 2 after a `#!` shebang).
- Keep the `Mu_Basecore/` submodule clean at its pinned upstream commit; put any
  `Mu_Basecore` modifications into minimal `--fuzz=0` patches under
  `patches/mu_basecore/` and list them in `patches/mu_basecore/series`.

## Required Verification Before Opening a Pull Request

```bash
# 1. Repository hygiene, privacy, and binary-blob gate
python3 -B tools/check_hygiene.py

# 2. Unified host verification suite (ASan+UBSan C11 tests, patch --fuzz=0 dry-run, SEC contract tests)
python3 -B tools/test.py

# 3. Clean working tree check
test -z "$(git status --porcelain)"
```

When modifying SEC/DXE firmware sources or `tools/build_uefi.py`, also verify
2x deterministic AArch64 firmware compilation and zero host-path leakage:

```bash
python3 -B tools/build_uefi.py \
  --unixnu-root /path/to/UniXNU \
  --out-dir /tmp/tb376fc-uefi \
  --verify-determinism
```
