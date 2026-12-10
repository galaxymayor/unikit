"""Generate Unicode conversion test vectors with CPython as the oracle.

Usage:  python -I gen_unicode_vectors.py <out_dir>

Deterministic (fixed seed) and independent of the Python minor version (3.13 - 3.15 produce identical files).
Files (tab separated; "-" means empty):
  utf8_vectors.txt   : utf8_hex  utf16le_hex(replace)  utf32le_hex(replace)  first_invalid_byte_pos(-1 = valid)
  utf16_vectors.txt  : utf16le_hex  utf8_hex(replace)   first_invalid_unit_pos(-1 = valid)
  utf32_vectors.txt  : utf32le_hex  utf8_hex(replace)   first_invalid_unit_pos(-1 = valid)
"""
import pathlib
import random
import sys

out = pathlib.Path(sys.argv[1])
out.mkdir(parents=True, exist_ok=True)
rng = random.Random(20261209)


def hx(b: bytes) -> str:
    return b.hex() if b else "-"


# ---------------------------------------------------------------- UTF-8 -> UTF-16/32
curated = [
    b"", b"abc", b"\x00", b"a\x00b", "中文".encode(), "😀".encode(), "a😀b中".encode(), b"\xef\xbb\xbfa",
    b"\xff", b"a\xffb", b"\xc0\x80", b"\xc1\xbf", b"\xe4\xb8", b"a\xe4\xb8", b"\xe4\xb8a",
    b"\xed\xa0\x80", b"\xed\xbf\xbf", b"\xf4\x90\x80\x80", b"\xf5\x80\x80\x80", b"\xf0\x80\x80\x80",
    b"\xf0\x9f\x98", b"\xf0\x9f\x98\x80", b"\x80", b"\xbf", b"\xe0\x80\x80", b"\xe0\xa0\x80",
    b"\xf0\x9f", b"\xf0", b"\xf8\x88\x80\x80\x80", b"\xfe\xff",
    "\U0010ffff".encode(), "퟿".encode(), "".encode(), "￿".encode(),
]
alphabet = [0x00, 0x41, 0x7F, 0x80, 0x8F, 0x90, 0x9F, 0xA0, 0xBF, 0xC0, 0xC1, 0xC2, 0xDF, 0xE0, 0xE1, 0xED, 0xEF,
            0xF0, 0xF1, 0xF4, 0xF5, 0xFF]
cases = list(curated)
for _ in range(4000):
    n = rng.randint(0, 9)
    cases.append(bytes(rng.choice(alphabet) for _ in range(n)))
for _ in range(1500):  # valid text over all planes (no surrogates)
    n = rng.randint(0, 12)
    cps = []
    for _ in range(n):
        plane = rng.choice([(0, 0x7F), (0x80, 0x7FF), (0x800, 0xD7FF), (0xE000, 0xFFFF), (0x10000, 0x10FFFF)])
        cps.append(rng.randint(*plane))
    cases.append("".join(map(chr, cps)).encode())

with open(out / "utf8_vectors.txt", "w", encoding="ascii", newline="\n") as f:
    for b in cases:
        try:
            b.decode("utf-8")
            pos = -1
        except UnicodeDecodeError as e:
            pos = e.start
        s = b.decode("utf-8", "replace")
        f.write(f"{hx(b)}\t{hx(s.encode('utf-16-le', 'surrogatepass'))}\t{hx(s.encode('utf-32-le', 'surrogatepass'))}\t{pos}\n")

# ---------------------------------------------------------------- UTF-16 -> UTF-8
units16 = [0x0041, 0x0000, 0x4E2D, 0xFEFF, 0xFFFD, 0xFFFF, 0xD800, 0xDBFF, 0xDC00, 0xDFFF, 0xD83D, 0xDE00, 0xDBFF, 0xDFFF]
cases16 = [[], [0x41], [0xD83D, 0xDE00], [0xD83D], [0xDE00], [0xDE00, 0xD83D], [0xD83D, 0xD83D, 0xDE00],
           [0xD800, 0x41], [0x41, 0xDC00]]
for _ in range(4000):
    cases16.append([rng.choice(units16) for _ in range(rng.randint(0, 8))])


def pack16(u):
    return b"".join(x.to_bytes(2, "little") for x in u)


def first_bad16(u):
    i = 0
    while i < len(u):
        c = u[i]
        if 0xD800 <= c <= 0xDBFF and i + 1 < len(u) and 0xDC00 <= u[i + 1] <= 0xDFFF:
            i += 2
        elif 0xD800 <= c <= 0xDFFF:
            return i
        else:
            i += 1
    return -1


with open(out / "utf16_vectors.txt", "w", encoding="ascii", newline="\n") as f:
    for u in cases16:
        raw = pack16(u)
        s = raw.decode("utf-16-le", "replace")
        f.write(f"{hx(raw)}\t{hx(s.encode('utf-8'))}\t{first_bad16(u)}\n")

# ---------------------------------------------------------------- UTF-32 -> UTF-8
units32 = [0x41, 0x0, 0xD7FF, 0xD800, 0xDFFF, 0xE000, 0xFFFF, 0x10000, 0x1F600, 0x10FFFF, 0x110000, 0xFFFFFFFF, 0x80000000]
cases32 = [[], [0x41], [0x1F600], [0xD800], [0x110000]]
for _ in range(1500):
    cases32.append([rng.choice(units32) for _ in range(rng.randint(0, 6))])


def valid32(c):
    return c <= 0x10FFFF and not (0xD800 <= c <= 0xDFFF)


with open(out / "utf32_vectors.txt", "w", encoding="ascii", newline="\n") as f:
    for u in cases32:
        raw = b"".join(x.to_bytes(4, "little") for x in u)
        pos = next((i for i, c in enumerate(u) if not valid32(c)), -1)
        s = "".join(chr(c) if valid32(c) else "�" for c in u)
        f.write(f"{hx(raw)}\t{hx(s.encode('utf-8'))}\t{pos}\n")

print("vectors:", len(cases), len(cases16), len(cases32))
