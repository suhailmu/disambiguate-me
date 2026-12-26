"""Writes src/unicode_tables.inc: python make_unicode.py FOLDER

FOLDER holds four files of https://www.unicode.org/Public/17.0.0/ucd/ (Unicode License V3):
UnicodeData.txt, SpecialCasing.txt, DerivedCoreProperties.txt and PropList.txt.

A table is a list of pages of 256 characters; equal pages are stored once.
"""

import sys
from pathlib import Path

LETTER, DECIMAL, NUMBER, SMALL, CAPITAL, SPACE, CASED, IGNORED = (1 << i for i in range(8))
BREAK = 0xFFFFFFFF
# The same letters as in disambiguate_me.text. An apostrophe leaves nothing.
SPECIAL = {
    "ø": "o",
    "ł": "l",
    "đ": "d",
    "ð": "d",
    "ħ": "h",
    "ı": "i",
    "ŋ": "n",
    "æ": "ae",
    "œ": "oe",
}
SPECIAL |= {"þ": "th", "ß": "ss", "ə": "a", "’": "", "ʼ": "", "`": "", "'": ""}
SPECIAL = {ord(k): [ord(c) for c in v] for k, v in SPECIAL.items()}
SIZE = 0x110000


def rows(path: Path):
    for line in path.read_text(encoding="utf-8").splitlines():
        fields = [f.strip() for f in line.partition("#")[0].split(";")]
        if fields[0]:
            yield fields


def ranges(path: Path, wanted: str):
    for where, name, *_ in rows(path):
        if name == wanted:
            first, _, last = where.partition("..")
            yield from range(int(first, 16), int(last or first, 16) + 1)


def numbers(text: str) -> list[int]:
    return [int(x, 16) for x in text.split()]


def read(folder: Path):
    flags = [0] * SIZE
    combining, parts, lower, upper = {}, {}, {}, {}
    begin = 0
    for row in rows(folder / "UnicodeData.txt"):
        code = int(row[0], 16)
        if row[1].endswith("First>"):
            begin = code
            continue
        kind = (
            LETTER * (row[2][0] == "L") | DECIMAL * (row[2] == "Nd") | NUMBER * (row[2][0] == "N")
        )
        for c in range(begin if row[1].endswith("Last>") else code, code + 1):
            flags[c] |= kind
        if row[3] != "0":
            combining[code] = int(row[3])
        if row[5]:
            parts[code] = numbers(row[5].rpartition(">")[2])
        if row[12]:
            upper[code] = numbers(row[12])
        if row[13]:
            lower[code] = numbers(row[13])
    for row in rows(folder / "SpecialCasing.txt"):
        if len(row) == 5 and not row[4]:  # without a condition
            lower[int(row[0], 16)], upper[int(row[0], 16)] = numbers(row[1]), numbers(row[3])
    derived = folder / "DerivedCoreProperties.txt"
    for path, name, flag in (
        (derived, "Lowercase", SMALL),
        (derived, "Uppercase", CAPITAL),
        (derived, "Cased", CASED),
        (derived, "Case_Ignorable", IGNORED),
        (folder / "PropList.txt", "White_Space", SPACE),
    ):
        for c in ranges(path, name):
            flags[c] |= flag

    def whole(c: int) -> list[int]:
        return [x for p in parts[c] for x in whole(p)] if c in parts else [c]

    def folded(c: int) -> list[int]:
        out = []
        for small in lower.get(c, [c]):
            if small in SPECIAL:
                out += SPECIAL[small]
            else:
                plain = [d for d in whole(small) if d not in combining]
                out += [d if flags[d] & (LETTER | NUMBER) else BREAK for d in plain]
        return out

    fold = {}
    for c in range(SIZE):
        if c in lower or c in parts or c in SPECIAL or c in combining:
            fold[c] = folded(c)
    return flags, *({c: to for c, to in m.items() if to != [c]} for m in (lower, upper, fold))


def table(kind: str, name: str, values: list[int]) -> str:
    pages, index = {}, []
    for at in range(0, SIZE, 256):
        index.append(pages.setdefault(tuple(values[at : at + 256]), len(pages)))
    lines = [f"inline constexpr uint8_t {name}_page[{len(index)}] = {{"]
    lines += [",".join(map(str, index[i : i + 64])) + "," for i in range(0, len(index), 64)]
    lines += ["};", f"inline constexpr {kind} {name}_of[{len(pages)}][256] = {{"]
    lines += ["{" + ",".join(map(str, page)) + "}," for page in pages]
    assert len(pages) <= 256
    return "\n".join([*lines, "};", ""])


def main(folder: Path) -> None:
    flags, *maps = read(folder)
    out = ["// Written by make_unicode.py from the Unicode 17.0.0 data files. Do not edit.", ""]
    out.append(table("uint8_t", "flags", flags))
    pool, records, known = [], [0], {}
    for name, mapping in zip(("lower", "upper", "fold"), maps, strict=True):
        values = [0] * SIZE  # 0: the character itself
        for c, to in mapping.items():
            if tuple(to) not in known:
                known[tuple(to)] = len(records)
                records.append(len(pool) << 5 | len(to))
                pool += to
            values[c] = known[tuple(to)]
        out.append(table("uint16_t", name, values))
    assert len(records) < 1 << 16 and max(r & 31 for r in records) < 31
    for name, values in (("records", records), ("pool", pool)):
        out.append(f"inline constexpr uint32_t {name}[{len(values)}] = {{")
        out += [",".join(map(str, values[i : i + 32])) + "," for i in range(0, len(values), 32)]
        out.append("};\n")
    Path(__file__).with_name("src").joinpath("unicode_tables.inc").write_text("\n".join(out))


if __name__ == "__main__":
    main(Path(sys.argv[1]))
