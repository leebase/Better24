#!/usr/bin/env python3
"""
Deterministic NanoBanana 3 Deck & Icon Pipeline for Better24 Linux (P3-A3).
Uses Python 3 stdlib (zlib + struct) ONLY — zero Pillow / zero macOS-only sips.
Decodes 768x768 JPEGs via djpeg -rgb (ffmpeg fallback), applies exact integer
2x2 box-filter downsampling -> 384x384 RGBA8 PNGs; decodes 1024x1024 app icon
in pure Python zlib + 4x4 box-filter -> 256x256 Better24.png.
"""

from __future__ import annotations

import argparse
import gzip
import hashlib
import io
import json
import shutil
import struct
import subprocess
import sys
import tarfile
import zlib
from pathlib import Path
from typing import Any

PNG_SIG = b"\x89PNG\r\n\x1a\n"
REQUIRED_DECK_IDS = ("linen-classic", "midnight-deco", "retro-90s", "botanical-salon")


def png_chunk(chunk_type: bytes, data: bytes) -> bytes:
    crc = zlib.crc32(chunk_type + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + chunk_type + data + struct.pack(">I", crc)


def encode_rgba8_png(width: int, height: int, rgba: bytes) -> bytes:
    assert len(rgba) == width * height * 4
    stride = width * 4
    raw = bytearray((stride + 1) * height)
    for y in range(height):
        dst_off = y * (stride + 1)
        src_off = y * stride
        raw[dst_off] = 0  # Filter type 0 (None)
        raw[dst_off + 1 : dst_off + 1 + stride] = rgba[src_off : src_off + stride]

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    compressed = zlib.compress(bytes(raw), level=9)
    return PNG_SIG + png_chunk(b"IHDR", ihdr) + png_chunk(b"IDAT", compressed) + png_chunk(b"IEND", b"")


def _paeth_predictor(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def decode_png_to_rgba8(data: bytes) -> tuple[int, int, bytes]:
    if not data.startswith(PNG_SIG):
        raise ValueError("Invalid PNG signature")
    pos = len(PNG_SIG)
    width = height = bit_depth = color_type = comp = filt = interlace = -1
    saw_ihdr = False
    saw_iend = False
    idat_parts: list[bytes] = []

    while pos < len(data):
        if pos + 12 > len(data):
            raise ValueError("Truncated PNG chunk")
        length, ctype = struct.unpack(">I4s", data[pos : pos + 8])
        pos += 8
        if pos + length + 4 > len(data):
            raise ValueError("Truncated PNG chunk payload")
        payload = data[pos : pos + length]
        pos += length
        (crc_expected,) = struct.unpack(">I", data[pos : pos + 4])
        pos += 4
        if (zlib.crc32(ctype + payload) & 0xFFFFFFFF) != crc_expected:
            raise ValueError(f"CRC mismatch in chunk {ctype!r}")

        if not saw_ihdr:
            if ctype != b"IHDR" or length != 13:
                raise ValueError("IHDR must be first chunk")
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", payload)
            if width <= 0 or height <= 0 or bit_depth != 8 or color_type not in (2, 6):
                raise ValueError("Unsupported PNG IHDR format")
            if comp != 0 or filt != 0 or interlace != 0:
                raise ValueError("Unsupported PNG compression/filter/interlace")
            saw_ihdr = True
        elif ctype == b"IDAT":
            idat_parts.append(payload)
        elif ctype == b"IEND":
            saw_iend = True
            break

    if not saw_ihdr or not saw_iend or not idat_parts:
        raise ValueError("Incomplete PNG")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    raw = zlib.decompress(b"".join(idat_parts))
    if len(raw) != (stride + 1) * height:
        raise ValueError("Unexpected inflated PNG scanline length")

    recon = bytearray(stride * height)
    prev_row = bytearray(stride)
    for y in range(height):
        src_off = y * (stride + 1)
        ftype = raw[src_off]
        row = raw[src_off + 1 : src_off + 1 + stride]
        dst_off = y * stride
        if ftype == 0:
            recon[dst_off : dst_off + stride] = row
        elif ftype == 1:
            for i in range(stride):
                a = recon[dst_off + i - bpp] if i >= bpp else 0
                recon[dst_off + i] = (row[i] + a) & 0xFF
        elif ftype == 2:
            for i in range(stride):
                b = prev_row[i]
                recon[dst_off + i] = (row[i] + b) & 0xFF
        elif ftype == 3:
            for i in range(stride):
                a = recon[dst_off + i - bpp] if i >= bpp else 0
                b = prev_row[i]
                recon[dst_off + i] = (row[i] + ((a + b) >> 1)) & 0xFF
        elif ftype == 4:
            for i in range(stride):
                a = recon[dst_off + i - bpp] if i >= bpp else 0
                b = prev_row[i]
                c = prev_row[i - bpp] if i >= bpp else 0
                recon[dst_off + i] = (row[i] + _paeth_predictor(a, b, c)) & 0xFF
        else:
            raise ValueError(f"Unsupported PNG filter {ftype}")
        prev_row[:] = recon[dst_off : dst_off + stride]

    if color_type == 6:
        return width, height, bytes(recon)

    rgba = bytearray(width * height * 4)
    for idx in range(width * height):
        s = idx * 3
        d = idx * 4
        rgba[d] = recon[s]
        rgba[d + 1] = recon[s + 1]
        rgba[d + 2] = recon[s + 2]
        rgba[d + 3] = 255
    return width, height, bytes(rgba)


def parse_ppm_p6(ppm_bytes: bytes) -> tuple[int, int, bytes]:
    if not ppm_bytes.startswith(b"P6"):
        raise ValueError("Expected PPM P6 header from djpeg")
    tokens: list[bytes] = []
    pos = 2
    n = len(ppm_bytes)
    while len(tokens) < 3:
        while pos < n and ppm_bytes[pos] in b" \t\r\n":
            pos += 1
        if pos < n and ppm_bytes[pos] == ord("#"):
            while pos < n and ppm_bytes[pos] != ord("\n"):
                pos += 1
            continue
        start = pos
        while pos < n and ppm_bytes[pos] not in b" \t\r\n#":
            pos += 1
        if pos == start:
            raise ValueError("Malformed PPM header")
        tokens.append(ppm_bytes[start:pos])
    if pos >= n or ppm_bytes[pos] not in b" \t\r\n":
        raise ValueError("Missing whitespace after PPM maxval")
    pos += 1
    w = int(tokens[0])
    h = int(tokens[1])
    maxval = int(tokens[2])
    if maxval != 255:
        raise ValueError(f"Unsupported PPM maxval {maxval}")
    payload = ppm_bytes[pos:]
    if len(payload) != w * h * 3:
        raise ValueError(f"PPM payload length mismatch: got {len(payload)}, expected {w * h * 3}")
    return w, h, payload


def decode_jpeg_rgb(jpg_path: Path) -> tuple[int, int, bytes]:
    djpeg = shutil.which("djpeg")
    if djpeg:
        proc = subprocess.run([djpeg, "-rgb", str(jpg_path)], capture_output=True, check=False)
        if proc.returncode != 0:
            raise RuntimeError(f"djpeg failed on {jpg_path}: {proc.stderr.decode('utf-8', errors='replace')}")
        return parse_ppm_p6(proc.stdout)

    ffmpeg = shutil.which("ffmpeg")
    if ffmpeg:
        proc = subprocess.run(
            [ffmpeg, "-v", "error", "-i", str(jpg_path), "-f", "image2pipe", "-vcodec", "ppm", "-"],
            capture_output=True,
            check=False,
        )
        if proc.returncode != 0:
            raise RuntimeError(f"ffmpeg failed on {jpg_path}: {proc.stderr.decode('utf-8', errors='replace')}")
        return parse_ppm_p6(proc.stdout)

    raise RuntimeError("Neither djpeg nor ffmpeg found to decode NanoBanana 3 JPEG assets")


def downsample_rgb_2x2_to_rgba(width: int, height: int, rgb: bytes) -> tuple[int, int, bytes]:
    if width % 2 != 0 or height % 2 != 0:
        raise ValueError("Dimensions must be even for 2x2 box filter")
    out_w = width // 2
    out_h = height // 2
    out = bytearray(out_w * out_h * 4)
    row_stride = width * 3
    for oy in range(out_h):
        r0 = (oy * 2) * row_stride
        r1 = r0 + row_stride
        dst_row = oy * out_w * 4
        for ox in range(out_w):
            x0 = ox * 6
            x1 = x0 + 3
            d = dst_row + ox * 4
            out[d] = (rgb[r0 + x0] + rgb[r0 + x1] + rgb[r1 + x0] + rgb[r1 + x1] + 2) >> 2
            out[d + 1] = (rgb[r0 + x0 + 1] + rgb[r0 + x1 + 1] + rgb[r1 + x0 + 1] + rgb[r1 + x1 + 1] + 2) >> 2
            out[d + 2] = (rgb[r0 + x0 + 2] + rgb[r0 + x1 + 2] + rgb[r1 + x0 + 2] + rgb[r1 + x1 + 2] + 2) >> 2
            out[d + 3] = 255
    return out_w, out_h, bytes(out)


def downsample_rgba_4x4(width: int, height: int, rgba: bytes) -> tuple[int, int, bytes]:
    if width % 4 != 0 or height % 4 != 0:
        raise ValueError("Dimensions must be divisible by 4 for 4x4 box filter")
    out_w = width // 4
    out_h = height // 4
    out = bytearray(out_w * out_h * 4)
    row_stride = width * 4
    for oy in range(out_h):
        sy0 = oy * 4
        dst_row = oy * out_w * 4
        for ox in range(out_w):
            sx0 = ox * 4
            sr = sg = sb = sa = 0
            for dy in range(4):
                off = (sy0 + dy) * row_stride + sx0 * 4
                for _ in range(4):
                    sr += rgba[off]
                    sg += rgba[off + 1]
                    sb += rgba[off + 2]
                    sa += rgba[off + 3]
                    off += 4
            d = dst_row + ox * 4
            out[d] = (sr + 8) >> 4
            out[d + 1] = (sg + 8) >> 4
            out[d + 2] = (sb + 8) >> 4
            out[d + 3] = (sa + 8) >> 4
    return out_w, out_h, bytes(out)


def _srgb_channel_lum(c: int) -> float:
    s = c / 255.0
    return s / 12.92 if s <= 0.04045 else ((s + 0.055) / 1.055) ** 2.4


def relative_luminance_hex(hex_color: str) -> float:
    h = hex_color.lstrip("#")
    r, g, b = int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16)
    return 0.2126 * _srgb_channel_lum(r) + 0.7152 * _srgb_channel_lum(g) + 0.0722 * _srgb_channel_lum(b)


def contrast_ratio(hex1: str, hex2: str) -> float:
    l1 = relative_luminance_hex(hex1)
    l2 = relative_luminance_hex(hex2)
    hi, lo = (l1, l2) if l1 >= l2 else (l2, l1)
    return (hi + 0.05) / (lo + 0.05)


def build_linux_assets(repo_root: Path, out_dir: Path) -> dict[str, Any]:
    assets_dir = repo_root / "assets"
    src_manifest_path = assets_dir / "decks/manifest.json"
    icon_src_path = assets_dir / "icon/app-icon-1024.png"

    if not src_manifest_path.is_file():
        raise FileNotFoundError(f"Missing source deck manifest: {src_manifest_path}")
    if not icon_src_path.is_file():
        raise FileNotFoundError(f"Missing source icon: {icon_src_path}")

    src_manifest = json.loads(src_manifest_path.read_text(encoding="utf-8"))
    decks = src_manifest.get("decks", [])
    deck_ids = [d["id"] for d in decks]
    for req_id in REQUIRED_DECK_IDS:
        if req_id not in deck_ids:
            raise ValueError(f"Required deck ID {req_id!r} missing from manifest.json")

    decks_out = out_dir / "decks"
    decks_out.mkdir(parents=True, exist_ok=True)

    out_decks: list[dict[str, Any]] = []
    hashes: dict[str, str] = {}

    for deck in decks:
        did = deck["id"]
        face_rel = Path(deck["faceImage"])
        back_rel = Path(deck["backImage"])
        if face_rel.is_absolute() or back_rel.is_absolute() or ".." in face_rel.parts or ".." in back_rel.parts:
            raise ValueError(f"Invalid relative image path in deck {did!r}")

        face_src = assets_dir / "decks" / face_rel
        back_src = assets_dir / "decks" / back_rel
        if not face_src.is_file() or not back_src.is_file():
            raise FileNotFoundError(f"Missing deck images for {did!r}: {face_src}, {back_src}")

        # Verify WCAG 2.2 AA contrast for palette numerals and pips over cardBg
        pal = deck["palette"]
        c_primary = contrast_ratio(pal["inkPrimary"], pal["cardBg"])
        c_red = contrast_ratio(pal["inkRedAccent"], pal["cardBg"])
        c_pip = contrast_ratio(pal["pipColor"], pal["cardBg"])
        if c_primary < 4.5:
            raise ValueError(f"Deck {did} inkPrimary contrast {c_primary:.2f} < 4.5")
        if c_red < 4.5:
            raise ValueError(f"Deck {did} inkRedAccent contrast {c_red:.2f} < 4.5")
        if c_pip < 3.0:
            raise ValueError(f"Deck {did} pipColor contrast {c_pip:.2f} < 3.0")

        deck_sub = decks_out / did
        deck_sub.mkdir(parents=True, exist_ok=True)

        for kind, src_jpg in (("face", face_src), ("back", back_src)):
            w, h, rgb = decode_jpeg_rgb(src_jpg)
            if (w, h) != (768, 768):
                raise ValueError(f"Expected 768x768 for {src_jpg}, got {w}x{h}")
            dw, dh, rgba = downsample_rgb_2x2_to_rgba(w, h, rgb)
            if (dw, dh) != (384, 384):
                raise ValueError(f"Unexpected downsampled dims {dw}x{dh}")
            png_bytes = encode_rgba8_png(dw, dh, rgba)
            out_png = deck_sub / f"{kind}.png"
            out_png.write_bytes(png_bytes)
            hashes[f"decks/{did}/{kind}.png"] = hashlib.sha256(png_bytes).hexdigest()

        out_deck = dict(deck)
        out_deck["faceImage"] = f"{did}/face.png"
        out_deck["backImage"] = f"{did}/back.png"
        out_decks.append(out_deck)

    out_manifest = dict(src_manifest)
    out_manifest["decks"] = out_decks
    manifest_bytes = (json.dumps(out_manifest, indent=2, ensure_ascii=False) + "\n").encode("utf-8")
    (decks_out / "manifest.json").write_bytes(manifest_bytes)
    hashes["decks/manifest.json"] = hashlib.sha256(manifest_bytes).hexdigest()

    # App icon: 1024x1024 -> 256x256 Better24.png
    iw, ih, irgba = decode_png_to_rgba8(icon_src_path.read_bytes())
    if (iw, ih) != (1024, 1024):
        raise ValueError(f"Expected 1024x1024 app icon, got {iw}x{ih}")
    dw, dh, drgba = downsample_rgba_4x4(iw, ih, irgba)
    if (dw, dh) != (256, 256):
        raise ValueError(f"Unexpected icon downsampled dims {dw}x{dh}")
    icon_png = encode_rgba8_png(dw, dh, drgba)
    (out_dir / "Better24.png").write_bytes(icon_png)
    hashes["Better24.png"] = hashlib.sha256(icon_png).hexdigest()

    return {"status": "OK", "outDir": str(out_dir), "files": hashes}


def create_deterministic_tarball(dist_dir: Path, tarball_path: Path) -> str:
    """Create reproducible root-owned tar.gz with fixed mtime=1700000000 and gzip mtime=0."""
    root_name = "Better24"
    src_root = dist_dir / root_name
    if not src_root.is_dir():
        raise FileNotFoundError(f"Missing dist dir: {src_root}")

    fixed_mtime = 1700000000
    entries = sorted(src_root.rglob("*"), key=lambda p: p.relative_to(dist_dir).as_posix())

    tar_buf = io.BytesIO()
    with tarfile.open(fileobj=tar_buf, mode="w", format=tarfile.USTAR_FORMAT) as tf:
        # Root directory entry
        root_ti = tarfile.TarInfo(name=root_name)
        root_ti.type = tarfile.DIRTYPE
        root_ti.mode = 0o755
        root_ti.uid = 0
        root_ti.gid = 0
        root_ti.uname = ""
        root_ti.gname = ""
        root_ti.mtime = fixed_mtime
        tf.addfile(root_ti)

        for p in entries:
            if p.is_symlink():
                raise ValueError(f"Symlink not allowed in dist: {p}")
            rel = p.relative_to(dist_dir).as_posix()
            ti = tarfile.TarInfo(name=rel)
            ti.uid = 0
            ti.gid = 0
            ti.uname = ""
            ti.gname = ""
            ti.mtime = fixed_mtime
            if p.is_dir():
                ti.type = tarfile.DIRTYPE
                ti.mode = 0o755
                tf.addfile(ti)
            elif p.is_file():
                data = p.read_bytes()
                ti.type = tarfile.REGTYPE
                ti.size = len(data)
                ti.mode = 0o755 if rel == f"{root_name}/Better24" else 0o644
                tf.addfile(ti, io.BytesIO(data))
            else:
                raise ValueError(f"Unsupported special file in dist: {p}")

    tarball_path.parent.mkdir(parents=True, exist_ok=True)
    gz_buf = io.BytesIO()
    with gzip.GzipFile(filename="", mode="wb", compresslevel=9, fileobj=gz_buf, mtime=0) as gz:
        gz.write(tar_buf.getvalue())
    gz_bytes = gz_buf.getvalue()
    tarball_path.write_bytes(gz_bytes)
    return hashlib.sha256(gz_bytes).hexdigest()


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Build deterministic Linux PNG decks and icon.")
    parser.add_argument(
        "--out",
        type=Path,
        default=Path("build/linux-assets"),
        help="Output directory for Better24.png and decks/",
    )
    parser.add_argument(
        "--tar-dist",
        type=Path,
        default=None,
        help="If set, package <tar-dist>/Better24 into --tar-out deterministic tar.gz",
    )
    parser.add_argument(
        "--tar-out",
        type=Path,
        default=Path("build/Better24-linux-x86_64.tar.gz"),
        help="Output path for deterministic tarball when --tar-dist is set",
    )
    args = parser.parse_args(argv)
    repo_root = Path(__file__).resolve().parent.parent
    if args.tar_dist is not None:
        dist_dir = args.tar_dist if args.tar_dist.is_absolute() else (repo_root / args.tar_dist)
        tar_out = args.tar_out if args.tar_out.is_absolute() else (repo_root / args.tar_out)
        sha = create_deterministic_tarball(dist_dir, tar_out)
        print(json.dumps({"status": "OK", "tarball": str(tar_out), "sha256": sha}, indent=2))
        return 0

    out_dir = args.out if args.out.is_absolute() else (repo_root / args.out)
    result = build_linux_assets(repo_root, out_dir)
    print(json.dumps(result, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
