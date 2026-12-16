"""Check which of the SDK's byte patterns still match an installed HITMAN3.exe.

Read-only. Usage:
    python -I verify_patterns.py <path to HITMAN3.exe> <path to ZHMModSDK clone> [out.md]

Hits: 1 = good, 0 = pattern broken by the game version, >1 = ambiguous (SDK uses the first match).
"""
import hashlib
import mmap
import re
import sys
from pathlib import Path

MACRO = re.compile(
    r'\b(PATTERN_\w+)\(\s*((?:"(?:[^"\\]|\\.)*"\s*)+),\s*((?:"(?:[^"\\]|\\.)*"\s*)+),(.*?)\n\s*\);',
    re.S,
)
LITERAL = re.compile(r'"((?:[^"\\]|\\.)*)"')
ESCAPE = re.compile(r'\\x([0-9A-Fa-f]{2})|\\(.)|(.)', re.S)
SIMPLE = {"n": 10, "r": 13, "t": 9, "0": 0, "\\": 92, '"': 34, "'": 39}


def decode(literals: str) -> bytes:
    out = bytearray()
    for lit in LITERAL.findall(literals):
        for hexv, esc, plain in ESCAPE.findall(lit):
            if hexv:
                out.append(int(hexv, 16))
            elif esc:
                out.append(SIMPLE[esc])
            else:
                out.append(ord(plain))
    return bytes(out)


def entry_name(macro: str, rest: str) -> str:
    tokens = [t.strip() for t in rest.split(",")]
    tokens = [t for t in tokens if t]
    if macro == "PATTERN_RELATIVE_GLOBAL":
        return tokens[-1] if tokens else "?"
    if macro in ("PATTERN_VTABLE_FUNCTION", "PATTERN_VTABLE_HOOK"):
        return tokens[1] if len(tokens) > 1 else "?"
    return tokens[0] if tokens else "?"


def main() -> None:
    exe, sdk = Path(sys.argv[1]), Path(sys.argv[2])
    out_path = Path(sys.argv[3]) if len(sys.argv) > 3 else None

    sources = [p for p in sdk.rglob("*") if p.suffix in (".cpp", ".h", ".hpp") and "External" not in p.parts and "_build" not in p.parts]
    entries = []
    for src in sources:
        text = src.read_text(encoding="utf-8", errors="replace")
        text = re.sub(r"/\*.*?\*/", "", text, flags=re.S)
        text = re.sub(r"^\s*//.*$", "", text, flags=re.M)
        for m in MACRO.finditer(text):
            macro = m.group(1)
            entries.append((src.relative_to(sdk).as_posix(), macro, entry_name(macro, m.group(4)), decode(m.group(2)), decode(m.group(3))))

    sha = hashlib.sha256(exe.read_bytes()).hexdigest().upper()
    rows, bad_mask = [], 0
    with open(exe, "rb") as f, mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ) as mm:
        for src, macro, name, pat, mask in entries:
            if len(pat) != len(mask):
                bad_mask += 1
                rows.append((src, macro, name, "mask-length-mismatch", []))
                continue
            rx = b"".join(re.escape(bytes([b])) if mask[i : i + 1] == b"x" else b"." for i, b in enumerate(pat))
            hits = []
            for hit in re.finditer(rx, mm, re.S):
                hits.append(hit.start())
                if len(hits) >= 5:
                    break
            rows.append((src, macro, name, len(hits), hits))

    ok = [r for r in rows if r[3] == 1]
    multi = [r for r in rows if isinstance(r[3], int) and r[3] > 1]
    miss = [r for r in rows if r[3] == 0]
    weird = [r for r in rows if isinstance(r[3], str)]

    lines = [
        f"exe: {exe}",
        f"sha256: {sha}",
        f"patterns found in SDK source: {len(rows)}",
        f"exactly 1 match: {len(ok)}",
        f"more than 1 match (ambiguous): {len(multi)}",
        f"0 matches (broken for this game build): {len(miss)}",
        f"mask/pattern length mismatch (parser or SDK issue): {len(weird)}",
        "",
        "## Missing (0 matches)",
        *[f"- {r[2]} ({r[1]}, {r[0]})" for r in miss],
        "",
        "## Ambiguous (>1 match)",
        *[f"- {r[2]} ({r[1]}, {r[0]}): {r[3]}{'+' if r[3] >= 5 else ''} matches" for r in multi],
        "",
        "## Parser problems",
        *[f"- {r[2]} ({r[1]}, {r[0]})" for r in weird],
    ]
    report = "\n".join(lines)
    print(report)
    if out_path:
        out_path.write_text(report + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
