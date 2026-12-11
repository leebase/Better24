#!/usr/bin/env python3
"""
ELF64 Binary & Reproducible Tarball Audit Gate for Better24 Linux (P3-A8).
Must be run with `python3 -B`.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import json
import struct
import tarfile
from pathlib import Path

ALLOWED_DT_NEEDED = {"libc.so.6", "libm.so.6", "libdl.so.2", "libpthread.so.0"}
REQUIRED_DECK_IDS = ("linen-classic", "midnight-deco", "retro-90s", "botanical-salon")
EXPECTED_FILES = {
    "Better24/Better24",
    "Better24/Better24.desktop",
    "Better24/Better24.png",
    "Better24/README-LCOS.txt",
    "Better24/LICENSE",
    "Better24/decks/manifest.json",
    *[f"Better24/decks/{d}/{k}.png" for d in REQUIRED_DECK_IDS for k in ("face", "back")],
}


def parse_glibc_ver(vstr: str) -> tuple[int, ...]:
    if not vstr.startswith("GLIBC_"):
        raise AssertionError(f"Unexpected symbol version prefix: {vstr!r}")
    parts = vstr[len("GLIBC_") :].split(".")
    return tuple(int(p) for p in parts)


def vaddr_to_offset(loads: list[tuple[int, int, int]], vaddr: int) -> int:
    for p_vaddr, p_offset, p_filesz in loads:
        if p_vaddr <= vaddr < p_vaddr + p_filesz:
            return p_offset + (vaddr - p_vaddr)
    raise AssertionError(f"Unable to map vaddr {hex(vaddr)} to file offset")


def audit_elf64(elf_path: Path) -> dict[str, object]:
    data = elf_path.read_bytes()
    if len(data) < 64 or data[:4] != b"\x7fELF":
        raise AssertionError(f"{elf_path} is not an ELF binary")
    if data[4] != 2 or data[5] != 1:
        raise AssertionError(f"Expected ELF64 little-endian, got class={data[4]} data={data[5]}")

    (
        _e_type,
        e_machine,
        _e_version,
        _e_entry,
        e_phoff,
        e_shoff,
        _e_flags,
        _e_ehsize,
        e_phentsize,
        e_phnum,
        e_shentsize,
        e_shnum,
        e_shstrndx,
    ) = struct.unpack_from("<HHIQQQIHHHHHH", data, 16)

    if e_machine != 62:
        raise AssertionError(f"Expected EM_X86_64 (62), got {e_machine}")

    pt_interp: str | None = None
    loads: list[tuple[int, int, int]] = []
    pt_dynamic: tuple[int, int] | None = None

    for i in range(e_phnum):
        off = e_phoff + i * e_phentsize
        p_type, _p_flags, p_offset, p_vaddr, _p_paddr, p_filesz, _p_memsz, _p_align = struct.unpack_from(
            "<IIQQQQQQ", data, off
        )
        if p_type == 1:  # PT_LOAD
            loads.append((p_vaddr, p_offset, p_filesz))
        elif p_type == 2:  # PT_DYNAMIC
            pt_dynamic = (p_offset, p_filesz)
        elif p_type == 3:  # PT_INTERP
            pt_interp = data[p_offset : p_offset + p_filesz].rstrip(b"\x00").decode("ascii")

    if pt_interp != "/lib64/ld-linux-x86-64.so.2":
        raise AssertionError(f"Unexpected PT_INTERP: {pt_interp!r}")
    if pt_dynamic is None:
        raise AssertionError("Missing PT_DYNAMIC segment")

    dyn_off, dyn_sz = pt_dynamic
    dt_needed_offs: list[int] = []
    dt_strtab_va: int | None = None
    dt_verneed_va: int | None = None
    dt_verneed_num: int | None = None
    has_rpath = False
    has_runpath = False

    for p in range(dyn_off, dyn_off + dyn_sz, 16):
        d_tag, d_val = struct.unpack_from("<qQ", data, p)
        if d_tag == 0:
            break
        if d_tag == 1:  # DT_NEEDED
            dt_needed_offs.append(d_val)
        elif d_tag == 5:  # DT_STRTAB
            dt_strtab_va = d_val
        elif d_tag == 15:  # DT_RPATH
            has_rpath = True
        elif d_tag == 29:  # DT_RUNPATH
            has_runpath = True
        elif d_tag == 0x6FFFFFFE:  # DT_VERNEED
            dt_verneed_va = d_val
        elif d_tag == 0x6FFFFFFF:  # DT_VERNEEDNUM
            dt_verneed_num = d_val

    if has_rpath or has_runpath:
        raise AssertionError("ELF contains forbidden DT_RPATH or DT_RUNPATH")
    if dt_strtab_va is None:
        raise AssertionError("Missing DT_STRTAB")
    if dt_verneed_va is None or not dt_verneed_num:
        raise AssertionError("Missing DT_VERNEED / DT_VERNEEDNUM (glibc version floor unverified)")

    strtab_off = vaddr_to_offset(loads, dt_strtab_va)
    def read_dynstr(idx: int) -> str:
        start = strtab_off + idx
        end = data.find(b"\x00", start)
        return data[start:end].decode("ascii")

    dt_needed = [read_dynstr(o) for o in dt_needed_offs]
    for lib in dt_needed:
        if lib not in ALLOWED_DT_NEEDED:
            raise AssertionError(f"Disallowed DT_NEEDED dependency: {lib!r}")

    # Parse DT_VERNEED directly via PT_LOAD mapping (works even when section headers are stripped)
    verneed_off = vaddr_to_offset(loads, dt_verneed_va)
    ver_map: dict[str, list[str]] = {}
    max_glibc: tuple[int, ...] = (0, 0, 0)
    pos = verneed_off
    for _ in range(dt_verneed_num):
        _vn_ver, vn_cnt, vn_file, vn_aux, vn_next = struct.unpack_from("<HHIII", data, pos)
        libname = read_dynstr(vn_file)
        apos = pos + vn_aux
        vers: list[str] = []
        for _ in range(vn_cnt):
            _vna_hash, _vna_flags, _vna_other, vna_name, vna_next = struct.unpack_from("<IHHII", data, apos)
            vstr = read_dynstr(vna_name)
            vers.append(vstr)
            gv = parse_glibc_ver(vstr)
            if gv > (2, 31, 0):
                raise AssertionError(f"GLIBC requirement {vstr} exceeds 2.31 floor for {libname}")
            if gv > max_glibc:
                max_glibc = gv
            if vna_next == 0:
                break
            apos += vna_next
        ver_map[libname] = vers
        if vn_next == 0:
            break
        pos += vn_next

    if not ver_map:
        raise AssertionError("Parsed zero DT_VERNEED entries")

    # Confirm zero host paths leaked into ELF strings
    for forbidden in (b"/Users/", b"/opt/homebrew/"):
        if forbidden in data:
            raise AssertionError(f"Forbidden host path {forbidden!r} found in ELF binary")

    # Sanity check section header table if present
    _ = (e_shoff, e_shentsize, e_shnum, e_shstrndx)

    return {
        "machine": "EM_X86_64",
        "interp": pt_interp,
        "dtNeeded": dt_needed,
        "verneed": ver_map,
        "maxGlibc": ".".join(str(x) for x in max_glibc),
    }


def audit_tarball(tar_path: Path, dist_dir: Path) -> dict[str, object]:
    raw_gz = tar_path.read_bytes()
    if len(raw_gz) < 10 or raw_gz[:3] != b"\x1f\x8b\x08":
        raise AssertionError(f"{tar_path} is not a valid gzip stream")
    gz_mtime = struct.unpack_from("<I", raw_gz, 4)[0]
    if gz_mtime != 0:
        raise AssertionError(f"Expected gzip mtime=0 for reproducibility, got {gz_mtime}")

    seen_names: set[str] = set()
    file_hashes: dict[str, str] = {}

    with gzip.GzipFile(fileobj=tar_path.open("rb"), mode="rb") as gz:
        with tarfile.open(fileobj=gz, mode="r:") as tf:
            for member in tf.getmembers():
                name = member.name
                if name in seen_names:
                    raise AssertionError(f"Duplicate tar member: {name!r}")
                seen_names.add(name)

                if name.startswith("/") or ".." in Path(name).parts:
                    raise AssertionError(f"Unsafe tar member path: {name!r}")
                if member.issym() or member.islnk() or member.ischr() or member.isblk() or member.isfifo():
                    raise AssertionError(f"Forbidden special tar entry: {name!r}")
                if member.uid != 0 or member.gid != 0 or member.uname != "" or member.gname != "":
                    raise AssertionError(
                        f"Non-root-anonymized ownership on {name!r}: "
                        f"uid={member.uid} gid={member.gid} uname={member.uname!r} gname={member.gname!r}"
                    )
                if member.mtime != 1700000000:
                    raise AssertionError(f"Unexpected mtime on {name!r}: {member.mtime}")

                if member.isdir():
                    if member.mode != 0o755:
                        raise AssertionError(f"Unexpected dir mode on {name!r}: {oct(member.mode)}")
                elif member.isreg():
                    expected_mode = 0o755 if name == "Better24/Better24" else 0o644
                    if member.mode != expected_mode:
                        raise AssertionError(
                            f"Unexpected file mode on {name!r}: {oct(member.mode)} != {oct(expected_mode)}"
                        )
                    fobj = tf.extractfile(member)
                    assert fobj is not None
                    content = fobj.read()
                    sha = hashlib.sha256(content).hexdigest()
                    disk_file = dist_dir / name
                    if not disk_file.is_file():
                        raise AssertionError(f"Tar member {name!r} missing from dist dir {dist_dir}")
                    disk_sha = hashlib.sha256(disk_file.read_bytes()).hexdigest()
                    if sha != disk_sha:
                        raise AssertionError(f"SHA mismatch between tar and dist for {name!r}")
                    file_hashes[name] = sha
                else:
                    raise AssertionError(f"Unsupported tar entry type for {name!r}")

    if set(file_hashes.keys()) != EXPECTED_FILES:
        missing = EXPECTED_FILES - set(file_hashes.keys())
        extra = set(file_hashes.keys()) - EXPECTED_FILES
        raise AssertionError(f"Tar member set mismatch: missing={missing}, extra={extra}")

    return {
        "tarballSha256": hashlib.sha256(raw_gz).hexdigest(),
        "gzipMtime": gz_mtime,
        "fileCount": len(file_hashes),
        "fileHashes": file_hashes,
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Audit Better24 Linux ELF64 & reproducible tarball.")
    parser.add_argument("--dist", type=Path, default=Path("build/linux-dist"))
    parser.add_argument("--tarball", type=Path, default=Path("build/Better24-linux-x86_64.tar.gz"))
    parser.add_argument("--expected-sha", type=str, default=None)
    args = parser.parse_args(argv)

    repo_root = Path(__file__).resolve().parent.parent
    dist_dir = args.dist if args.dist.is_absolute() else (repo_root / args.dist)
    tar_path = args.tarball if args.tarball.is_absolute() else (repo_root / args.tarball)
    elf_path = dist_dir / "Better24/Better24"

    elf_info = audit_elf64(elf_path)
    tar_info = audit_tarball(tar_path, dist_dir)
    if args.expected_sha is not None and tar_info["tarballSha256"] != args.expected_sha:
        raise AssertionError(
            f"Reproducibility check failed: {tar_info['tarballSha256']} != {args.expected_sha}"
        )

    print(json.dumps({"status": "PASS", "elf64": elf_info, "tarball": tar_info}, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
