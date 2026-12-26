#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Deterministic two-pass UEFI SEC & DXE builder for Lenovo TB376FC (SM8735P).

Stages Mu_Basecore (applying patches/mu_basecore/series at --fuzz=0) and
UniXNUPkg/DarwinBootPkg (from --unixnu-root) inside an isolated temporary
workspace, runs the fail-closed two-pass MinimalSec machine-code binding and
flat FV/FFS verifier, strips PE32+ CodeView debug host paths via GenFw --zero,
audits output binaries for zero host-path leaks, and optionally verifies 2x
bit-exact determinism across distinct workspace directory lengths.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import uuid
from pathlib import Path
from typing import Sequence

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parents[1]
EXPECTED_MU_COMMIT = "64f478939955e45faa632c160ae2a75a5ff7ef7f"
SEC_GUID_LE = uuid.UUID("9EB440E1-59B8-4638-B3EE-8575E5422E1B").bytes_le
EXPECTED_FD_BYTES = 5 * 1024 * 1024  # 0x00500000

MU_PACKAGES = (
    "ArmPkg",
    "ArmPlatformPkg",
    "EmbeddedPkg",
    "FatPkg",
    "MdeModulePkg",
    "MdePkg",
    "UefiCpuPkg",
)

BASETOOLS_BINS = (
    "BrotliCompress",
    "GenCrc32",
    "GenFfs",
    "GenFv",
    "GenFw",
    "GenSec",
    "LzmaCompress",
    "TianoCompress",
    "VfrCompile",
    "VolInfo",
)


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    return sha256_bytes(path.read_bytes())


def read_series(series_file: Path) -> list[str]:
    entries: list[str] = []
    for raw in series_file.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if line and not line.startswith("#"):
            entries.append(line)
    return entries


def pe_info(data: bytes) -> tuple[int, int, list[tuple[int, int, int, int]]]:
    if data[:2] != b"MZ":
        raise ValueError("not PE (missing MZ signature)")
    if len(data) < 64:
        raise ValueError("truncated DOS header")
    nt = struct.unpack_from("<I", data, 60)[0]
    if nt + 24 > len(data) or data[nt : nt + 4] != b"PE\0\0":
        raise ValueError("not PE (missing PE\\0\\0 signature)")
    if struct.unpack_from("<H", data, nt + 4)[0] != 0xAA64:
        raise ValueError("not AArch64 PE")
    opt_off = nt + 24
    if struct.unpack_from("<H", data, opt_off)[0] != 0x20B:
        raise ValueError("not PE32+")
    entry = struct.unpack_from("<I", data, opt_off + 16)[0]
    size, headers = struct.unpack_from("<II", data, opt_off + 56)
    if not (0 < entry < size) or not (0 < headers <= size):
        raise ValueError("unbound or invalid PE extent")
    n_sec = struct.unpack_from("<H", data, nt + 6)[0]
    opt_sz = struct.unpack_from("<H", data, nt + 20)[0]
    sections: list[tuple[int, int, int, int]] = []
    for idx in range(n_sec):
        sec_off = opt_off + opt_sz + 40 * idx + 8
        vs, va, rawsize, raw = struct.unpack_from("<IIII", data, sec_off)
        if va + max(vs, rawsize) > size or raw + rawsize > len(data):
            raise ValueError("section outside final PE bounds")
        sections.append((va, vs, rawsize, raw))
    return entry, size, sections


def verify_stable(expected: tuple[int, int], actual: tuple[int, int]) -> None:
    if expected != actual or not all(expected):
        raise ValueError(f"SEC contract unbound or build unstable: {expected} vs {actual}")


def elf_defined_symbols(elf_path: Path, llvm_nm: str = "llvm-nm") -> dict[str, int]:
    output = subprocess.check_output([llvm_nm, "--defined-only", str(elf_path)], text=True)
    return {
        name: int(addr, 16)
        for addr, name in re.findall(r"(?m)^([0-9a-fA-F]+)\s+\S\s+(\w+)$", output)
    }


def verify_sec_machine_words(code: bytes, bound_entry: int, bound_size: int) -> None:
    if len(code) != 60:
        raise ValueError(f"expected 60-byte contract block, got {len(code)}")
    words = struct.unpack("<15I", code)
    for index, value in ((0, bound_entry), (9, bound_size)):
        exp_movz = 0xD280000A | ((value & 0xFFFF) << 5)
        exp_movk = 0xF2A0000A | (((value >> 16) & 0xFFFF) << 5)
        if words[index] != exp_movz or words[index + 1] != exp_movk:
            raise ValueError("final machine-code SEC contract immediate mismatch")


def verify_payload(
    elf_path: Path,
    pe_bytes: bytes,
    contract: tuple[int, int] | None = None,
    llvm_nm: str = "llvm-nm",
) -> dict[str, int]:
    entry, size, mapped = pe_info(pe_bytes)
    syms = elf_defined_symbols(elf_path, llvm_nm=llvm_nm)
    if syms.get("_ModuleEntryPoint") != entry:
        raise ValueError("GenFw entry remapping unsupported")
    start, end = syms["MinimalSecLinkedStart"], syms["MinimalSecLinkedEnd"]
    if not (0 < start <= syms["MinimalSecBssStart"] <= syms["MinimalSecBssEnd"] <= end <= size):
        raise ValueError("linked/BSS extent outside PE")
    raw = elf_path.read_bytes()
    shoff = struct.unpack_from("<Q", raw, 40)[0]
    stride, count = struct.unpack_from("<HH", raw, 58)
    for idx in range(count):
        sec = struct.unpack_from("<IIQQQQIIQQ", raw, shoff + stride * idx)
        if not (sec[2] & 2) or not sec[5]:
            continue
        va, length = sec[3], sec[5]
        if not (start <= va < va + length <= end):
            raise ValueError("uncovered ELF allocated section")
        if not any(rva <= va and va + length <= rva + vs for rva, vs, _, _ in mapped):
            raise ValueError("ELF payload remapped or uncovered in PE")
    at = syms["MinimalSecContractStart"]
    stop = syms["MinimalSecContractEnd"]
    if stop - at != 60:
        raise ValueError("contract instruction count changed")
    for rva, _, rawsize, offset in mapped:
        if rva <= at and stop <= rva + rawsize:
            code = pe_bytes[offset + at - rva : offset + stop - rva]
            break
    else:
        raise ValueError("contract block is not file-backed in PE")
    bound_entry, bound_size = (entry, size) if contract is None else contract
    verify_sec_machine_words(code, bound_entry, bound_size)
    return syms


def verify_fd(fd_bytes: bytes, sec_pe_bytes: bytes) -> None:
    def require(ok: bool, msg: str) -> None:
        if not ok:
            raise ValueError(msg)

    def span(blob: bytes, at: int, size: int) -> bytes:
        require(0 <= at <= len(blob) and 0 <= size <= len(blob) - at, "FD structure out of bounds")
        return blob[at : at + size]

    def align(at: int, n: int) -> int:
        return (at + n - 1) & ~(n - 1)

    require(len(fd_bytes) == EXPECTED_FD_BYTES, f"expected {EXPECTED_FD_BYTES}-byte FD, got {len(fd_bytes)}")
    at = targets = volumes = 0
    ffs2 = bytes.fromhex("78e58c8c3d8a1c4f9935896185c32dd3")
    ffs3 = bytes.fromhex("7ac073547dcbca4dbd6f1e9689e7349a")
    while at < len(fd_bytes):
        if fd_bytes[at] == 0xFF:
            at += 1
            continue
        hdr_probe = span(fd_bytes, at, 56)
        require(hdr_probe[:16] == bytes(16) and hdr_probe[40:44] == b"_FVH", "invalid FV signature")
        length = struct.unpack_from("<Q", hdr_probe, 32)[0]
        hl, _, ext = struct.unpack_from("<HHH", hdr_probe, 48)
        require(hdr_probe[54:56] == b"\0\2" and hl >= 64 and hl % 2 == 0, "invalid FV header")
        fv = span(fd_bytes, at, length)
        header = span(fv, 0, hl)
        require((sum(struct.unpack("<" + "H" * (hl // 2), header)) & 0xFFFF) == 0, "FV header checksum mismatch")
        fs_guid = hdr_probe[16:32]
        require(fs_guid in (ffs2, ffs3), "unsupported FV filesystem GUID")
        bm, total = 56, 0
        while True:
            n_blk, blk_sz = struct.unpack("<II", span(header, bm, 8))
            bm += 8
            if n_blk == blk_sz == 0:
                break
            require(n_blk > 0 and blk_sz > 0, "invalid FV block map entry")
            total += n_blk * blk_sz
        require(total == length, "FV block map total mismatch")
        cursor = hl
        if ext:
            require(ext >= bm, "FV extension overlaps block map")
            ext_sz = struct.unpack("<I", span(fv, ext + 16, 4))[0]
            require(ext_sz >= 20, "invalid FV extension size")
            span(fv, ext, ext_sz)
            cursor = max(cursor, ext + ext_sz)
        erase = 0xFF if (struct.unpack_from("<I", hdr_probe, 44)[0] & 0x800) else 0x00
        cursor = align(cursor, 8)
        while cursor < length:
            if all(v == erase for v in fv[cursor : cursor + 24]):
                require(all(v == erase for v in fv[cursor:]), "non-erased FV tail")
                break
            fh = span(fv, cursor, 24)
            typ, attrs, state = fh[18], fh[19], fh[23]
            size = int.from_bytes(fh[20:23], "little")
            hs = 24
            if attrs & 1:
                require(fs_guid == ffs3 and size == 0xFFFFFF, "invalid large FFS header")
                size = struct.unpack("<Q", span(fv, cursor + 24, 8))[0]
                hs = 32
                require(size > 0xFFFFFF, "invalid extended FFS size")
            else:
                require(size != 0xFFFFFF, "missing large FFS attribute")
            require(size >= hs, "undersized FFS file")
            file_blob = span(fv, cursor, size)
            head = file_blob[:hs]
            require(((sum(head) - head[17] - state) & 0xFF) == 0, "FFS header checksum mismatch")
            active = state ^ erase
            require(bool(active) and (1 << (active.bit_length() - 1)) == 4, "FFS file not DATA_VALID")
            if attrs & 0x40:
                require(((sum(file_blob[hs:]) + head[17]) & 0xFF) == 0, "FFS data checksum mismatch")
            else:
                require(head[17] == 0xAA, "FFS fixed checksum byte mismatch")
            target = head[:16] == SEC_GUID_LE
            if target:
                targets += 1
                require(typ == 3, "target SEC GUID file is not EFI_FV_FILETYPE_SECURITY_CORE")
            elif typ == 3:
                raise ValueError("unexpected or duplicate SEC file in FV")
            bodies: list[bytes] = []
            if typ not in (1, 0xF0):
                off = hs
                while off < size:
                    sh = span(file_blob, off, 4)
                    ss, shs = int.from_bytes(sh[:3], "little"), 4
                    if ss == 0xFFFFFF:
                        ss = struct.unpack("<I", span(file_blob, off + 4, 4))[0]
                        shs = 8
                        require(ss >= 0xFFFFFF, "invalid extended section size")
                    require(ss >= shs, "undersized FFS section")
                    body = span(file_blob, off + shs, ss - shs)
                    if sh[3] == 0x10:  # EFI_SECTION_PE32
                        if target:
                            bodies.append(body)
                        else:
                            require(body != sec_pe_bytes, "SEC PE32 placed in non-SEC file")
                    if target:
                        require(sh[3] not in (1, 2, 0x17), "target SEC encapsulated section unsupported")
                    end = off + ss
                    nxt = min(align(end, 4), size)
                    require(file_blob[end:nxt] == bytes(nxt - end), "non-zero FFS section padding")
                    off = nxt
            if target:
                require(len(bodies) == 1 and bodies[0] == sec_pe_bytes, "SEC must own one identical direct PE32 section")
            end = cursor + size
            nxt = min(align(end, 8), length)
            require(all(v == erase for v in fv[end:nxt]), "invalid FFS inter-file padding")
            cursor = nxt
        at += length
        volumes += 1
    require(volumes == 2 and targets == 1, f"expected 2 FVs and 1 SEC target, got volumes={volumes} targets={targets}")


def verify_binary_no_host_paths(blob: bytes, label: str, extra_forbidden: Sequence[str] = ()) -> None:
    patterns = [b"/home/", b"/Users/", b"/tmp/", b"/var/tmp/", b"C:\\Users\\"]
    for tok in extra_forbidden:
        if tok:
            patterns.append(tok.encode("utf-8"))
    for pat in patterns:
        idx = blob.find(pat)
        if idx != -1:
            snippet = blob[max(0, idx - 8) : min(len(blob), idx + 48)]
            raise ValueError(f"{label} contains leaked host path token {pat!r} near offset {idx}: {snippet!r}")


def patch_build_rule_zero_debug(template_text: str) -> str:
    target = '"$(GENFW)" -e $(MODULE_TYPE) -o ${dst} ${src} $(GENFW_FLAGS)'
    lines = template_text.splitlines()
    out: list[str] = []
    in_gcc_dyn = False
    replaced = False
    for line in lines:
        stripped = line.strip()
        if stripped.startswith("["):
            in_gcc_dyn = False
        elif stripped.startswith("<Command.GCC, Command.CLANGDWARF>"):
            in_gcc_dyn = True
        elif stripped.startswith("<Command.") and "CLANGDWARF" not in stripped:
            in_gcc_dyn = False
        if in_gcc_dyn and stripped == target:
            indent = line[: len(line) - len(line.lstrip())]
            out.append(f'{indent}cd $(DEBUG_DIR) && "$(GENFW)" -e $(MODULE_TYPE) -o ${{dst}} $(MODULE_NAME).dll $(GENFW_FLAGS)')
            out.append(f'{indent}"$(GENFW)" -z -o ${{dst}} ${{dst}}')
            replaced = True
        else:
            out.append(line)
    if not replaced:
        raise RuntimeError("failed to locate CLANGDWARF Dynamic-Library-File GenFw rule in build_rule.template")
    return "\n".join(out) + "\n"


def ensure_basetools_c_bins(mu_basecore: Path, cache_root: Path, jobs: int) -> Path:
    basetools_cache = cache_root / "BaseTools"
    bin_dir = basetools_cache / "Source/C/bin"
    if all((bin_dir / name).is_file() for name in BASETOOLS_BINS):
        return basetools_cache
    if cache_root.exists():
        shutil.rmtree(cache_root)
    cache_root.mkdir(parents=True, exist_ok=True)
    os.symlink(mu_basecore / "MdePkg", cache_root / "MdePkg")
    shutil.copytree(mu_basecore / "BaseTools", basetools_cache, ignore=shutil.ignore_patterns(".git", "__pycache__"))
    subprocess.run(["make", "-C", str(basetools_cache / "Source/C"), f"-j{jobs}"], check=True)
    missing = [name for name in BASETOOLS_BINS if not (bin_dir / name).is_file()]
    if missing:
        raise RuntimeError(f"BaseTools build missing expected binaries: {missing}")
    return basetools_cache


def stage_workspace(
    work: Path,
    mu_basecore: Path,
    unixnu_root: Path,
    unixnu_patches_dir: Path | None,
    basetools_dir: Path,
) -> None:
    shutil.copytree(
        REPO_ROOT / "Platforms/Lenovo/TB376FCPkg",
        work / "Platforms/Lenovo/TB376FCPkg",
        ignore=shutil.ignore_patterns("__pycache__"),
    )

    staged_mu = work / "Mu_Basecore"
    staged_mu.mkdir(parents=True, exist_ok=True)
    for pkg in MU_PACKAGES:
        shutil.copytree(mu_basecore / pkg, staged_mu / pkg, ignore=shutil.ignore_patterns(".git", "__pycache__"))
    os.symlink(basetools_dir, staged_mu / "BaseTools")

    patch_dir = REPO_ROOT / "patches/mu_basecore"
    for pname in read_series(patch_dir / "series"):
        subprocess.run(
            ["patch", "-p1", "--fuzz=0", "--batch", "-i", str(patch_dir / pname)],
            cwd=staged_mu,
            check=True,
            stdout=subprocess.DEVNULL,
        )

    # Stage UniXNUPkg and DarwinBootPkg from --unixnu-root (auto-applying UniXNU UEFI patches if unpatched)
    staged_uni_pkg = work / "ext_unixnu/package"
    staged_darwin = work / "ext_unixnu/DarwinBoot"
    shutil.copytree(unixnu_root / "package", staged_uni_pkg, ignore=shutil.ignore_patterns(".git", "__pycache__"))
    shutil.copytree(
        unixnu_root / "drivers/DarwinBoot",
        staged_darwin,
        ignore=shutil.ignore_patterns(".git", "__pycache__"),
    )

    if not (staged_uni_pkg / "UniXNUPkg/Include/Library/ZBootLz1.h").is_file():
        if unixnu_patches_dir is None or not (unixnu_patches_dir / "0001-uefi-zboot-lz1-decompression.patch").is_file():
            raise RuntimeError(
                "UniXNUPkg in --unixnu-root does not contain ZBootLz1.h; supply --unixnu-patches-dir "
                "(e.g. ../UniXNU-tb376fc/patches/unixnu)"
            )
        subprocess.run(
            ["patch", "-p2", "--fuzz=0", "--batch", "-i", str(unixnu_patches_dir / "0001-uefi-zboot-lz1-decompression.patch")],
            cwd=staged_uni_pkg,
            check=True,
            stdout=subprocess.DEVNULL,
        )

    if unixnu_patches_dir is not None:
        db_patch = unixnu_patches_dir / "submodules/drivers-DarwinBoot.patch"
        if db_patch.is_file():
            dry = subprocess.run(
                ["patch", "-p1", "--fuzz=0", "--dry-run", "--batch", "--forward", "-i", str(db_patch)],
                cwd=staged_darwin,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
            )
            if dry.returncode == 0:
                subprocess.run(
                    ["patch", "-p1", "--fuzz=0", "--batch", "--forward", "-i", str(db_patch)],
                    cwd=staged_darwin,
                    check=True,
                    stdout=subprocess.DEVNULL,
                )

    # Configure isolated EDK2 Conf with relative GenFw + GenFw --zero debug stripping
    conf_dir = work / "Conf"
    conf_dir.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(mu_basecore / "BaseTools/Conf/target.template", conf_dir / "target.txt")
    shutil.copyfile(mu_basecore / "BaseTools/Conf/tools_def.template", conf_dir / "tools_def.txt")
    rule_txt = patch_build_rule_zero_debug(
        (mu_basecore / "BaseTools/Conf/build_rule.template").read_text(encoding="utf-8")
    )
    (conf_dir / "build_rule.txt").write_text(rule_txt, encoding="utf-8")

    # Ensure path-independent compilation via -ffile-prefix-map on the platform DSC
    dsc_path = work / "Platforms/Lenovo/TB376FCPkg/TB376FC.dsc"
    dsc_txt = dsc_path.read_text(encoding="utf-8")
    dsc_txt = dsc_txt.replace(
        "CLANGDWARF:*_*_AARCH64_CC_FLAGS = ",
        f"CLANGDWARF:*_*_AARCH64_CC_FLAGS = -ffile-prefix-map={work}=. -fdebug-prefix-map={work}=. ",
        1,
    )
    dsc_path.write_text(dsc_txt, encoding="utf-8")


def run_two_pass_build(
    work: Path,
    basetools_dir: Path,
    jobs: int,
    clang_bin: str | None,
) -> tuple[bytes, bytes, dict]:
    build_root = work / "Build/TB376FC"
    contract_dir = build_root / "Contract"
    contract_dir.mkdir(parents=True, exist_ok=True)
    header = contract_dir / "MinimalSecContract.h"
    out_dir = build_root / "RELEASE_CLANGDWARF"
    pe_path = out_dir / "AARCH64/TB376FCMinimalSec.efi"
    elf_path = out_dir / "AARCH64/Platforms/Lenovo/TB376FCPkg/GopCpuSec/DEBUG/TB376FCMinimalSec.dll"
    fd_path = out_dir / "FV/TB376FC_MINIMAL_DXE.fd"

    packages_path = os.pathsep.join(
        [
            str(work),
            str(work / "Mu_Basecore"),
            str(work / "ext_unixnu/package"),
            str(work / "ext_unixnu/DarwinBoot"),
        ]
    )
    path_parts = [
        str(basetools_dir / "BinWrappers/PosixLike"),
        str(basetools_dir / "Source/C/bin"),
    ]
    if clang_bin:
        path_parts.append(clang_bin)
    path_parts.append(os.environ.get("PATH", ""))

    env = dict(
        os.environ,
        WORKSPACE=str(work),
        PACKAGES_PATH=packages_path,
        EDK_TOOLS_PATH=str(basetools_dir),
        CONF_PATH=str(work / "Conf"),
        PYTHONPATH=str(basetools_dir / "Source/Python"),
        PATH=os.pathsep.join(path_parts),
        SOURCE_DATE_EPOCH="0",
        ZERO_AR_DATE="1",
        PYTHONDONTWRITEBYTECODE="1",
        LC_ALL="C",
    )
    env.pop("MAKE", None)
    if clang_bin:
        env["CLANGDWARF_BIN"] = clang_bin.rstrip("/") + "/"

    llvm_nm = str(Path(clang_bin) / "llvm-nm") if clang_bin and (Path(clang_bin) / "llvm-nm").is_file() else "llvm-nm"

    cmd = [
        sys.executable,
        "-B",
        str(basetools_dir / "Source/Python/build/build.py"),
        "-p",
        "Platforms/Lenovo/TB376FCPkg/TB376FC.dsc",
        "-a",
        "AARCH64",
        "-b",
        "RELEASE",
        "-t",
        "CLANGDWARF",
        "-n",
        str(jobs),
        "-D",
        "MINIMAL_SEC_CONTRACT_BUILD=1",
    ]

    def execute_pass(values: tuple[int, int]) -> tuple[bytes, Path]:
        header.write_text(
            f"#define MINIMAL_SEC_ENTRY_RVA {values[0]}\n#define MINIMAL_SEC_IMAGE_SIZE {values[1]}\n",
            encoding="utf-8",
        )
        subprocess.run(cmd + ["clean"], cwd=work, env=env, check=True, stdout=subprocess.DEVNULL)
        subprocess.run(cmd, cwd=work, env=env, check=True)
        saved_elf = contract_dir / f"pass_{values[0]}_{values[1]}.dll"
        shutil.copyfile(elf_path, saved_elf)
        return pe_path.read_bytes(), saved_elf

    pass1_pe, pass1_elf = execute_pass((0, 0))
    expected = pe_info(pass1_pe)[:2]
    verify_payload(pass1_elf, pass1_pe, (0, 0), llvm_nm=llvm_nm)

    pass2_pe, pass2_elf = execute_pass(expected)
    verify_stable(expected, pe_info(pass2_pe)[:2])
    syms = verify_payload(pass2_elf, pass2_pe, None, llvm_nm=llvm_nm)

    fd_bytes = fd_path.read_bytes()
    verify_fd(fd_bytes, pass2_pe)

    user_tok = os.environ.get("USER", "")
    verify_binary_no_host_paths(pass2_pe, "TB376FCMinimalSec.efi", extra_forbidden=(str(work), user_tok))
    verify_binary_no_host_paths(fd_bytes, "TB376FC_MINIMAL_DXE.fd", extra_forbidden=(str(work), user_tok))

    meta = {
        "entry_rva": expected[0],
        "image_size": expected[1],
        "symbols": syms,
        "sec_bytes": len(pass2_pe),
        "sec_sha256": sha256_bytes(pass2_pe),
        "fd_bytes": len(fd_bytes),
        "fd_sha256": sha256_bytes(fd_bytes),
    }
    return pass2_pe, fd_bytes, meta


def parse_args(argv: Sequence[str] | None = None) -> argparse.Namespace:
    ap = argparse.ArgumentParser(description="Deterministic two-pass UEFI firmware builder for TB376FC.")
    ap.add_argument(
        "--unixnu-root",
        type=Path,
        default=Path(os.environ.get("UNIXNU_ROOT", "")) if os.environ.get("UNIXNU_ROOT") else None,
        required="UNIXNU_ROOT" not in os.environ,
        help="Path to UniXNU checkout providing package/UniXNUPkg and drivers/DarwinBoot.",
    )
    ap.add_argument(
        "--unixnu-patches-dir",
        type=Path,
        default=None,
        help="Optional path to UniXNU-tb376fc/patches/unixnu (auto-discovered if sibling checkout exists).",
    )
    ap.add_argument(
        "--mu-basecore",
        type=Path,
        default=REPO_ROOT / "Mu_Basecore",
        help="Path to clean Mu_Basecore@64f4789 checkout (default: ./Mu_Basecore).",
    )
    ap.add_argument(
        "--clang-bin",
        default=os.environ.get("CLANGDWARF_BIN"),
        help="Optional directory containing clang, ld.lld, llvm-nm, and llvm-ar.",
    )
    ap.add_argument("--out-dir", type=Path, required=True, help="Output directory for SEC .efi, DXE .fd, and manifest.")
    ap.add_argument("-j", "--jobs", type=int, default=os.cpu_count() or 4)
    ap.add_argument(
        "--verify-determinism",
        action="store_true",
        help="Build twice in two distinct scratch directory paths and assert bit-exact SHA-256 identity.",
    )
    return ap.parse_args(argv)


def main(argv: Sequence[str] | None = None) -> int:
    args = parse_args(argv)
    unixnu_root = args.unixnu_root.resolve()
    mu_basecore = args.mu_basecore.resolve()
    out_dir = args.out_dir.resolve()

    try:
        rel = out_dir.relative_to(REPO_ROOT)
        if not rel.parts or rel.parts[0] not in ("build", "out", "Build"):
            raise SystemExit(f"ERROR: --out-dir inside repository must live under build/ or out/ (got {out_dir})")
    except ValueError:
        pass

    if not (mu_basecore / "MdePkg/MdePkg.dec").is_file():
        raise SystemExit(
            f"ERROR: Mu_Basecore not initialized at {mu_basecore}; run 'git submodule update --init --recursive'"
        )
    if (mu_basecore / ".git").exists():
        head = subprocess.check_output(["git", "-C", str(mu_basecore), "rev-parse", "HEAD"], text=True).strip()
        if head != EXPECTED_MU_COMMIT:
            raise SystemExit(f"ERROR: Mu_Basecore HEAD {head} != expected {EXPECTED_MU_COMMIT}")

    if not (unixnu_root / "package/UniXNUPkg/UniXNUPkg.dec").is_file():
        raise SystemExit(f"ERROR: --unixnu-root missing package/UniXNUPkg/UniXNUPkg.dec: {unixnu_root}")
    if not (unixnu_root / "drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.inf").is_file():
        raise SystemExit(
            f"ERROR: --unixnu-root missing drivers/DarwinBoot/DarwinBootPkg/Driver/DarwinBoot.inf: {unixnu_root}"
        )

    patches_dir = args.unixnu_patches_dir.resolve() if args.unixnu_patches_dir else None
    if patches_dir is None:
        sibling = REPO_ROOT.parent / "UniXNU-tb376fc/patches/unixnu"
        if sibling.is_dir():
            patches_dir = sibling

    out_dir.mkdir(parents=True, exist_ok=True)
    bt_cache = Path(tempfile.gettempdir()) / f"uefi-tb376fc-basetools-{EXPECTED_MU_COMMIT[:12]}"
    basetools_dir = ensure_basetools_c_bins(mu_basecore, bt_cache, args.jobs)

    with tempfile.TemporaryDirectory(prefix="tb376fc-uefi-a-") as td1:
        work1 = Path(td1) / "ws"
        stage_workspace(work1, mu_basecore, unixnu_root, patches_dir, basetools_dir)
        sec1, fd1, meta1 = run_two_pass_build(work1, basetools_dir, args.jobs, args.clang_bin)

    if args.verify_determinism:
        with tempfile.TemporaryDirectory(prefix="tb376fc-uefi-determinism-second-workspace-b-") as td2:
            work2 = Path(td2) / "nested/deep/ws"
            stage_workspace(work2, mu_basecore, unixnu_root, patches_dir, basetools_dir)
            sec2, fd2, meta2 = run_two_pass_build(work2, basetools_dir, args.jobs, args.clang_bin)
        if sec1 != sec2 or fd1 != fd2:
            raise SystemExit(
                f"ERROR: Determinism check failed:\n"
                f"  run1 SEC={meta1['sec_sha256']} FD={meta1['fd_sha256']}\n"
                f"  run2 SEC={meta2['sec_sha256']} FD={meta2['fd_sha256']}"
            )

    sec_out = out_dir / "TB376FCMinimalSec.efi"
    fd_out = out_dir / "TB376FC_MINIMAL_DXE.fd"
    manifest_out = out_dir / "uefi-build-manifest.json"
    sec_out.write_bytes(sec1)
    fd_out.write_bytes(fd1)

    manifest = {
        "status": "PASS",
        "platform": "TB376FC",
        "soc": "SM8735P",
        "mu_basecore_commit": EXPECTED_MU_COMMIT,
        "determinism_verified_2x": bool(args.verify_determinism),
        "zero_host_paths_verified": True,
        "sec": {
            "name": "TB376FCMinimalSec.efi",
            "bytes": meta1["sec_bytes"],
            "sha256": meta1["sec_sha256"],
            "entry_rva": meta1["entry_rva"],
            "image_size": meta1["image_size"],
        },
        "fd": {
            "name": "TB376FC_MINIMAL_DXE.fd",
            "bytes": meta1["fd_bytes"],
            "sha256": meta1["fd_sha256"],
        },
        "checks": {
            "stable_two_pass_sec_contract": True,
            "elf_allocated_sections_covered": True,
            "fd_fv_and_ffs_checksums_valid": True,
            "fd_unique_direct_sec_pe32": True,
            "zero_leaked_host_paths": True,
        },
    }
    manifest_out.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n", encoding="utf-8")
    print(
        f"[UEFI-OK] SEC={sec_out.name} ({meta1['sec_bytes']} B, sha256={meta1['sec_sha256']}) "
        f"FD={fd_out.name} ({meta1['fd_bytes']} B, sha256={meta1['fd_sha256']}) "
        f"det2x={bool(args.verify_determinism)}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
