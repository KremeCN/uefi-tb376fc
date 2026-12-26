#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Unified host verification runner (hygiene, patch dry-run, ASan+UBSan C11 suites) for uefi-tb376fc."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parents[1]


def find_c_compiler() -> str:
    for cand in (os.environ.get("CC"), "clang", "gcc", "cc"):
        if cand and shutil.which(cand):
            return cand
    raise SystemExit("ERROR: C compiler (clang or gcc) required for host tests")


def read_series(series_file: Path) -> list[str]:
    return [
        ln.strip()
        for ln in series_file.read_text(encoding="utf-8").splitlines()
        if ln.strip() and not ln.strip().startswith("#")
    ]


def run_check_hygiene() -> str:
    out = subprocess.check_output(
        [sys.executable, "-B", str(REPO_ROOT / "tools/check_hygiene.py")],
        cwd=REPO_ROOT,
        text=True,
    ).strip()
    return out.splitlines()[-1]


def run_py_unittest(rel_path: str) -> str:
    subprocess.run(
        [sys.executable, "-B", "-m", "unittest", rel_path],
        cwd=REPO_ROOT,
        check=True,
        stdout=subprocess.DEVNULL,
        stderr=subprocess.PIPE,
    )
    return "OK"


def run_mu_basecore_patch_check() -> str:
    mu = REPO_ROOT / "Mu_Basecore"
    if not (mu / "MdePkg/MdePkg.dec").is_file():
        raise RuntimeError("Mu_Basecore submodule is not initialized")
    patch_dir = REPO_ROOT / "patches/mu_basecore"
    series = read_series(patch_dir / "series")
    with tempfile.TemporaryDirectory(prefix="uefi-tb376fc-patchchk-") as td:
        staged = Path(td) / "mu"
        staged.mkdir()
        for pkg in ("ArmPkg", "EmbeddedPkg", "MdeModulePkg", "MdePkg", "UefiCpuPkg"):
            shutil.copytree(mu / pkg, staged / pkg, ignore=shutil.ignore_patterns(".git"))
        for pname in series:
            subprocess.run(
                ["patch", "-p1", "--fuzz=0", "--batch", "-i", str(patch_dir / pname)],
                cwd=staged,
                check=True,
                stdout=subprocess.DEVNULL,
            )
    return f"PASS: {len(series)}/{len(series)} Mu_Basecore patches apply cleanly at --fuzz=0"


def run_c_host_suites(cc: str) -> list[tuple[str, float, str]]:
    mu = REPO_ROOT / "Mu_Basecore"
    patch_dir = REPO_ROOT / "patches/mu_basecore"
    series = read_series(patch_dir / "series")
    results: list[tuple[str, float, str]] = []

    with tempfile.TemporaryDirectory(prefix="uefi-tb376fc-tests-") as td:
        tdp = Path(td)
        staged = tdp / "mu"
        staged.mkdir()
        for pkg in ("ArmPkg", "EmbeddedPkg", "MdeModulePkg", "MdePkg", "UefiCpuPkg"):
            shutil.copytree(mu / pkg, staged / pkg, ignore=shutil.ignore_patterns(".git"))
        for pname in series:
            subprocess.run(
                ["patch", "-p1", "--fuzz=0", "--batch", "-i", str(patch_dir / pname)],
                cwd=staged,
                check=True,
                stdout=subprocess.DEVNULL,
            )

        san_flags = ["-fsanitize=address,undefined", "-fno-sanitize-recover=all"]

        # 1. test_minimal_dxe_layout
        t0 = time.monotonic()
        bin_layout = tdp / "test_minimal_dxe_layout"
        subprocess.run(
            [
                cc,
                "-std=c11",
                "-O2",
                "-g",
                "-Wall",
                "-Wextra",
                "-Werror",
                *san_flags,
                str(REPO_ROOT / "tests/test_minimal_dxe_layout.c"),
                str(REPO_ROOT / "Platforms/Lenovo/TB376FCPkg/MinimalDxeLayout.c"),
                "-o",
                str(bin_layout),
            ],
            check=True,
        )
        out_layout = subprocess.check_output([str(bin_layout)], text=True).strip()
        results.append(("test_minimal_dxe_layout", time.monotonic() - t0, out_layout))

        # 2. test_cpudxe (debug + release assertions)
        t0 = time.monotonic()
        for mode, extra in (("debug", []), ("release", ["-DMDEPKG_NDEBUG"])):
            bin_cpu = tdp / f"test_cpudxe_{mode}"
            subprocess.run(
                [
                    cc,
                    "-std=c11",
                    "-O2",
                    "-g",
                    "-Wall",
                    "-Wextra",
                    "-Werror",
                    "-Wno-unused-parameter",
                    "-fshort-wchar",
                    *extra,
                    "-D_PCD_GET_MODE_BOOL_PcdRemapUnusedMemoryNx=FALSE",
                    *san_flags,
                    f"-I{staged / 'ArmPkg/Drivers/CpuDxe'}",
                    f"-I{staged / 'MdePkg/Include'}",
                    f"-I{staged / 'MdePkg/Include/X64'}",
                    f"-I{staged / 'MdeModulePkg/Include'}",
                    f"-I{staged / 'ArmPkg/Include'}",
                    f"-I{staged / 'EmbeddedPkg/Include'}",
                    f"-I{staged / 'UefiCpuPkg/Include'}",
                    str(REPO_ROOT / "tests/test_cpudxe.c"),
                    "-o",
                    str(bin_cpu),
                ],
                check=True,
            )
            out_cpu = subprocess.check_output([str(bin_cpu)], text=True).strip()
        results.append(("test_cpudxe", time.monotonic() - t0, out_cpu))

        # 3. test_timerdxe
        t0 = time.monotonic()
        bin_tmr = tdp / "test_timerdxe"
        subprocess.run(
            [
                cc,
                "-std=c11",
                "-O2",
                "-g",
                "-Wall",
                "-Wextra",
                "-Werror",
                "-Wno-unused-parameter",
                *san_flags,
                f"-I{REPO_ROOT / 'tests'}",
                f"-I{staged}",
                str(REPO_ROOT / "tests/test_timerdxe.c"),
                "-o",
                str(bin_tmr),
            ],
            check=True,
        )
        out_tmr = subprocess.check_output([str(bin_tmr)], text=True).strip()
        results.append(("test_timerdxe", time.monotonic() - t0, out_tmr or "PASS: TimerDxe & ArmArchTimerLib host tests"))

    return results


def main() -> int:
    t_start = time.monotonic()
    cc = find_c_compiler()
    rows: list[tuple[str, float, str]] = []

    for name, fn in (
        ("check_hygiene", run_check_hygiene),
        ("test_check_hygiene", lambda: run_py_unittest("tests/test_check_hygiene.py")),
        ("test_sec_contract", lambda: run_py_unittest("tests/test_sec_contract.py")),
        ("check_mu_basecore_patches", run_mu_basecore_patch_check),
    ):
        t0 = time.monotonic()
        summary = fn()
        rows.append((name, time.monotonic() - t0, summary))

    rows.extend(run_c_host_suites(cc))

    print(f"{'SUITE':<28} {'STATUS':<8} {'TIME':>6}  SUMMARY")
    print("=" * 96)
    for name, dt, summary in rows:
        print(f"{name:<28} {'PASS':<8} {dt:>5.2f}s  {summary}")
    total_dt = time.monotonic() - t_start
    print(f"\nRESULT: PASS — {len(rows)}/{len(rows)} targets passed in {total_dt:.2f}s")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
