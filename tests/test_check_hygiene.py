#!/usr/bin/env python3
# SPDX-License-Identifier: BSD-2-Clause-Patent
"""Unit tests for tools/check_hygiene.py.

Synthetic violation fixtures are constructed programmatically so this test file
itself remains 100% clean when scanned by check_hygiene.py without exclusions.
"""

from __future__ import annotations

import contextlib
import io
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.dont_write_bytecode = True

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "tools"))

import check_hygiene  # noqa: E402


class TestCheckHygiene(unittest.TestCase):
    def test_clean_hardware_and_spec_tokens_allowed(self) -> None:
        clean_samples = [
            "/* SM8735P Adreno 825 GPU RBBM/CP/GMEM driver */",
            "const uint32_t clk_mhz = 680; // 680 MHz, PM8550 rail, 24 MHz QTimer",
            "enum PowerState { P0 = 0, P1 = 1, P2 = 2, P3 = 3, P4 = 4 };",
            "/* Display P3 gamut, P010 / P016 YUV, FP16 / FP32 / FP64, VP9, BPP24 */",
            "/* Vulkan formats: R8, R16, R16Unorm, R16Float, R32Float, R8G8B8A8 */",
            "/* ARM64 / ARM64e, I2C, SPI, QUP5, QUP12, USB3, GPIO135, DP1.4, HBR3 */",
            "/* Compatible with Apple M4 / iPad Pro M4 and AdrenoMetal M4.8 -> M5.0 */",
            "/* Upstream reference: PR #77, PR #79, PR #84, issue #123 */",
            "/* Standard POSIX paths: /dev/null, /dev/zero, /dev/urandom, $HOME/work */",
            "/* Timestamp 01:25:07, IPv6 fe80::1, C++ std::vector, UUID 550e8400-e29b-41d4-a716-446655440000 */",
            "/* Placeholder command: fastboot -s <serial> boot boot.img_template */",
            "/* Placeholder command: adb -s $DEVICE_SERIAL shell uname -a */",
            "/* Waveforms and wavetables for audio DSP, phase-locked loop (PLL) */",
            "/* Qualcomm DP P0 hardware registers: p0Ctrl, p0IntfCfg, p0DtoCtrl, p0Stream */",
            "/* Hardware macros & SoC terms: TB376FC_DP_P0_STREAM_CTRL, TB376FC_DP_P0_INTF_CONFIG, M31, NIST P-256 */",
            "/* Architecture terms: SMMU Stage-1, Gunyah EL2 Stage-2, USB Tier-1/Tier-2 Hub, 2-stage latch */",
        ]
        joined = "\n".join(clean_samples)
        violations = check_hygiene.scan_text(joined, "drivers/gpu/adreno_rbbm.cpp")
        self.assertEqual(violations, [], f"Unexpected false positives: {violations}")

    def test_blocks_sprint_and_phase_leaks_in_text(self) -> None:
        cases = [
            ("p" + "14-section-a/usb-dp", "sprint-section-path"),
            ("p" + "15-complete/gpu-metal", "sprint-phase-dir"),
            ("p" + "14-final-production", "sprint-phase-dir"),
            ("m" + "10-" + "p" + "3-complete", "sprint-milestone-dir"),
            ("m" + "4-1/extracted", "sprint-milestone-dir"),
            ("p" + "2s2 bringup", "sprint-phase-stage"),
            ("offline-" + "sprint notes", "sprint-offline-run"),
            ("over" + "night job", "sprint-batch-run"),
            ("daytime-" + "r" + "18 log", "sprint-daytime-run"),
            ("standby-" + "t4/audio", "sprint-standby-track"),
            ("standby-" + "p2/sensors", "sprint-standby-track"),
            ("Wa" + "ve 3 rollout", "sprint-wave"),
            ("Wa" + "ve6 patch", "sprint-wave"),
            ("spri" + "nt-4 cleanup", "sprint-numbered"),
            ("see #" + "2321 for details", "internal-board-ref"),
            ("see #" + "1945 discussion", "internal-board-ref"),
            ("extern void tb376fc_dp_audio_" + "p" + "15_init(void);", "phase-tag-delimited"),
            ("class Tb376fcDpAudio" + "P" + "15Device {};", "phase-tag-symbol"),
            ("static bool " + "p" + "15CamGpuSyncOn(void);", "phase-tag-symbol"),
            ("static void " + "p" + "28BcsSetSessionHook(void);", "phase-tag-symbol"),
            ("static IMP g" + "P" + "28OrigSetSession;", "phase-tag-symbol"),
            ("class Tb376fcAudio2" + "P" + "7Device {};", "phase-tag-symbol"),
            ("void tb376fc_audio_" + "p" + "7_start(void);", "phase-tag-single-delimited"),
            ("Milestone " + "M" + "9 complete", "milestone-tag"),
            ("Milestone " + "M" + "10 target", "milestone-tag"),
            ("Run " + "R" + "18-A passed", "run-tag"),
            ("Run " + "R" + "22 verified", "run-tag"),
            ("Run " + "R" + "28-C clean", "run-tag"),
            ("checked " + "r" + "28c output", "run-tag"),
            ("checked " + "r" + "3b-rot capture", "run-tag"),
            ("verified " + "R" + "-OSS10 image", "run-tag"),
            ("checked " + "r" + "-oss7b smoke", "run-tag"),
            ("scenario " + "R" + "5-C active", "run-tag"),
            ("PASS: " + "Governor " + "W4 ok", "run-tag"),
            ("// " + "Track " + "P7: pool accounting", "sprint-track-tag"),
            ("// " + "Track " + "P1-BT: scanner", "sprint-track-tag"),
            ("// " + "Track " + "A1: standby", "sprint-track-tag"),
            ("// " + "Track " + "B: vfs probe", "sprint-track-tag"),
            ("// " + "Track " + "11: sensors", "sprint-track-tag"),
            ("// " + "W2" + "A-USB enable gate", "sprint-wave-code"),
            ("// " + "W2" + "B-SOC levers", "sprint-wave-code"),
            ("// " + "S2-" + "01 bt quiesce", "sprint-step-tag"),
            ("// " + "P1-" + "2 status line", "sprint-step-tag"),
            ("// same as " + "P8" + "/TB376FC", "sprint-step-tag"),
            ("// " + "P2-" + "Stage2 fix", "phase-stage-tag"),
            ("// " + "P3 " + "Stage 3b llcc", "phase-stage-tag"),
            ("// " + "P8 " + "Pillar 2 guard", "phase-stage-tag"),
            ("inline bool " + "p" + "7StartsWithCaseInsensitive(const char *a);", "phase-tag-symbol"),
            ("struct " + "P" + "7MmioWin {};", "phase-tag-symbol"),
            ("// " + "OTG-" + "P0" + "-1 port power", "subsystem-phase-item"),
            ("// " + "OTG-" + "P1" + "-2 trace bridge", "subsystem-phase-item"),
            ("// " + "PWR-" + "P2" + "-1 drain policy", "subsystem-phase-item"),
            ("// " + "P1-" + "CLK-1 sentinel", "phase-audit-item"),
            ("// " + "P1-" + "TU-1 teardown", "phase-audit-item"),
            ("// " + "P2-" + "SHIM-1 wrapper", "phase-audit-item"),
            ("/* " + "Stage " + "W2 BAR mapped */", "stage-letter-tag"),
            ("/* " + "Stage " + "A1 Dual-PAS */", "stage-letter-tag"),
            ("// " + "Slice " + "W2" + "A-GPU suite", "sprint-slice-log-tag"),
            ('IOLog("[tb376fc-' + 'bt][' + 'p7] ok");', "sprint-slice-log-tag"),
            ('IOLog("[tb376fc-' + 'bt][' + 'batch3] ok");', "sprint-slice-log-tag"),
            ("wired into pack_" + "unified_p7.py", "sprint-slice-log-tag"),
            ("flag --with-" + "p1-wifi enabled", "sprint-slice-log-tag"),
            ("// calibrated from " + "Boot " + "64", "internal-boot-seq"),
            ("// verified in " + "Boots " + "141..146", "internal-boot-seq"),
            ("return TB376FC_" + "P0_ERR_SHNGDAT_FORMAT;", "phase-storage-macro"),
        ]
        for sample, expected_rule in cases:
            with self.subTest(sample=sample):
                violations = check_hygiene.scan_text(sample, "docs/notes.md")
                rules = {v.rule for v in violations}
                self.assertIn(
                    expected_rule,
                    rules,
                    f"Expected rule {expected_rule!r} for {sample!r}, got {violations}",
                )

    def test_blocks_sprint_leaks_in_filenames(self) -> None:
        bad_paths = [
            "drivers/audio/Tb376fcDpAudio" + "P" + "15.cpp",
            "drivers/camera/Tb376fcCamera" + "P" + "14Core.cpp",
            "docs/daytime-" + "r" + "19-notes.md",
            "drivers/power/standby-" + "t1/keys.cpp",
            "drivers/gpu/libAdreno.a",
            "docs/capture.png",
            "out/boot.img",
            "drivers/gpu/shader.air",
            "drivers/gpu/default.metallib",
            "firmware/restore." + "ipsw",
        ]
        for rel in bad_paths:
            with self.subTest(rel=rel):
                violations = check_hygiene.scan_path_name(rel)
                self.assertTrue(
                    len(violations) > 0,
                    f"Expected path violation for {rel!r}",
                )

    def test_blocks_privacy_and_machine_leaks(self) -> None:
        cases = [
            ("path = /ho" + "me/alice/project/src", "privacy-home-path"),
            ("path = /Us" + "ers/bob/Desktop", "privacy-home-path"),
            ("path = C:\\Us" + "ers\\carol\\repo", "privacy-home-path"),
            ("disk = /d" + "ev/nvme0n1p2", "privacy-block-device"),
            ("disk = /d" + "ev/sda1", "privacy-block-device"),
            ("disk = /d" + "ev/disk3s1", "privacy-block-device"),
            ("mac = aa:bb:" + "cc:dd:ee:ff", "privacy-mac-address"),
            ("mac = 01-23-" + "45-67-89-ab", "privacy-mac-address"),
            ("ad" + "b -s ZX9912AB shell id", "privacy-cli-serial"),
            ("fast" + "boot -s DEV123456 boot", "privacy-cli-serial"),
            ("img = iPad_18.0_Restore." + "ipsw", "privacy-ipsw-ref"),
            ("-----BEG" + "IN RSA PRIVATE KEY-----", "privacy-private-key"),
        ]
        for sample, expected_rule in cases:
            with self.subTest(sample=sample):
                violations = check_hygiene.scan_text(sample, "tools/script.sh")
                rules = {v.rule for v in violations}
                self.assertIn(
                    expected_rule,
                    rules,
                    f"Expected rule {expected_rule!r} for {sample!r}, got {violations}",
                )

    def test_gitignore_wildcard_ipsw_not_flagged(self) -> None:
        violations = check_hygiene.scan_text("*.ipsw\n*.img\n*.bin\n", ".gitignore")
        self.assertEqual(violations, [])

    def test_blocks_binary_magic_and_nul_blobs(self) -> None:
        blobs = [
            ("macho_le64", b"\xcf\xfa\xed\xfe" + b"\x00" * 60),
            ("macho_fat", b"\xca\xfe\xba\xbe" + b"\x00" * 60),
            ("android_boot", b"ANDROID!" + b"\x00" * 60),
            ("elf", b"\x7fELF" + b"\x00" * 60),
            ("archive", b"!<arch>\n" + b"foo/" + b" " * 56),
            ("png", b"\x89PNG\r\n\x1a\n" + b"\x00" * 32),
            ("zip_ipsw", b"PK\x03\x04" + b"\x00" * 32),
            ("pe_uefi", b"MZ" + b"\x00" * 58 + (64).to_bytes(4, "little") + b"PE\x00\x00"),
            ("llvm_air", b"BC\xc0\xde" + b"\x01\x02\x03\x04"),
            ("metallib", b"MTLB" + b"\x01\x02\x03\x04"),
            ("nul_blob", b"hello\x00world"),
            ("late_nul_blob", b"A" * 10000 + b"\x00" + b"B" * 64),
        ]
        for name, data in blobs:
            with self.subTest(blob=name):
                violations = check_hygiene.check_binary_magic(data, f"drivers/{name}.txt")
                self.assertTrue(
                    any(v.rule == "binary-blob" for v in violations),
                    f"Expected binary-blob violation for {name}, got {violations}",
                )

    def test_extra_forbidden_env_and_cli(self) -> None:
        secret = "SecretHost" + "Token42"
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "docs").mkdir()
            (root / "docs" / "clean.md").write_text(
                f"Configured for {secret} locally.\n", encoding="utf-8"
            )

            # Without extra-forbidden, synthetic token passes.
            _, clean_v = check_hygiene.scan_repository(root)
            self.assertEqual(clean_v, [])

            # With extra-forbidden via TB376FC_EXTRA_FORBIDDEN, token is blocked (case-insensitive).
            env = dict(os.environ)
            env["TB376FC_EXTRA_FORBIDDEN"] = "other_token:" + secret.lower()
            proc = subprocess.run(
                [sys.executable, str(REPO_ROOT / "tools" / "check_hygiene.py"), "--root", str(root), "--json"],
                capture_output=True,
                text=True,
                env=env,
            )
            self.assertEqual(proc.returncode, 1)
            payload = json.loads(proc.stdout)
            self.assertFalse(payload["ok"])
            self.assertTrue(any(v["rule"] == "extra-forbidden" for v in payload["violations"]))

    def test_commit_msg_check(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            msg_file = Path(td) / "COMMIT_EDITMSG"
            msg_file.write_text(
                "feat(audio): add DisplayPort audio driver\n\n# Comment with " + "P" + "15 ignored\n",
                encoding="utf-8",
            )
            rc_ok = check_hygiene.main(["--check-commit-msg", str(msg_file), "--quiet"])
            self.assertEqual(rc_ok, 0)

            msg_file.write_text(
                "fix: port " + "P" + "15 change from #" + "2321\n",
                encoding="utf-8",
            )
            buf = io.StringIO()
            with contextlib.redirect_stderr(buf):
                rc_bad = check_hygiene.main(["--check-commit-msg", str(msg_file), "--quiet"])
            self.assertEqual(rc_bad, 1)
            self.assertIn("internal-board-ref", buf.getvalue())

    def test_staged_mode_in_git_repo(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            subprocess.run(["git", "-C", str(root), "init", "-b", "main"], check=True, capture_output=True)
            (root / "good.c").write_text("int ok = 1;\n", encoding="utf-8")
            (root / "bad.c").write_text("/* " + "P" + "14 leak */\n", encoding="utf-8")
            subprocess.run(["git", "-C", str(root), "add", "good.c"], check=True, capture_output=True)

            # Staged only sees good.c -> PASS
            count_staged, v_staged = check_hygiene.scan_repository(root, staged_only=True)
            self.assertEqual(count_staged, 1)
            self.assertEqual(v_staged, [])

            # Full repo scan sees untracked bad.c -> FAIL
            count_all, v_all = check_hygiene.scan_repository(root, staged_only=False)
            self.assertEqual(count_all, 2)
            self.assertTrue(len(v_all) > 0)

    def test_staged_mode_scans_index_blob_not_working_tree(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            subprocess.run(["git", "-C", str(root), "init", "-b", "main"], check=True, capture_output=True)
            # 1. Stage a leaked file, then clean working tree without re-staging -> --staged MUST still fail!
            leak_f = root / "leak.c"
            leak_f.write_text("/* " + "P" + "14 leak */\n", encoding="utf-8")
            subprocess.run(["git", "-C", str(root), "add", "leak.c"], check=True, capture_output=True)
            leak_f.write_text("int clean = 1;\n", encoding="utf-8")

            count_staged, v_staged = check_hygiene.scan_repository(root, staged_only=True)
            self.assertEqual(count_staged, 1)
            self.assertTrue(
                any(v.rule == "phase-tag-delimited" for v in v_staged),
                f"Expected staged index blob leak to be caught, got {v_staged}",
            )

            # 2. Re-stage clean content, then add an unstaged leak in working tree -> --staged PASS, full FAIL
            subprocess.run(["git", "-C", str(root), "add", "leak.c"], check=True, capture_output=True)
            leak_f.write_text("/* " + "P" + "14 unstaged */\n", encoding="utf-8")
            count_clean, v_clean = check_hygiene.scan_repository(root, staged_only=True)
            self.assertEqual(count_clean, 1)
            self.assertEqual(v_clean, [])

            _, v_wt = check_hygiene.scan_repository(root, staged_only=False)
            self.assertTrue(any(v.rule == "phase-tag-delimited" for v in v_wt))

    def test_itanium_mangled_ptr_exemption_is_strict(self) -> None:
        # Genuine Apple IOKit Itanium C++ ABI mangled pointer-to-type parameter encodings.
        allowed_mangled = [
            "__ZN18IOTimerEventSource4initEjP8OSObjectPFvS1_PS_E",
            "__ZN12IODMACommand24prepareWithSpecificationEPFbPS_NS_9Segment64EPvjEPKNS_14SegmentOptionsEjP8IOMapperyybb",
            "__ZN18IODTPlatformExpert18writeNVRAMPropertyEP15IORegistryEntryPK8OSSymbolP6OSData",
            "__ZN12IOUserClient14externalMethodEjP25IOExternalMethodArgumentsP24IOExternalMethodDispatchP8OSObjectPv",
            "__ZN9IOService15serviceMatchingEPK8OSStringP12OSDictionary",
            "_ZN9IOService15serviceMatchingEPK8OSStringP12OSDictionary",
        ]
        violations = check_hygiene.scan_text("\n".join(allowed_mangled), "patches/unixnu/kits-XnuPrelink.patch")
        self.assertEqual(violations, [], f"Unexpected false positives on Itanium ABI symbols: {violations}")

        # Must still block sprint phase tags inside nested names, bogus suffixes, or same-line leaks.
        blocked_cases = [
            "__ZN22Tb376fcDpAudio" + "P" + "15Device4initEv",
            "__ZN9IOService4initEj" + "P" + "15Bad",
            "__ZN9IOService15serviceMatchingEPK8OSStringP12OSDictionary // Tb376fcAudio" + "P" + "15Fix",
        ]
        for sample in blocked_cases:
            with self.subTest(sample=sample):
                v = check_hygiene.scan_text(sample, "drivers/test.cpp")
                self.assertTrue(
                    any(x.rule == "phase-tag-symbol" for x in v),
                    f"Expected phase-tag-symbol violation for {sample!r}, got {v}",
                )

    def test_sprint_prefix_filenames_blocked(self) -> None:
        blocked = [
            "drivers/storage/" + "M" + "4VerifiedMemory.c",
            "drivers/audio/" + "P" + "14Audio.cpp",
            "tools/" + "R" + "12Pack.py",
            "tools/" + "Wave" + "2Helper.py",
            "tools/" + "Stage" + "6Loader.S",
        ]
        for path in blocked:
            with self.subTest(path=path):
                v = check_hygiene.scan_path_name(path)
                self.assertTrue(
                    any(x.rule == "path-sprint-prefix" for x in v),
                    f"Expected path-sprint-prefix violation for {path!r}, got {v}",
                )

        allowed = [
            "drivers/storage/Tb376fcVerifiedMemory.c",
            "drivers/storage/Tb376fcMemoryBounds.h",
            "drivers/display/dpu/LegacyDisplaySupport.cpp",
            "tools/codesign4k.py",
        ]
        for path in allowed:
            with self.subTest(path=path):
                self.assertEqual(check_hygiene.scan_path_name(path), [])

    def test_symlink_target_scanned_for_leaks(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "docs").mkdir()
            (root / "docs" / "real.md").write_text("Clean doc.\n", encoding="utf-8")
            os.symlink("real.md", root / "docs" / "clean_link.md")

            # Clean relative symlink passes.
            count_ok, v_ok = check_hygiene.scan_repository(root)
            self.assertEqual(count_ok, 2)
            self.assertEqual(v_ok, [])

            # Symlink pointing to a user home directory is caught without dereferencing.
            os.symlink("/ho" + "me/alice/secret/file.txt", root / "docs" / "bad_link.txt")
            count_bad, v_bad = check_hygiene.scan_repository(root)
            self.assertEqual(count_bad, 3)
            self.assertTrue(
                any(v.rule == "symlink-privacy-home-path" for v in v_bad),
                f"Expected symlink-privacy-home-path violation, got {v_bad}",
            )

    def test_unlisted_large_c_byte_array_blocked(self) -> None:
        row = "    " + ", ".join(f"0x{i & 0xff:02x}u" for i in range(16)) + ",\n"
        blob_c = "/* SPDX-License-Identifier: BSD-2-Clause-Patent */\nconst unsigned char kBlob[] = {\n" + (row * 40) + "};\n"
        v = check_hygiene.scan_bytes(blob_c.encode("utf-8"), "drivers/foo/EmbeddedBlob.c")
        self.assertTrue(
            any(x.rule == "c-byte-array-blob" for x in v),
            f"Expected c-byte-array-blob violation, got {v}",
        )
        small_c = "/* SPDX-License-Identifier: BSD-2-Clause-Patent */\nconst unsigned char kSmall[] = {\n" + (row * 4) + "};\n"
        self.assertEqual(
            [x for x in check_hygiene.scan_bytes(small_c.encode("utf-8"), "drivers/foo/SmallTable.c") if x.rule == "c-byte-array-blob"],
            [],
        )

    def test_repository_itself_is_clean(self) -> None:
        count, violations = check_hygiene.scan_repository(REPO_ROOT)
        self.assertGreaterEqual(count, 3)
        self.assertEqual(violations, [], f"Repository has hygiene violations: {violations}")


if __name__ == "__main__":
    unittest.main()
