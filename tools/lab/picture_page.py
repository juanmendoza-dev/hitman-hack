"""The contact sheet: one page with every picture and a line on what it shows. The pictures are inside the file, so it can be sent
to a phone and opened there."""
import base64
import html
from dataclasses import dataclass, field
from pathlib import Path

from picture import Picture, draw, encode_png, png_bytes

SMALL = 0.5  # The small pictures are drawn again at this size, not shrunk: a line one pixel wide would fade

STYLE = """
:root { color-scheme: dark }
body { margin: 0 auto; max-width: 1500px; padding: 16px; background: #15171a; color: #e6e6e6; font: 16px/1.45 system-ui, sans-serif }
h1 { font-size: 22px; margin: 4px 0 } h2 { font-size: 19px; margin: 30px 0 10px } h3 { font-size: 16px; margin: 10px 0 2px }
p { margin: 2px 0 10px } .quiet { color: #a7adb5 } .bad { color: #ff9d5c }
.sheet { display: grid; grid-template-columns: repeat(auto-fill, minmax(min(100%, 440px), 1fr)); gap: 22px }
img { display: block; background: #000; border: 1px solid #3a3f45 }
summary { list-style: none; cursor: zoom-in } summary::-webkit-details-marker { display: none } summary img { width: 100%; height: auto; box-sizing: border-box }
details[open] summary { cursor: zoom-out } .full { overflow: auto; max-height: 90vh; margin-top: 6px } .full img { max-width: none }
details[open] { grid-column: 1 / -1 }
.key span { display: inline-block; width: 22px; height: 0; border-top: 3px solid; vertical-align: middle; margin: 0 6px 0 12px }
"""


@dataclass
class Entry:
    name: str
    what: str
    views: list[tuple[str, Picture]]  # label and picture. The label is empty when there is only one
    problem: str = ""


@dataclass
class Section:
    title: str
    text: str
    entries: list[Entry] = field(default_factory=list)


def image(data: bytes, picture: Picture, alt: str) -> str:
    return f'<img src="data:image/png;base64,{base64.b64encode(data).decode()}" width="{picture.width}" height="{picture.height}" alt="{html.escape(alt, quote=True)}">'


def view(label: str, picture: Picture, alt: str) -> str:
    small = encode_png(round(picture.width * SMALL), round(picture.height * SMALL), draw(picture, SMALL))
    title = f"<h3>{html.escape(label)}</h3>" if label else ""
    return (f'<details><summary>{title}{image(small, picture, alt)}</summary>'
            f'<div class="full">{image(png_bytes(picture), picture, alt)}</div></details>')


def entry_html(entry: Entry) -> str:
    problem = f'<p class="bad">{html.escape(entry.problem)}</p>' if entry.problem else ""
    views = "".join(view(label, picture, f"{entry.name} {label}: {entry.what}") for label, picture in entry.views)
    return f"<section><h3>{html.escape(entry.name)}</h3>{problem}{views}<p>{html.escape(entry.what)}</p></section>"


def write_page(path: Path, facts: str, sections: list[Section]):
    body = "".join(f'<h2>{html.escape(s.title)}</h2><p class="quiet">{html.escape(s.text)}</p><div class="sheet">{"".join(map(entry_html, s.entries))}</div>'
                   for s in sections if s.entries)
    path.write_text(f"""<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Lab pictures</title><style>{STYLE}</style></head><body>
<h1>What the mod draws</h1>
<p>{html.escape(facts)}</p>
<p class="quiet">Tap a picture for its full size. Colours are the mod's. Grey is the lab's: where it put the people and the floor.
There are no walls and no game picture in the lab.</p>
{body}</body></html>
""", encoding="utf-8")
