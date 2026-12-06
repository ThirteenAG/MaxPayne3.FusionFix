#!/usr/bin/env python3
"""
Scan a folder (recursively) for .dds textures and detect nearest-neighbour
upscaling by checking whether every aligned 2x2 pixel group is a single colour.
Only the highest-resolution mip is examined.

DDS files are decoded by a built-in reader (BC1-BC7 incl. BC6H/BC7, DX10 headers,
legacy uncompressed/luminance/alpha formats, 16-bit and float formats). Pillow is
only used as a last-resort fallback for anything the built-in reader rejects.

Rules:
  - Textures smaller than 32x32 (width or height < 32) are ignored.
  - Solid-colour textures (1 unique colour) are ignored.
  - Nearest-neighbour textures with exactly 2 unique colours go to
    list_two_colours.txt.
  - Other nearest-neighbour textures go to list.txt.
Both lists are written to the root of the scanned folder, with paths relative
to that root (including filename + extension).

Usage:
    nn_check.exe <folder> [--tolerance N] [--threshold T] [--with-confidence]
    nn_check.exe            (prompts for a folder; you can also drag a folder onto the exe)

Requires: numpy, pillow, texture2ddecoder   (pip install numpy pillow texture2ddecoder)
Note: BC-compressed textures are lossy, so they get relaxed defaults automatically
(tolerance 16, threshold 0.99, plus a check that a 1px-shifted grid scores clearly
lower). Pass --tolerance / --threshold to override for every file.
"""

import argparse
import os
import struct
import sys

import numpy as np
from PIL import Image

try:
    import texture2ddecoder
except ImportError:  # BC6H / BC7 will fall back to Pillow
    texture2ddecoder = None

MIN_SIZE = 64


# --------------------------------------------------------------------------- #
#  DDS reading
# --------------------------------------------------------------------------- #
class Unsupported(Exception):
    pass


# DXGI format -> ("bc", kind, block_bytes) | ("raw", dtype, channel order) | ("mask", bits, r, g, b, a)
DXGI = {
    71: ("bc", "bc1"), 72: ("bc", "bc1"),
    74: ("bc", "bc2"), 75: ("bc", "bc2"),
    77: ("bc", "bc3"), 78: ("bc", "bc3"),
    80: ("bc", "bc4"), 81: ("bc", "bc4s"),
    83: ("bc", "bc5"), 84: ("bc", "bc5s"),
    95: ("bc", "bc6"), 96: ("bc", "bc6"),
    98: ("bc", "bc7"), 99: ("bc", "bc7"),
    # uncompressed
    28: ("raw", "u1", "RGBA"), 29: ("raw", "u1", "RGBA"),
    87: ("raw", "u1", "BGRA"), 91: ("raw", "u1", "BGRA"),
    88: ("raw", "u1", "BGRX"), 93: ("raw", "u1", "BGRX"),
    61: ("raw", "u1", "R"), 49: ("raw", "u1", "RG"), 65: ("raw", "u1", "A"),
    56: ("raw", "u2", "R"), 35: ("raw", "u2", "RG"), 11: ("raw", "u2", "RGBA"),
    54: ("raw", "f2", "R"), 34: ("raw", "f2", "RG"), 10: ("raw", "f2", "RGBA"),
    41: ("raw", "f4", "R"), 16: ("raw", "f4", "RG"), 2: ("raw", "f4", "RGBA"),
    85: ("mask", 16, 0xF800, 0x07E0, 0x001F, 0),
    86: ("mask", 16, 0x7C00, 0x03E0, 0x001F, 0x8000),
    115: ("mask", 16, 0x0F00, 0x00F0, 0x000F, 0xF000),
    24: ("mask", 32, 0x3FF, 0xFFC00, 0x3FF00000, 0xC0000000),
}

FOURCC = {
    b"DXT1": "bc1", b"DXT2": "bc2", b"DXT3": "bc2", b"DXT4": "bc3", b"DXT5": "bc3",
    b"ATI1": "bc4", b"BC4U": "bc4", b"BC4S": "bc4s",
    b"ATI2": "bc5", b"BC5U": "bc5", b"BC5S": "bc5s",
}
FOURCC_NUM = {  # D3DFORMAT numbers stored in the fourCC field
    36: ("raw", "u2", "RGBA"),   # A16B16G16R16
    111: ("raw", "f2", "R"), 112: ("raw", "f2", "RG"), 113: ("raw", "f2", "RGBA"),
    114: ("raw", "f4", "R"), 115: ("raw", "f4", "RG"), 116: ("raw", "f4", "RGBA"),
}
BLOCK_BYTES = {"bc1": 8, "bc2": 16, "bc3": 16, "bc4": 8, "bc4s": 8,
               "bc5": 16, "bc5s": 16, "bc6": 16, "bc7": 16}


def read_header(f):
    """Parse the DDS header. Returns dict(width, height, fmt) and leaves f at the pixel data."""
    head = f.read(128)
    if len(head) < 128 or head[:4] != b"DDS ":
        raise Unsupported("not a DDS file")
    (size, flags, height, width) = struct.unpack_from("<4I", head, 4)
    (_, pf_flags, fourcc, bitcount, rm, gm, bm, am) = struct.unpack_from("<8I", head, 76)
    cc = head[84:88]

    if pf_flags & 0x4:  # FOURCC
        if cc == b"DX10":
            dxgi = struct.unpack("<I", f.read(20)[:4])[0]
            if dxgi not in DXGI:
                raise Unsupported(f"unsupported DXGI format {dxgi}")
            fmt = DXGI[dxgi]
        elif cc in FOURCC:
            fmt = ("bc", FOURCC[cc])
        elif fourcc in FOURCC_NUM:
            fmt = FOURCC_NUM[fourcc]
        else:
            raise Unsupported(f"unsupported FourCC {cc!r}")
    elif pf_flags & 0x20000 or pf_flags & 0x2 and not pf_flags & 0x40:  # luminance / alpha-only
        full = (1 << bitcount) - 1 if bitcount else 0xFF
        # some writers emit masks wider than the pixel; fall back to the whole pixel
        fmt = ("lum" if pf_flags & 0x20000 else "alpha", bitcount,
               (rm & full) or full, am & full)
    elif pf_flags & 0x40 or bitcount:  # RGB(A) with masks
        fmt = ("mask", bitcount, rm, gm, bm, am if pf_flags & 0x1 else 0)
    else:
        raise Unsupported("unknown pixel format")
    return {"width": width, "height": height, "fmt": fmt}


def _extract(v, mask):
    """Pull a channel out of packed integers by mask and scale to 8 bits."""
    if mask == 0:
        return None
    shift = (mask & -mask).bit_length() - 1
    bits = bin(mask).count("1")
    ch = ((v & mask) >> shift).astype(np.uint32)
    return (ch * 255 // ((1 << bits) - 1)).astype(np.uint8)


def _unpack_ints(data, w, h, bits):
    bpp = bits // 8
    if bpp not in (1, 2, 3, 4):
        raise Unsupported(f"{bits}-bit pixels")
    pitch = (w * bits + 7) // 8
    raw = np.frombuffer(data, dtype=np.uint8, count=pitch * h).reshape(h, pitch)[:, : w * bpp]
    raw = raw.reshape(h, w, bpp).astype(np.uint32)
    v = np.zeros((h, w), dtype=np.uint32)
    for i in range(bpp):
        v |= raw[..., i] << (8 * i)
    return v


def _need(w, h, fmt):
    kind = fmt[0]
    if kind == "bc":
        return ((w + 3) // 4) * ((h + 3) // 4) * BLOCK_BYTES[fmt[1]]
    if kind == "raw":
        return w * h * {"u1": 1, "u2": 2, "f2": 2, "f4": 4}[fmt[1]] * len(fmt[2])
    bits = fmt[1]
    return ((w * bits + 7) // 8) * h


# ---- block decoders (numpy) ---------------------------------------------- #
def _to_image(blocks, w, h):
    """(N, 16, C) blocks in raster order -> (h, w, C) image."""
    bw, bh = (w + 3) // 4, (h + 3) // 4
    c = blocks.shape[-1]
    img = blocks.reshape(bh, bw, 4, 4, c).transpose(0, 2, 1, 3, 4).reshape(bh * 4, bw * 4, c)
    return img[:h, :w]


def _bc1_colour(b, force4):
    """b: (N, 8) uint8 -> (N, 16, 4) uint8 RGBA."""
    b = b.astype(np.uint32)
    c0 = b[:, 0] | (b[:, 1] << 8)
    c1 = b[:, 2] | (b[:, 3] << 8)

    def expand(c):
        r, g, bl = (c >> 11) & 31, (c >> 5) & 63, c & 31
        return np.stack([(r << 3) | (r >> 2), (g << 2) | (g >> 4), (bl << 3) | (bl >> 2)], -1).astype(np.int32)

    p0, p1 = expand(c0), expand(c1)
    four = (c0 > c1) | force4
    p2 = np.where(four[:, None], (2 * p0 + p1) // 3, (p0 + p1) // 2)
    p3 = np.where(four[:, None], (p0 + 2 * p1) // 3, 0)
    pal = np.stack([p0, p1, p2, p3], 1)  # (N, 4, 3)
    a = np.full((len(b), 4), 255, dtype=np.int32)
    a[:, 3] = np.where(four, 255, 0)
    alpha_pal = a  # (N, 4)

    bits = b[:, 4] | (b[:, 5] << 8) | (b[:, 6] << 16) | (b[:, 7] << 24)
    idx = (bits[:, None] >> (2 * np.arange(16))[None, :]) & 3  # (N, 16)
    rgb = np.take_along_axis(pal, idx[..., None].repeat(3, -1), axis=1)
    al = np.take_along_axis(alpha_pal, idx, axis=1)
    return np.concatenate([rgb, al[..., None]], -1).astype(np.uint8)


def _bc4_channel(b, signed=False):
    """b: (N, 8) uint8 -> (N, 16) uint8."""
    n = len(b)
    if signed:
        a0 = b[:, 0].view(np.int8).astype(np.int32)
        a1 = b[:, 1].view(np.int8).astype(np.int32)
        lo, hi = -127, 127
    else:
        a0 = b[:, 0].astype(np.int32)
        a1 = b[:, 1].astype(np.int32)
        lo, hi = 0, 255
    pal = np.zeros((n, 8), dtype=np.int32)
    pal[:, 0], pal[:, 1] = a0, a1
    k7 = np.arange(1, 7)
    k5 = np.arange(1, 5)
    seven = (a0 > a1)[:, None]
    p7 = ((7 - k7)[None] * a0[:, None] + k7[None] * a1[:, None]) // 7
    p5 = ((5 - k5)[None] * a0[:, None] + k5[None] * a1[:, None]) // 5
    p5 = np.concatenate([p5, np.full((n, 1), lo), np.full((n, 1), hi)], 1)
    pal[:, 2:8] = np.where(seven, p7, p5)
    bits = np.zeros(n, dtype=np.uint64)
    for i in range(6):
        bits |= b[:, 2 + i].astype(np.uint64) << np.uint64(8 * i)
    idx = ((bits[:, None] >> (3 * np.arange(16, dtype=np.uint64))[None, :]) & np.uint64(7)).astype(np.int64)
    out = np.take_along_axis(pal, idx, axis=1)
    if signed:
        out = out + 128
    return np.clip(out, 0, 255).astype(np.uint8)


def decode_bc(kind, data, w, h):
    bw, bh = (w + 3) // 4, (h + 3) // 4
    bs = BLOCK_BYTES[kind]
    blk = np.frombuffer(data, dtype=np.uint8, count=bw * bh * bs).reshape(-1, bs)
    n = len(blk)

    if kind == "bc1":
        out = _bc1_colour(blk, force4=np.zeros(n, dtype=bool))
    elif kind == "bc2":
        out = _bc1_colour(blk[:, 8:], force4=np.ones(n, dtype=bool))
        a = blk[:, :8]
        nib = np.stack([a & 15, a >> 4], -1).reshape(n, 16).astype(np.uint16)
        out[..., 3] = (nib * 17).astype(np.uint8)
    elif kind == "bc3":
        out = _bc1_colour(blk[:, 8:], force4=np.ones(n, dtype=bool))
        out[..., 3] = _bc4_channel(np.ascontiguousarray(blk[:, :8]))
    elif kind in ("bc4", "bc4s"):
        r = _bc4_channel(blk, kind == "bc4s")
        out = np.stack([r, r, r, np.full_like(r, 255)], -1)
    elif kind in ("bc5", "bc5s"):
        s = kind == "bc5s"
        r = _bc4_channel(np.ascontiguousarray(blk[:, :8]), s)
        g = _bc4_channel(np.ascontiguousarray(blk[:, 8:]), s)
        out = np.stack([r, g, np.zeros_like(r), np.full_like(r, 255)], -1)
    elif kind in ("bc6", "bc7"):
        if texture2ddecoder is None:
            raise Unsupported(f"{kind.upper()} needs texture2ddecoder (pip install texture2ddecoder)")
        fn = texture2ddecoder.decode_bc6 if kind == "bc6" else texture2ddecoder.decode_bc7
        bgra = np.frombuffer(fn(bytes(data[: bw * bh * bs]), bw * 4, bh * 4), dtype=np.uint8)
        img = bgra.reshape(bh * 4, bw * 4, 4)[:h, :w]
        return np.ascontiguousarray(img[..., [2, 1, 0, 3]])
    else:
        raise Unsupported(kind)
    return np.ascontiguousarray(_to_image(out, w, h))


def decode_raw(fmt, data, w, h):
    _, dt, order = fmt
    dtype = {"u1": "<u1", "u2": "<u2", "f2": "<f2", "f4": "<f4"}[dt]
    n = len(order)
    a = np.frombuffer(data, dtype=dtype, count=w * h * n).reshape(h, w, n)
    if dt[0] == "f":
        a = np.nan_to_num(a.astype(np.float32))
    zero = np.zeros((h, w), dtype=a.dtype)
    one = np.full((h, w), 255 if dt == "u1" else 65535 if dt == "u2" else 1.0, dtype=a.dtype)
    ch = {}
    for i, c in enumerate(order):
        ch[c] = a[..., i]
    if order == "R":
        ch["G"] = ch["B"] = ch["R"]
    if order == "A":
        ch["R"] = ch["G"] = ch["B"] = zero
    r, g, b = ch.get("R", zero), ch.get("G", zero), ch.get("B", zero)
    al = ch.get("A", one)
    return np.ascontiguousarray(np.stack([r, g, b, al], -1))


def decode_mask(fmt, data, w, h):
    kind = fmt[0]
    bits = fmt[1]
    v = _unpack_ints(data, w, h, bits)
    if kind == "lum":
        l = _extract(v, fmt[2])
        a = _extract(v, fmt[3]) if fmt[3] else np.full((h, w), 255, np.uint8)
        return np.stack([l, l, l, a], -1)
    if kind == "alpha":
        a = _extract(v, fmt[3] or ((1 << bits) - 1))
        z = np.zeros((h, w), np.uint8)
        return np.stack([z, z, z, a], -1)
    _, _, rm, gm, bm, am = fmt
    z = np.zeros((h, w), np.uint8)
    r = _extract(v, rm) if rm else z
    g = _extract(v, gm) if gm else z
    b = _extract(v, bm) if bm else z
    a = _extract(v, am) if am else np.full((h, w), 255, np.uint8)
    return np.stack([r, g, b, a], -1)


def open_dds(path):
    """
    Returns (width, height, loader). The header is read up front so small textures
    can be skipped without decoding; loader() decodes the top mip to an (H, W, 4)
    array (uint8 / uint16 / float32).
    """
    with open(path, "rb") as f:
        hdr = read_header(f)
        offset = f.tell()
    w, h, fmt = hdr["width"], hdr["height"], hdr["fmt"]
    if w <= 0 or h <= 0:
        raise Unsupported("bad dimensions")

    def loader():
        need = _need(w, h, fmt)
        with open(path, "rb") as f:
            f.seek(offset)
            data = f.read(need)
        if len(data) < need:
            raise Unsupported("file truncated")
        if fmt[0] == "bc":
            return decode_bc(fmt[1], data, w, h)
        if fmt[0] == "raw":
            return decode_raw(fmt, data, w, h)
        return decode_mask(fmt, data, w, h)

    loader.lossy = fmt[0] == "bc"  # block-compressed -> compression noise
    return w, h, loader


def load_with_pillow(path):
    with Image.open(path) as img:
        img.load()
        return np.asarray(img.convert("RGBA"), dtype=np.uint8)


# --------------------------------------------------------------------------- #
#  Analysis
# --------------------------------------------------------------------------- #
def analyse(arr: np.ndarray, tolerance: int = 0):
    """Return (passed_groups, total_groups, unique_colours) for an (H, W, 4) array."""
    arr = np.ascontiguousarray(arr)
    if arr.dtype == np.uint8:
        unique_colours = int(np.unique(arr.view(np.uint32).reshape(arr.shape[:2])).size)
        work, maxv = arr.astype(np.int16), 255
    else:
        flat = arr.reshape(-1, 4)
        unique_colours = int(np.unique(flat.view(np.dtype((np.void, flat.dtype.itemsize * 4)))).size)
        if arr.dtype == np.uint16:
            work, maxv = arr.astype(np.int32), 65535
        else:
            work, maxv = arr.astype(np.float32), 1.0
    tol = tolerance * maxv / 255

    h, w = work.shape[:2]
    h2, w2 = h - (h % 2), w - (w % 2)  # ignore odd trailing row/column
    if h2 < 2 or w2 < 2:
        return 0, 0, unique_colours

    a = work[:h2, :w2]
    tl = a[0::2, 0::2]
    tr = a[0::2, 1::2]
    bl = a[1::2, 0::2]
    br = a[1::2, 1::2]

    def close(x, y):
        return np.abs(x - y).max(axis=-1) <= tol

    uniform = close(tl, tr) & close(tl, bl) & close(tl, br)
    return int(uniform.sum()), int(uniform.size), unique_colours


LOSSY_TOLERANCE = 16     # defaults for block-compressed (lossy) textures
LOSSY_THRESHOLD = 0.99
LOSSY_MARGIN = 0.10      # aligned grid must beat a 1px-shifted grid by this much


def shifted_confidence(arr, tolerance):
    """Same test on a grid offset by one pixel; a real 2x NN upscale scores low here."""
    p, t, _ = analyse(arr[1:-1, 1:-1], tolerance)
    return p / t if t else 0.0


def write_list(path, items, with_conf):
    with open(path, "w", encoding="utf-8") as f:
        for rel, conf in items:
            f.write(f"{rel}  ({conf * 100:.3f}%)\n" if with_conf else f"{rel}\n")


def run(args):
    root = os.path.abspath(args.folder.strip().strip('"'))
    if not os.path.isdir(root):
        print(f"Not a directory: {root}")
        return

    # Explicit command-line values always win; otherwise lossy (BC) textures get
    # relaxed defaults to absorb compression noise.
    user_tol, user_thr = args.tolerance, args.threshold

    matches, two_colour = [], []
    scanned = skipped = small = solid = fallback = 0

    for dirpath, _, files in os.walk(root):
        for name in sorted(files):
            if not name.lower().endswith(".dds"):
                continue
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, root)

            try:
                try:
                    w, h, loader = open_dds(full)
                    if w < MIN_SIZE or h < MIN_SIZE:
                        print(f"[SMALL] {rel}: {w}x{h}")
                        small += 1
                        continue
                    arr = loader()
                    lossy = loader.lossy
                except Unsupported as e:
                    lossy = False
                    # Built-in reader can't handle it -> let Pillow try
                    arr = load_with_pillow(full)
                    fallback += 1
                    if arr.shape[1] < MIN_SIZE or arr.shape[0] < MIN_SIZE:
                        print(f"[SMALL] {rel}: {arr.shape[1]}x{arr.shape[0]}")
                        small += 1
                        continue
                tol = user_tol if user_tol is not None else (LOSSY_TOLERANCE if lossy else 0)
                thr = user_thr if user_thr is not None else (LOSSY_THRESHOLD if lossy else 1.0)
                passed, total, colours = analyse(arr, tol)
            except Exception as e:
                print(f"[SKIP] {rel}: {e}")
                skipped += 1
                continue

            if colours == 1:
                print(f"[SOLID] {rel}")
                solid += 1
                continue

            if total == 0:
                print(f"[SKIP] {rel}: too small to check")
                skipped += 1
                continue

            scanned += 1
            conf = passed / total
            is_nn = conf >= thr
            note = ""
            if is_nn and lossy and tol > 0:
                shifted = shifted_confidence(arr, tol)
                if conf - shifted < LOSSY_MARGIN:  # smooth/flat texture, not a real NN upscale
                    is_nn = False
                    note = f"  (rejected: shifted grid also {shifted * 100:.1f}%)"
            tag = "NN2 " if is_nn and colours == 2 else "NN  " if is_nn else "    "
            print(f"[{tag}] {conf * 100:7.3f}%  ({passed}/{total})  {colours} colours  {rel}{note}")

            if is_nn:
                (two_colour if colours == 2 else matches).append((rel, conf))

    list_path = os.path.join(root, "list.txt")
    two_path = os.path.join(root, "list_two_colours.txt")
    write_list(list_path, matches, args.with_confidence)
    write_list(two_path, two_colour, args.with_confidence)

    print(f"\nScanned {scanned}, ignored {small} small + {solid} solid, skipped {skipped} unreadable"
          + (f", {fallback} via Pillow fallback" if fallback else ""))
    print(f"Nearest-neighbour: {len(matches)} -> {list_path}")
    print(f"Nearest-neighbour two-colour: {len(two_colour)} -> {two_path}")


def main():
    ap = argparse.ArgumentParser(description="Detect nearest-neighbour upscaled DDS textures.")
    ap.add_argument("folder", nargs="?", help="Root folder to investigate")
    ap.add_argument("--tolerance", type=int, default=None,
                    help="Max per-channel difference (0-255) counted as the same colour. "
                         "Default: 0 (exact) for uncompressed, 16 for BC-compressed textures.")
    ap.add_argument("--threshold", type=float, default=None,
                    help="Confidence (0-1) required to be listed. "
                         "Default: 1.0 for uncompressed, 0.99 for BC-compressed textures.")
    ap.add_argument("--with-confidence", action="store_true",
                    help="Append the confidence to each line in the list files")
    args = ap.parse_args()

    interactive = args.folder is None
    if interactive:
        args.folder = input("Folder to investigate: ")

    run(args)

    if interactive or getattr(sys, "frozen", False):
        input("\nPress Enter to exit...")


if __name__ == "__main__":
    main()
