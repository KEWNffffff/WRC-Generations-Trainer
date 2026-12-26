#!/usr/bin/env python3
"""
Read-only verification of WRCG.exe PE .text section, SHA-256 integrity,
and uniqueness of all 3 wildcarded AOB patch signatures before and after
in-memory simulated patching. NEVER modifies WRCG.exe on disk.
"""

from __future__ import annotations

import hashlib
import os
import struct
import sys
from dataclasses import dataclass
from typing import List, Optional, Tuple

EXPECTED_SHA256 = "c2d711be210f4e1ea0e97882d070c359e66703cc6c40d39d9fc0e5faf7824d2d"


@dataclass(frozen=True)
class PatchSpec:
    patch_id: str
    pattern: str
    expected_rva: int
    patch_offset: int
    orig_bytes: bytes
    patch_bytes: bytes


PATCH_SPECS: List[PatchSpec] = [
    PatchSpec(
        patch_id="timer_update_addss",
        pattern="F3 0F 10 44 24 60 48 8D 15 ?? ?? ?? ?? ?? ?? ?? ?? 48 8D 4C 24 68 F3 0F 11 44 24 60 E8 ?? ?? ?? ??",
        expected_rva=0x115A660,
        patch_offset=13,
        orig_bytes=bytes.fromhex("F3 0F 58 C6"),
        patch_bytes=bytes.fromhex("90 90 90 90"),
    ),
    PatchSpec(
        patch_id="timer_qpc_jitter_jbe",
        pattern="48 8D 8B E0 02 00 00 E8 ?? ?? ?? ?? 0F 57 C9 0F 2F C1 ?? ?? ?? ?? ?? ?? 48 8B 0D ?? ?? ?? ?? F3 0F 10 41 48",
        expected_rva=0x115A809,
        patch_offset=18,
        orig_bytes=bytes.fromhex("0F 86 DC 00 00 00"),
        patch_bytes=bytes.fromhex("E9 DD 00 00 00 90"),
    ),
    PatchSpec(
        patch_id="chrono_state_movss",
        pattern="80 BB 9C 00 00 00 00 74 5D 80 BB 9D 00 00 00 00 75 54 49 8B CE E8 ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? F3 0F 58 80 D8 9B 00 00 ?? ?? ?? ?? ?? ?? ?? ??",
        expected_rva=0x85AB67,
        patch_offset=41,
        orig_bytes=bytes.fromhex("F3 0F 11 80 D8 9B 00 00"),
        patch_bytes=bytes.fromhex("90 90 90 90 90 90 90 90"),
    ),
]


def parse_aob(pattern: str) -> List[Optional[int]]:
    parsed: List[Optional[int]] = []
    for tok in pattern.strip().split():
        if tok in ("?", "??"):
            parsed.append(None)
        else:
            if len(tok) != 2:
                raise ValueError(f"Invalid AOB token: {tok!r}")
            parsed.append(int(tok, 16))
    if not parsed:
        raise ValueError("Empty AOB pattern")
    return parsed


def find_longest_fixed_run(pat: List[Optional[int]]) -> Tuple[int, bytes]:
    best_start = -1
    best_len = 0
    cur_start = -1
    cur_len = 0
    for i, val in enumerate(pat):
        if val is not None:
            if cur_len == 0:
                cur_start = i
            cur_len += 1
            if cur_len > best_len:
                best_start = cur_start
                best_len = cur_len
        else:
            cur_len = 0
    if best_len == 0:
        raise ValueError("All-wildcard AOB pattern is not allowed")
    fixed_bytes = bytes(pat[best_start : best_start + best_len])  # type: ignore[arg-type]
    return best_start, fixed_bytes


def scan_aob(buf: bytes | bytearray, pat: List[Optional[int]]) -> List[int]:
    pat_len = len(pat)
    if len(buf) < pat_len:
        return []

    anchor_offset, anchor_bytes = find_longest_fixed_run(pat)
    matches: List[int] = []
    search_pos = anchor_offset
    max_start = len(buf) - pat_len

    while True:
        idx = buf.find(anchor_bytes, search_pos)
        if idx == -1:
            break
        start = idx - anchor_offset
        if start > max_start:
            break
        matched = True
        for j, expected in enumerate(pat):
            if expected is not None and buf[start + j] != expected:
                matched = False
                break
        if matched:
            matches.append(start)
        search_pos = idx + 1

    return matches


def parse_pe_text_section(pe_data: bytes) -> Tuple[int, int, int, int]:
    if len(pe_data) < 0x40 or pe_data[:2] != b"MZ":
        raise ValueError("Not a valid MZ executable")
    e_lfanew = struct.unpack_from("<I", pe_data, 0x3C)[0]
    if pe_data[e_lfanew : e_lfanew + 4] != b"PE\x00\x00":
        raise ValueError("Not a valid PE header")

    num_sections = struct.unpack_from("<H", pe_data, e_lfanew + 6)[0]
    opt_header_size = struct.unpack_from("<H", pe_data, e_lfanew + 20)[0]
    magic = struct.unpack_from("<H", pe_data, e_lfanew + 24)[0]
    if magic != 0x20B:
        raise ValueError(f"Expected PE32+ (x64) optional header, got 0x{magic:x}")

    sec_table_offset = e_lfanew + 24 + opt_header_size
    for i in range(num_sections):
        off = sec_table_offset + i * 40
        raw_name = pe_data[off : off + 8].split(b"\x00", 1)[0]
        if raw_name == b".text":
            vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", pe_data, off + 8)
            return vaddr, vsize, rptr, rsize

    raise ValueError(".text section not found")


def resolve_default_wrcg_path() -> str:
    script_dir = os.path.dirname(os.path.abspath(__file__))
    return os.path.abspath(os.path.join(script_dir, "..", "..", "WRCG.exe"))


def main() -> int:
    wrcg_path = sys.argv[1] if len(sys.argv) > 1 else resolve_default_wrcg_path()
    if not os.path.isfile(wrcg_path):
        print(f"FAIL: WRCG.exe not found at: {wrcg_path}", file=sys.stderr)
        return 1

    with open(wrcg_path, "rb") as f:
        pe_data = f.read()

    actual_sha256 = hashlib.sha256(pe_data).hexdigest().lower()
    if actual_sha256 != EXPECTED_SHA256:
        print(
            f"FAIL: SHA-256 mismatch!\n  expected: {EXPECTED_SHA256}\n  actual:   {actual_sha256}",
            file=sys.stderr,
        )
        return 1
    print(f"[PASS] WRCG.exe SHA-256 verified (unmodified): {actual_sha256}")

    text_vaddr, text_vsize, text_rptr, text_rsize = parse_pe_text_section(pe_data)
    scan_size = min(text_vsize, text_rsize) if text_vsize > 0 else text_rsize
    text_bytes = pe_data[text_rptr : text_rptr + scan_size]
    print(
        f"[INFO] .text section: VA=0x{text_vaddr:x}, VirtualSize=0x{text_vsize:x}, "
        f"RawPtr=0x{text_rptr:x}, RawSize=0x{text_rsize:x}, ScanSize=0x{len(text_bytes):x}"
    )

    # 1. Verify original unpatched .text matches
    parsed_patterns = [(spec, parse_aob(spec.pattern)) for spec in PATCH_SPECS]
    patched_text = bytearray(text_bytes)

    for spec, pat in parsed_patterns:
        matches = scan_aob(text_bytes, pat)
        if len(matches) != 1:
            print(
                f"FAIL: [{spec.patch_id}] expected 1 AOB match in unpatched .text, got {len(matches)}",
                file=sys.stderr,
            )
            return 1

        match_off = matches[0]
        actual_rva = text_vaddr + match_off
        if actual_rva != spec.expected_rva:
            print(
                f"FAIL: [{spec.patch_id}] RVA mismatch: expected 0x{spec.expected_rva:x}, got 0x{actual_rva:x}",
                file=sys.stderr,
            )
            return 1

        patch_start = match_off + spec.patch_offset
        actual_orig = text_bytes[patch_start : patch_start + len(spec.orig_bytes)]
        if actual_orig != spec.orig_bytes:
            print(
                f"FAIL: [{spec.patch_id}] origBytes mismatch at RVA 0x{actual_rva + spec.patch_offset:x}: "
                f"expected {spec.orig_bytes.hex(' ')}, got {actual_orig.hex(' ')}",
                file=sys.stderr,
            )
            return 1

        print(
            f"[PASS] [{spec.patch_id}] unique match at RVA 0x{actual_rva:x}, "
            f"origBytes ({len(spec.orig_bytes)}B) verified at +0x{spec.patch_offset:x}"
        )

        # Apply simulated patch in memory copy only
        patched_text[patch_start : patch_start + len(spec.patch_bytes)] = spec.patch_bytes

    # 2. Verify all 3 wildcarded AOBs still match uniquely after patching
    for spec, pat in parsed_patterns:
        matches = scan_aob(patched_text, pat)
        if len(matches) != 1:
            print(
                f"FAIL: [{spec.patch_id}] expected 1 AOB match in patched .text copy, got {len(matches)}",
                file=sys.stderr,
            )
            return 1

        actual_rva = text_vaddr + matches[0]
        if actual_rva != spec.expected_rva:
            print(
                f"FAIL: [{spec.patch_id}] post-patch RVA mismatch: expected 0x{spec.expected_rva:x}, got 0x{actual_rva:x}",
                file=sys.stderr,
            )
            return 1

        patch_start = matches[0] + spec.patch_offset
        actual_patched = bytes(patched_text[patch_start : patch_start + len(spec.patch_bytes)])
        if actual_patched != spec.patch_bytes:
            print(
                f"FAIL: [{spec.patch_id}] post-patch bytes mismatch: "
                f"expected {spec.patch_bytes.hex(' ')}, got {actual_patched.hex(' ')}",
                file=sys.stderr,
            )
            return 1

        print(
            f"[PASS] [{spec.patch_id}] post-patch wildcard AOB remains unique at RVA 0x{actual_rva:x}"
        )

    print("ALL WRCG.exe AOB VERIFICATION CHECKS PASSED.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
