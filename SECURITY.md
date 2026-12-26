# Security Policy

## Scope

Security issues in `uefi-tb376fc` concern early-boot memory isolation and
handoff validation on **TB376FC (Qualcomm SM8735P)**:

- **SEC entry & layout bounds validation**: Arithmetic-overflow, overlap, or
  alignment bypasses in `MinimalSecEntry.S`, `MinimalDxeLayout.c`, and the
  two-pass PE32+ RVA/image-size binding verifier (`tools/build_uefi.py`).
- **Payload & FDT parsing**: Out-of-bounds memory reads or integer overflows in
  `TrailingPayloadDiskDxe` (`TB376FCPAYLOAD1` HOB and `/chosen/linux,initrd-*`
  FDT validation) or `HighDramWindowDxe`.
- **Build & binary hygiene**: Host path leakage or non-deterministic output in
  `tools/build_uefi.py`.

## Reporting a Vulnerability

Please **do not** disclose exploitable early-boot memory-corruption or boundary-
validation vulnerabilities in public issues.

1. Use **GitHub Private Vulnerability Reporting** (**Security -> Advisories ->
   Report a vulnerability** on
   `https://github.com/KremeCN/uefi-tb376fc/security/advisories/new`). If
   reporting against a fork or mirror where Private Vulnerability Reporting is
   unavailable, contact the repository owner via their GitHub profile or open a
   minimal issue requesting a private channel without disclosing exploit
   details.
2. Include affected file paths, commit hash, and reproduction steps (or a host
   ASan+UBSan unit test under `tests/`).
