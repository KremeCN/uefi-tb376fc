#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Repository hygiene checker for uefi-tb376fc.

Enforces clean open-source standards before every commit:
  1. Blocks internal sprint/phase naming leaks in file paths, symbols, logs,
     comments, and documentation while preserving genuine hardware/ARM/spec
     identifiers (e.g. MHz, PM8550, RBBM, P0..P4, P010, ARM64, I2C, SPI,
     USB3, GPIO, DP1.4, FP16, R16, R32, M4, M5.0, PR #77).
  2. Blocks privacy and machine-specific leaks using generic patterns only
     (home directory paths, host block devices, MAC addresses, hardcoded CLI
     device serials, concrete IPSW filenames, private keys, and optional local
     tokens via TB376FC_EXTRA_FORBIDDEN).
  3. Blocks compiled binaries, Mach-O/ELF/PE/archive/Android-boot blobs,
     images, logs, crash dumps, and IPSW artifacts from entering the tree.
"""

from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
from dataclasses import asdict, dataclass
from pathlib import Path
from typing import Iterable, Sequence

sys.dont_write_bytecode = True

# Directories never walked when running outside git ls-files.
SKIP_DIRS = frozenset({".git", "__pycache__", "build", "out", ".cache", ".venv"})

# Artifact extensions that must never be committed to the source repository.
FORBIDDEN_EXTENSIONS = frozenset(
    {
        ".a",
        ".air",
        ".bin",
        ".bmp",
        ".crash",
        ".dll",
        ".dmg",
        ".dylib",
        ".efi",
        ".elf",
        ".fd",
        ".fv",
        ".img",
        ".ips",
        ".ipsw",
        ".jpeg",
        ".jpg",
        ".kext",
        ".log",
        ".metallib",
        ".ngpuadd2",
        ".o",
        ".obj",
        ".otgr",
        ".panic",
        ".pcap",
        ".pcapng",
        ".pcm",
        ".pe32",
        ".pkg",
        ".png",
        ".ppm",
        ".raw",
        ".so",
        ".tar",
        ".tgz",
        ".trustcache",
        ".wav",
        ".xz",
        ".yuv",
        ".zip",
        ".zst",
    }
)

# Magic byte prefixes indicating binary/firmware/media blobs.
BINARY_MAGIC_PREFIXES: tuple[tuple[bytes, str], ...] = (
    (b"\xfe\xed\xfa\xce", "Mach-O 32-bit BE binary"),
    (b"\xce\xfa\xed\xfe", "Mach-O 32-bit LE binary"),
    (b"\xfe\xed\xfa\xcf", "Mach-O 64-bit BE binary"),
    (b"\xcf\xfa\xed\xfe", "Mach-O 64-bit LE binary"),
    (b"\xca\xfe\xba\xbe", "Mach-O universal/fat binary"),
    (b"\xbe\xba\xfe\xca", "Mach-O universal/fat binary"),
    (b"\xca\xfe\xba\xbf", "Mach-O 64-bit universal/fat binary"),
    (b"\xbf\xba\xfe\xca", "Mach-O 64-bit universal/fat binary"),
    (b"ANDROID!", "Android boot image"),
    (b"\x7fELF", "ELF binary"),
    (b"!<arch>\n", "static archive (.a)"),
    (b"\x89PNG\r\n\x1a\n", "PNG image"),
    (b"\xff\xd8\xff", "JPEG image"),
    (b"PK\x03\x04", "ZIP/IPSW archive"),
    (b"\x1f\x8b\x08", "gzip archive"),
    (b"\xfd7zXZ\x00", "XZ archive"),
    (b"\x28\xb5\x2f\xfd", "Zstandard archive"),
    (b"bplist00", "binary property list"),
    (b"BC\xc0\xde", "LLVM/AIR bitcode"),
    (b"MTLB", "Apple Metal library"),
)

# Text & path regex rules: (rule_id, description, compiled_regex)
HYGIENE_RULES: tuple[tuple[str, str, re.Pattern[str]], ...] = (
    # --- Internal sprint / phase / workflow leak rules ---
    (
        "sprint-section-path",
        "internal sprint section tag",
        re.compile(r"(?i)(?<![a-z0-9])p\d+-section-[a-z0-9]+(?![a-z0-9])"),
    ),
    (
        "sprint-phase-dir",
        "internal phase directory/image tag",
        re.compile(
            r"(?i)(?<![a-z0-9])p\d+-(?:complete|final-production|over"
            r"night|daytime|candidate)(?![a-z0-9])"
        ),
    ),
    (
        "sprint-milestone-dir",
        "internal milestone directory tag",
        re.compile(r"(?i)(?<![a-z0-9])m\d+-(?:p\d+|\d+)(?![a-z0-9])"),
    ),
    (
        "sprint-phase-stage",
        "internal phase-stage tag",
        re.compile(r"(?i)(?<![a-z0-9])p\d+s\d+(?![a-z0-9])"),
    ),
    (
        "sprint-offline-run",
        "internal offline bringup tag",
        re.compile(r"(?i)(?<![a-z0-9])offline[-_ ]" r"sprint(?![a-z0-9])"),
    ),
    (
        "sprint-batch-run",
        "internal batch run tag",
        re.compile(r"(?i)(?<![a-z0-9])over" r"night(?![a-z0-9])"),
    ),
    (
        "sprint-daytime-run",
        "internal daytime run tag",
        re.compile(r"(?i)(?<![a-z0-9])daytime[-_]r\d+[a-z]?(?![a-z0-9])"),
    ),
    (
        "sprint-standby-track",
        "internal standby track tag",
        re.compile(r"(?i)(?<![a-z0-9])standby[-_][tp]\d+(?![a-z0-9])"),
    ),
    (
        "sprint-wave",
        "internal wave tag",
        re.compile(r"(?i)(?<![a-z0-9])wave[-_ ]?\d+(?![a-z0-9])"),
    ),
    (
        "sprint-numbered",
        "internal numbered sprint tag",
        re.compile(r"(?i)(?<![a-z0-9])sprint[-_ ]?\d+(?![a-z0-9])"),
    ),
    (
        "internal-board-ref",
        "internal message board reference",
        re.compile(r"(?<![0-9a-fA-F&/])#[1-9][0-9]{3,4}(?![0-9a-fA-F])"),
    ),
    (
        "phase-tag-delimited",
        "internal double-digit phase tag",
        re.compile(r"(?<![A-Za-z0-9])[Pp][1-3][0-9](?![A-Za-z0-9])"),
    ),
    (
        "phase-tag-symbol",
        "internal phase suffix/prefix in identifier",
        re.compile(
            r"(?:(?<=[a-z0-9])(?<![A-Z])P(?:[5-9]|[1-3][0-9])(?=[A-Z_.\-/]|$))"
            r"|(?:(?<![A-Za-z0-9_])[Pp](?:[5-9]|[1-3][0-9])(?=[A-Z]))"
        ),
    ),
    (
        "sprint-track-tag",
        "internal development track tag",
        re.compile(
            r"(?<![A-Za-z0-9_])Track\s+"
            r"(?:P\d+(?:-[A-Za-z0-9]+)?|[A-Z]\d+|[A-F](?=\b)|\d+|Stage\s+[0-9A-Za-z]+|Bug\s+\d+|ZERO-GHOSTING)"
            r"(?![A-Za-z0-9_])"
        ),
    ),
    (
        "sprint-wave-code",
        "internal wave subsystem tag",
        re.compile(
            r"(?<![A-Za-z0-9_])W[1-9][A-Za-z]?-"
            r"(?:SOC|GPU|USB|WIFI|DISP|TOUCH|CAM|AUD|SD|BT|PWR|DP|BOOT|CORE)"
            r"(?![A-Za-z0-9_])"
        ),
    ),
    (
        "sprint-step-tag",
        "internal standby-step or bare phase-item tag",
        re.compile(
            r"(?:(?<![A-Za-z0-9_])S2-[0-9]{2}(?![A-Za-z0-9_]))"
            r"|(?:(?<![A-Za-z0-9_])P[0-2]-\d+(?![A-Za-z0-9_]))"
            r"|(?:(?<![A-Za-z0-9_])P[5-9]/)"
        ),
    ),
    (
        "phase-stage-tag",
        "internal phase-stage or pillar tag",
        re.compile(
            r"(?<![A-Za-z0-9_])P\d+"
            r"(?:[- ]Stage[- ]?\d+[a-z]?|\s+(?:Display\s+)?Pillar\s+\d+)"
            r"(?![A-Za-z0-9_])"
        ),
    ),
    (
        "subsystem-phase-item",
        "internal subsystem phase audit tag",
        re.compile(
            r"(?<![A-Za-z0-9_])"
            r"(?:OTG|PWR|SENS|USB|BT|WIFI|AUD|CAM|GPU|UFS|VPU|IMU|HID|DISP|DPU|SD|CLK|TU|SHIM|TOUCH|KEYS|BL)"
            r"-P\d+-\d+(?![A-Za-z0-9_])"
        ),
    ),
    (
        "phase-audit-item",
        "internal phase audit item tag",
        re.compile(
            r"(?<![A-Za-z0-9_])P\d+-"
            r"(?:CLK|TU|SHIM|CAM|BT|SD|WIFI|IMU|SNS|VPU|UFS|GPU|AUD|OTG|PWR|SENS|HID|TOUCH|KEYS|BL|DPU)"
            r"-\d+(?![A-Za-z0-9_])"
        ),
    ),
    (
        "stage-letter-tag",
        "internal bringup stage letter tag",
        re.compile(r"(?<![A-Za-z0-9_])Stage\s+[AW]\d+(?:\.\d+)?(?![A-Za-z0-9_])"),
    ),
    (
        "sprint-slice-log-tag",
        "internal slice, batch, or legacy pack tag",
        re.compile(
            r"(?:(?<![A-Za-z0-9_])Slice\s+W\d+[A-Z]?-[A-Z0-9]+(?![A-Za-z0-9_]))"
            r"|(?:\[tb376fc-[a-z0-9-]+\]\[(?:p[5-9]|batch\d+)\])"
            r"|(?:\[tb376fc-(?:disp-p[5-9][a-z]?|p0-persist)\])"
            r"|(?i:(?<![a-z0-9_])pack_unified_p\d+\.py(?![a-z0-9_]))"
            r"|(?i:(?<![a-z0-9_])--with-p\d+-[a-z0-9-]+(?![a-z0-9_]))"
        ),
    ),
    (
        "internal-boot-seq",
        "internal bringup boot-counter reference",
        re.compile(r"(?<![A-Za-z0-9_])Boots?\s+(?:[5-9]\d|1\d\d)(?:\.\.\d+)?(?![A-Za-z0-9_])"),
    ),
    (
        "phase-storage-macro",
        "internal phase-prefixed storage macro",
        re.compile(
            r"(?<![A-Za-z0-9_])TB376FC_P[0-9]+_"
            r"(?:ERR|FORMATS|HOST_SHIM|CANARY)[A-Z0-9_]*(?![A-Za-z0-9_])"
        ),
    ),
    (
        "phase-tag-single-delimited",
        "internal single-digit phase tag on bringup identifier",
        re.compile(
            r"(?i)(?<![a-z0-9])(?:tb376fc|boot|audio|disp|display|cam|camera|gpu|usb|dp|pmap)"
            r"(?:[-_][a-z0-9]+)*[-_]p[5-9](?![a-z0-9])"
        ),
    ),
    (
        "milestone-tag",
        "internal milestone tag",
        re.compile(
            r"(?:(?<![A-Za-z0-9])[Mm](?:[89]|1[0-9])(?![A-Za-z0-9]))"
            r"|(?:(?<=[a-z])M(?:[89]|1[0-9])(?=[A-Z_.\-/]|$))"
        ),
    ),
    (
        "run-tag",
        "internal hardware run tag",
        re.compile(
            r"(?:(?<![A-Za-z0-9])[Rr](?:1[7-9]|2[0-9]|3[01])(?:[-_]?[A-Fa-f])?(?![A-Za-z0-9]))"
            r"|(?:(?<![A-Za-z0-9])R[5-9]-[A-C](?![A-Za-z0-9]))"
            r"|(?:(?<![A-Za-z0-9])Governor\s+W\d+(?![A-Za-z0-9]))"
            r"|(?:(?<![A-Za-z0-9])r\d+[a-f][-_](?:rot|cam|dp|e2e|sim|fast|live|prod|boot)(?![A-Za-z0-9]))"
            r"|(?i:(?<![A-Za-z0-9])r-oss\d+[a-z]?(?![A-Za-z0-9]))"
        ),
    ),
    # --- Privacy & machine-specific leak rules (generic patterns only) ---
    (
        "privacy-home-path",
        "machine-specific user home directory path",
        re.compile(
            r"(?:(?<![A-Za-z0-9_])/(?:home|Users)/[A-Za-z0-9._-]+(?:/|(?=$|[\s'\"`)\]}:;,\r\n])))"
            r"|(?i:(?<![A-Za-z0-9_])[A-Z]:\\Users\\[A-Za-z0-9._-]+)"
        ),
    ),
    (
        "privacy-block-device",
        "host disk/partition device path",
        re.compile(
            r"(?<![A-Za-z0-9_])/dev/(?:nvme\d+n\d+(?:p\d+)?|sd[a-z]\d*|hd[a-z]\d*|"
            r"disk\d+(?:s\d+)?|mmcblk\d+(?:p\d+)?)(?![A-Za-z0-9_])"
        ),
    ),
    (
        "privacy-mac-address",
        "literal MAC address",
        re.compile(
            r"(?:(?<![0-9a-fA-F:])(?:[0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}(?![0-9a-fA-F:]))"
            r"|(?:(?<![0-9a-fA-F-])(?:[0-9a-fA-F]{2}-){5}[0-9a-fA-F]{2}(?![0-9a-fA-F-]))"
        ),
    ),
    (
        "privacy-cli-serial",
        "hardcoded device serial in adb/fastboot command",
        re.compile(r"(?i)\b(?:adb|fastboot)\s+-s\s+(?![<$%])[A-Za-z0-9]{6,32}\b"),
    ),
    (
        "privacy-ipsw-ref",
        "concrete IPSW filename or path",
        re.compile(r"(?i)(?<![*])[A-Za-z0-9_.,-]+\.ipsw(?![A-Za-z0-9_])"),
    ),
    (
        "privacy-private-key",
        "embedded private key material",
        re.compile(r"-----BEGIN (?:RSA |EC |DSA |OPENSSH |PGP )?PRIVATE KEY-----"),
    ),
)


@dataclass(frozen=True)
class Violation:
    path: str
    line: int
    rule: str
    message: str
    snippet: str = ""

    def format(self) -> str:
        loc = f"{self.path}:{self.line}" if self.line > 0 else self.path
        if self.snippet:
            return f"{loc}: [{self.rule}] {self.message} ({self.snippet})"
        return f"{loc}: [{self.rule}] {self.message}"


def parse_extra_forbidden(raw: str | None) -> tuple[str, ...]:
    """Parse colon/comma/newline-delimited local forbidden tokens."""
    if not raw:
        return ()
    tokens: list[str] = []
    for part in re.split(r"[:,\n\r]+", raw):
        tok = part.strip()
        if tok:
            tokens.append(tok)
    return tuple(dict.fromkeys(tokens))


def check_binary_magic(data: bytes, rel_path: str) -> list[Violation]:
    """Detect binary/firmware/media blobs from raw file bytes."""
    violations: list[Violation] = []
    if not data:
        return violations

    for magic, desc in BINARY_MAGIC_PREFIXES:
        if data.startswith(magic):
            violations.append(
                Violation(
                    path=rel_path,
                    line=0,
                    rule="binary-blob",
                    message=f"forbidden binary artifact ({desc})",
                )
            )
            return violations

    # PE/COFF/UEFI executable ("MZ" header with valid PE signature or NUL bytes).
    if len(data) >= 64 and data.startswith(b"MZ"):
        pe_off = int.from_bytes(data[60:64], "little")
        if 64 <= pe_off <= len(data) - 4 and data[pe_off : pe_off + 4] == b"PE\x00\x00":
            violations.append(
                Violation(
                    path=rel_path,
                    line=0,
                    rule="binary-blob",
                    message="forbidden binary artifact (PE/UEFI executable)",
                )
            )
            return violations

    if b"\x00" in data:
        violations.append(
            Violation(
                path=rel_path,
                line=0,
                rule="binary-blob",
                message="file contains NUL bytes (binary blob)",
            )
        )
    return violations


PATH_SPRINT_PREFIX_RE = re.compile(
    r"(?:^|/)(?:[MmPpRr]\d+|Wave\d+|Sprint\d+|Stage\d+)(?=[A-Z_.-])"
)


def scan_path_name(
    rel_path: str,
    extra_forbidden: Sequence[str] = (),
) -> list[Violation]:
    """Check a repository-relative path for forbidden extensions or naming leaks."""
    violations: list[Violation] = []
    norm = rel_path.replace("\\", "/")
    suffix = Path(norm).suffix.lower()
    if suffix in FORBIDDEN_EXTENSIONS:
        violations.append(
            Violation(
                path=norm,
                line=0,
                rule="forbidden-extension",
                message=f"forbidden artifact extension '{suffix}'",
            )
        )

    m_pfx = PATH_SPRINT_PREFIX_RE.search(norm)
    if m_pfx:
        violations.append(
            Violation(
                path=norm,
                line=0,
                rule="path-sprint-prefix",
                message="forbidden sprint/milestone/phase filename prefix in path",
                snippet=m_pfx.group(0).lstrip("/"),
            )
        )

    for rule_id, desc, pattern in HYGIENE_RULES:
        m = pattern.search(norm)
        if m:
            violations.append(
                Violation(
                    path=norm,
                    line=0,
                    rule=f"path-{rule_id}",
                    message=f"forbidden {desc} in path",
                    snippet=m.group(0),
                )
            )

    norm_lower = norm.lower()
    for token in extra_forbidden:
        if token.lower() in norm_lower:
            violations.append(
                Violation(
                    path=norm,
                    line=0,
                    rule="path-extra-forbidden",
                    message="matched TB376FC_EXTRA_FORBIDDEN token in path",
                )
            )
    return violations


ITANIUM_MANGLED_SYM_RE = re.compile(r"(?<![A-Za-z0-9_])_{1,2}ZN[0-9KVrRO][A-Za-z0-9_]+")
ITANIUM_PTR_LEN_RE = re.compile(r"^P([1-9][0-9]*)")

C_BYTE_ARRAY_EXTENSIONS = frozenset({
    ".c", ".cc", ".cpp", ".cxx", ".m", ".mm", ".h", ".hh", ".hpp", ".inc", ".inl",
})
DENSE_BYTE_TOKEN_RE = re.compile(
    r"\b(?:0x[0-9a-fA-F]{1,2}|(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d))[uUlL]*\b\s*(?:,|\})"
)
DENSE_BYTE_MIN_PER_LINE = 4
DENSE_BYTE_FILE_THRESHOLD = 512

# Audited self-authored C/C++ tables whose dense byte-literal count may exceed
# DENSE_BYTE_FILE_THRESHOLD: rel_path -> (max_allowed_bytes, provenance_note).
ALLOWED_DENSE_BYTE_ARRAY_FILES: dict[str, tuple[int, str]] = {
    "Platforms/Lenovo/TB376FCPkg/SafeDisplay.h": (
        1024,
        "8x16 ASCII console bitmap font table",
    ),
}


def check_c_byte_array_blobs(text: str, rel_path: str) -> list[Violation]:
    """Reject unlisted or oversized C/C++ byte-array dumps that could hide proprietary blobs."""
    norm = rel_path.replace("\\", "/")
    if Path(norm).suffix.lower() not in C_BYTE_ARRAY_EXTENSIONS:
        return []
    total = 0
    first_line = 0
    for lineno, line in enumerate(text.splitlines(), start=1):
        cnt = len(DENSE_BYTE_TOKEN_RE.findall(line))
        if cnt >= DENSE_BYTE_MIN_PER_LINE:
            if first_line == 0:
                first_line = lineno
            total += cnt
    if total < DENSE_BYTE_FILE_THRESHOLD:
        return []
    allow = ALLOWED_DENSE_BYTE_ARRAY_FILES.get(norm)
    if allow is None:
        return [
            Violation(
                path=norm,
                line=first_line,
                rule="c-byte-array-blob",
                message=(
                    f"unlisted large C/C++ byte initializer ({total} byte literals >= "
                    f"{DENSE_BYTE_FILE_THRESHOLD}); externalize firmware/calibration blobs "
                    "or register audited open-source provenance"
                ),
            )
        ]
    max_allowed, _note = allow
    if total > max_allowed:
        return [
            Violation(
                path=norm,
                line=first_line,
                rule="c-byte-array-blob",
                message=(
                    f"C/C++ byte initializer ({total} byte literals) exceeds audited "
                    f"ceiling ({max_allowed}) for {norm}"
                ),
            )
        ]
    return []


def _itanium_nested_name_end(sym: str) -> int | None:
    """Return index immediately after nested-name terminator 'E' in _ZN...E, or None."""
    if sym.startswith("__ZN"):
        i = 4
    elif sym.startswith("_ZN"):
        i = 3
    else:
        return None
    while i < len(sym) and sym[i] in "KVrRO":
        i += 1
    saw_component = False
    while i < len(sym):
        ch = sym[i]
        if ch == "E":
            return i + 1 if saw_component else None
        if ch.isdigit():
            j = i
            while j < len(sym) and sym[j].isdigit():
                j += 1
            length = int(sym[i:j])
            if length <= 0 or j + length > len(sym):
                return None
            i = j + length
            saw_component = True
        elif ch in "CD" and i + 1 < len(sym) and sym[i + 1] in "0123":
            i += 2
            saw_component = True
        else:
            return None
    return None


def _is_itanium_mangled_ptr_param(line: str, match_start: int, match_end: int) -> bool:
    """Return True if line[match_start:match_end] is a P<len><Type> param inside _ZN...E."""
    token = line[match_start:match_end]
    m_len = ITANIUM_PTR_LEN_RE.match(token)
    if not m_len:
        return False
    expected_len = int(m_len.group(1))
    for sym_match in ITANIUM_MANGLED_SYM_RE.finditer(line):
        s_start, s_end = sym_match.span()
        if not (s_start <= match_start and match_end <= s_end):
            continue
        sym = sym_match.group(0)
        nested_end = _itanium_nested_name_end(sym)
        if nested_end is None:
            return False
        rel_start = match_start - s_start
        rel_end = match_end - s_start
        # Only exempt parameter-type pointer encodings strictly after the nested-name 'E',
        # where the length prefix N matches at least N identifier chars of the pointed type.
        if rel_start < nested_end or rel_end + expected_len > len(sym):
            return False
        pointed = sym[rel_end : rel_end + expected_len]
        if pointed and (pointed[0].isalpha() or pointed[0] == "_"):
            return True
    return False


def scan_text(
    text: str,
    rel_path: str,
    extra_forbidden: Sequence[str] = (),
) -> list[Violation]:
    """Scan UTF-8 text content line-by-line for hygiene violations."""
    violations: list[Violation] = []
    norm = rel_path.replace("\\", "/")
    extra_lower = [tok.lower() for tok in extra_forbidden]

    for lineno, line in enumerate(text.splitlines(), start=1):
        for rule_id, desc, pattern in HYGIENE_RULES:
            for m in pattern.finditer(line):
                if rule_id == "phase-tag-symbol" and _is_itanium_mangled_ptr_param(
                    line, m.start(), m.end()
                ):
                    continue
                violations.append(
                    Violation(
                        path=norm,
                        line=lineno,
                        rule=rule_id,
                        message=f"forbidden {desc}",
                        snippet=m.group(0),
                    )
                )
                break
        if extra_lower:
            low = line.lower()
            for tok in extra_lower:
                if tok in low:
                    violations.append(
                        Violation(
                            path=norm,
                            line=lineno,
                            rule="extra-forbidden",
                            message="matched TB376FC_EXTRA_FORBIDDEN token",
                        )
                    )
    return violations


def scan_bytes(
    data: bytes,
    rel_path: str,
    extra_forbidden: Sequence[str] = (),
    *,
    is_symlink: bool = False,
) -> list[Violation]:
    """Scan a single path and its raw bytes (or symlink target bytes)."""
    violations = scan_path_name(rel_path, extra_forbidden=extra_forbidden)
    if is_symlink:
        target = data.decode("utf-8", errors="replace")
        for v in scan_text(target, rel_path, extra_forbidden=extra_forbidden):
            violations.append(
                Violation(
                    path=v.path,
                    line=0,
                    rule=f"symlink-{v.rule}",
                    message=f"{v.message} in symlink target",
                    snippet=v.snippet,
                )
            )
        return violations

    bin_violations = check_binary_magic(data, rel_path.replace("\\", "/"))
    if bin_violations:
        violations.extend(bin_violations)
        return violations

    text = data.decode("utf-8", errors="replace")
    violations.extend(check_c_byte_array_blobs(text, rel_path))
    violations.extend(scan_text(text, rel_path, extra_forbidden=extra_forbidden))
    return violations


def scan_file(
    file_path: Path,
    rel_path: str,
    extra_forbidden: Sequence[str] = (),
) -> list[Violation]:
    """Scan a single file or symlink (path, symlink target, binary magic, and text rules)."""
    if file_path.is_symlink():
        try:
            target = os.readlink(file_path)
        except OSError:
            return scan_path_name(rel_path, extra_forbidden=extra_forbidden)
        return scan_bytes(
            target.encode("utf-8", errors="surrogateescape"),
            rel_path,
            extra_forbidden=extra_forbidden,
            is_symlink=True,
        )
    if not file_path.is_file():
        return scan_path_name(rel_path, extra_forbidden=extra_forbidden)

    return scan_bytes(file_path.read_bytes(), rel_path, extra_forbidden=extra_forbidden)


def _scan_staged_index(
    root: Path,
    extra_forbidden: Sequence[str] = (),
) -> tuple[int, list[Violation]]:
    """Scan staged git index blobs directly (`git show :<path>` / `cat-file`) rather than working tree."""
    if not (root / ".git").exists():
        raise RuntimeError("--staged requires a git repository")

    diff_proc = subprocess.run(
        [
            "git",
            "-C",
            str(root),
            "diff",
            "--cached",
            "--name-only",
            "--diff-filter=ACMR",
            "-z",
        ],
        capture_output=True,
        check=True,
    )
    staged_paths = sorted(
        {
            p.decode("utf-8", errors="surrogateescape")
            for p in diff_proc.stdout.split(b"\x00")
            if p
        }
    )
    if not staged_paths:
        return 0, []

    stage_proc = subprocess.run(
        ["git", "-C", str(root), "ls-files", "--stage", "-z"],
        capture_output=True,
        check=True,
    )
    index_entries: dict[str, tuple[str, str]] = {}
    for rec in stage_proc.stdout.split(b"\x00"):
        if not rec or b"\t" not in rec:
            continue
        meta_b, path_b = rec.split(b"\t", 1)
        meta_parts = meta_b.decode("ascii", errors="replace").split()
        if len(meta_parts) >= 2:
            rel_key = path_b.decode("utf-8", errors="surrogateescape")
            index_entries[rel_key] = (meta_parts[0], meta_parts[1])

    violations: list[Violation] = []
    scanned = 0
    for rel in staged_paths:
        entry = index_entries.get(rel)
        if entry is None:
            continue
        mode, blob_oid = entry
        if mode == "160000":
            continue
        blob_proc = subprocess.run(
            ["git", "-C", str(root), "cat-file", "blob", blob_oid],
            capture_output=True,
            check=True,
        )
        violations.extend(
            scan_bytes(
                blob_proc.stdout,
                rel,
                extra_forbidden=extra_forbidden,
                is_symlink=(mode == "120000"),
            )
        )
        scanned += 1
    return scanned, violations


def discover_files(root: Path, staged_only: bool = False) -> list[Path]:
    """Return repository files to inspect (git-aware when .git is present)."""
    git_dir = root / ".git"
    if git_dir.exists():
        if staged_only:
            cmd = [
                "git",
                "-C",
                str(root),
                "diff",
                "--cached",
                "--name-only",
                "--diff-filter=ACMR",
                "-z",
            ]
        else:
            cmd = [
                "git",
                "-C",
                str(root),
                "ls-files",
                "--cached",
                "--others",
                "--exclude-standard",
                "-z",
            ]
        proc = subprocess.run(cmd, capture_output=True, check=True)
        rel_paths = [
            p.decode("utf-8", errors="surrogateescape")
            for p in proc.stdout.split(b"\x00")
            if p
        ]
        result: list[Path] = []
        for rel in sorted(set(rel_paths)):
            full = root / rel
            if full.is_symlink() or full.is_file():
                result.append(full)
        return result

    if staged_only:
        raise RuntimeError("--staged requires a git repository")

    files: list[Path] = []
    for dirpath, dirnames, filenames in os.walk(root):
        kept_dirs: list[str] = []
        for d in sorted(dirnames):
            if d in SKIP_DIRS:
                continue
            dfull = Path(dirpath) / d
            if dfull.is_symlink():
                files.append(dfull)
            else:
                kept_dirs.append(d)
        dirnames[:] = kept_dirs
        for fname in sorted(filenames):
            full = Path(dirpath) / fname
            if full.is_symlink() or full.is_file():
                files.append(full)
    return files


def scan_repository(
    root: Path,
    staged_only: bool = False,
    extra_forbidden: Sequence[str] = (),
) -> tuple[int, list[Violation]]:
    """Scan all selected files under root. Returns (files_scanned, violations)."""
    if staged_only:
        return _scan_staged_index(root, extra_forbidden=extra_forbidden)
    files = discover_files(root, staged_only=False)
    violations: list[Violation] = []
    for full in files:
        rel = full.relative_to(root).as_posix()
        violations.extend(scan_file(full, rel, extra_forbidden=extra_forbidden))
    return len(files), violations


def main(argv: Sequence[str] | None = None) -> int:
    default_root = Path(__file__).resolve().parent.parent
    parser = argparse.ArgumentParser(
        description="Check repository for sprint/phase leaks, privacy leaks, and binary blobs."
    )
    parser.add_argument(
        "--root",
        type=Path,
        default=default_root,
        help="Repository root to scan (default: parent of tools/).",
    )
    parser.add_argument(
        "--staged",
        action="store_true",
        help="Scan only git staged files.",
    )
    parser.add_argument(
        "--check-commit-msg",
        type=Path,
        default=None,
        help="Scan a commit message file instead of the repository tree.",
    )
    parser.add_argument(
        "--extra-forbidden",
        default="",
        help="Extra colon/comma-separated forbidden tokens (merged with TB376FC_EXTRA_FORBIDDEN).",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        dest="as_json",
        help="Emit machine-readable JSON output.",
    )
    parser.add_argument(
        "--quiet",
        action="store_true",
        help="Suppress summary output when clean.",
    )
    args = parser.parse_args(argv)

    env_extra = parse_extra_forbidden(os.environ.get("TB376FC_EXTRA_FORBIDDEN"))
    cli_extra = parse_extra_forbidden(args.extra_forbidden)
    extra_tokens = tuple(dict.fromkeys((*env_extra, *cli_extra)))

    if args.check_commit_msg is not None:
        if not args.check_commit_msg.is_file():
            print(f"error: commit message file not found: {args.check_commit_msg}", file=sys.stderr)
            return 2
        raw_msg = args.check_commit_msg.read_text(encoding="utf-8", errors="replace")
        # Strip git comment lines starting with '#'
        filtered = "\n".join(
            "" if line.lstrip().startswith("#") else line for line in raw_msg.splitlines()
        )
        violations = scan_text(filtered, "COMMIT_MSG", extra_forbidden=extra_tokens)
        files_scanned = 1
    else:
        root = args.root.resolve()
        if not root.is_dir():
            print(f"error: root directory not found: {root}", file=sys.stderr)
            return 2
        try:
            files_scanned, violations = scan_repository(
                root,
                staged_only=args.staged,
                extra_forbidden=extra_tokens,
            )
        except (OSError, RuntimeError, subprocess.CalledProcessError) as exc:
            print(f"error: {exc}", file=sys.stderr)
            return 2

    if args.as_json:
        payload = {
            "ok": len(violations) == 0,
            "files_scanned": files_scanned,
            "violations": [asdict(v) for v in violations],
        }
        print(json.dumps(payload, indent=2))
    else:
        if violations:
            for v in violations:
                print(v.format(), file=sys.stderr)
            print(
                f"FAIL: {len(violations)} hygiene violation(s) across {files_scanned} file(s).",
                file=sys.stderr,
            )
        elif not args.quiet:
            print(f"PASS: {files_scanned} file(s) scanned, 0 hygiene violations.")

    return 0 if not violations else 1


if __name__ == "__main__":
    raise SystemExit(main())
