#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Unit tests for SEC two-pass PE/FV contract verifier and binary path-leak guard."""

from __future__ import annotations

import struct
import sys
import unittest
from pathlib import Path

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))

import build_uefi  # noqa: E402


class SecContractTests(unittest.TestCase):
    def _encode_contract_block(self, entry_rva: int, image_size: int) -> bytes:
        words = [0xD503201F] * 15  # ARM64 NOPs
        words[0] = 0xD280000A | ((entry_rva & 0xFFFF) << 5)
        words[1] = 0xF2A0000A | (((entry_rva >> 16) & 0xFFFF) << 5)
        words[9] = 0xD280000A | ((image_size & 0xFFFF) << 5)
        words[10] = 0xF2A0000A | (((image_size >> 16) & 0xFFFF) << 5)
        return struct.pack("<15I", *words)

    def test_sec_machine_words_accept_exact_binding_and_reject_tamper(self) -> None:
        code = self._encode_contract_block(0x800, 0x9000)
        build_uefi.verify_sec_machine_words(code, 0x800, 0x9000)
        with self.assertRaises(ValueError):
            build_uefi.verify_sec_machine_words(code, 0x804, 0x9000)
        with self.assertRaises(ValueError):
            build_uefi.verify_sec_machine_words(code, 0x800, 0xA000)

    def test_verify_stable_rejects_zero_or_divergent_passes(self) -> None:
        build_uefi.verify_stable((0x800, 0x9000), (0x800, 0x9000))
        with self.assertRaises(ValueError):
            build_uefi.verify_stable((0, 0x9000), (0, 0x9000))
        with self.assertRaises(ValueError):
            build_uefi.verify_stable((0x800, 0x9000), (0x800, 0xA000))

    def test_binary_host_path_guard_rejects_unix_and_windows_paths(self) -> None:
        clean_blob = b"MZ\x00\x00TB376FCMinimalSec.dll\x00=== TB376FC UEFI ==="
        build_uefi.verify_binary_no_host_paths(clean_blob, "test.efi", extra_forbidden=("secretuser",))
        for bad in (b"/ho" + b"me/alice/ws/foo.dll", b"/tm" + b"p/ws/bar.dll", b"secretuser"):
            with self.assertRaises(ValueError):
                build_uefi.verify_binary_no_host_paths(clean_blob + bad, "test.efi", extra_forbidden=("secretuser",))

    def test_patch_build_rule_injects_relative_genfw_and_zero_flag(self) -> None:
        sample = """[Dynamic-Library-File]
    <Command.GCC, Command.CLANGDWARF>
        "$(OBJCOPY)" $(OBJCOPY_STRIPFLAG) ${src}
        "$(GENFW)" -e $(MODULE_TYPE) -o ${dst} ${src} $(GENFW_FLAGS)
        $(CP) ${dst} $(DEBUG_DIR)
"""
        patched = build_uefi.patch_build_rule_zero_debug(sample)
        self.assertIn('cd $(DEBUG_DIR) && "$(GENFW)" -e $(MODULE_TYPE) -o ${dst} $(MODULE_NAME).dll $(GENFW_FLAGS)', patched)
        self.assertIn('"$(GENFW)" -z -o ${dst} ${dst}', patched)


if __name__ == "__main__":
    unittest.main()
