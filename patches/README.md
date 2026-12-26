# uefi-tb376fc Upstream Patch Series

Clean `--fuzz=0` unified patches applied automatically by `tools/build_uefi.py`
in an isolated temporary workspace on top of pinned `Mu_Basecore@64f4789`
(`https://github.com/microsoft/mu_basecore.git`, `BSD-2-Clause-Patent`) without
dirtying the `Mu_Basecore/` submodule working tree.

| Patch | Target | Description |
|---|---|---|
| `patches/mu_basecore/0001-prepi-sec-hob-and-fwvol-hardening.patch` | `Mu_Basecore@64f4789` | Bounded PrePi HOB / FwVol / guided-section extraction status reporting (`PrePiGetErrorStatus`), overflow-checked HOB allocation, and AArch64 MMU entry export |
| `patches/mu_basecore/0002-arm-cpudxe-and-arch-timer-hardening.patch` | `Mu_Basecore@64f4789` | Fail-closed `CpuDxe` exception-handler registration ordering and `TimerDxe` / `ArmArchTimerLib` monotonic counter-step, generation-guarded re-arm, and `ExitBootServices` quiesce |
| `patches/mu_basecore/0003-dxecore-ram-trace-and-safe-exit.patch` | `Mu_Basecore@64f4789` | `DxeRamTrace` / `RamFailStop` boot-progress witness protocol, post-dispatch display progress hook, and `PcdDxeRamSafeExit` guarded `DxeMain` teardown |
