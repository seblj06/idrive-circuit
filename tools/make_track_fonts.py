#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""The app's own fonts, in LVGL's format, drawn by the SDK's generator
(tools/make_ui_fonts.py) from Saira Semi Condensed (SIL OFL 1.1, The Saira
Project Authors; third_party_fonts/, licence in src/fonts/OFL-Saira.txt):

    python3 tools/make_track_fonts.py <sdk>

track_fonts_latin_<18,24,28,36,48>: SemiBold, ASCII and Latin-1.
track_fonts_numbers_<64,104,112>: Bold, the SDK's large figures' characters.
track_fonts_gear_200: Bold, the gear's characters."""
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(Path(sys.argv[1]).resolve() / "tools"))
import make_ui_fonts as m  # noqa: E402

OUT = HERE / "src" / "fonts"


def font(source, name, size, chars, fallback, about):
    drawn = source.at(size)
    glyphs = sorted((ord(c),) + m.render(source, drawn, c, size) for c in chars)
    kerns = m.kerning(source, chars, size)
    index = {g[0]: i + 1 for i, g in enumerate(glyphs)}
    kerns = {(index[ord(a)], index[ord(b)]): v for (a, b), v in kerns.items()}
    ascii_only = [g for g in glyphs if g[0] < 0x7F]
    m.write_font(OUT, name, size, glyphs, m.line_metrics(source, ascii_only, size), kerns, fallback, about)


text = m.Source(HERE / "third_party_fonts" / "SairaSemiCondensed-SemiBold.ttf")
chars = [chr(c) for c in list(range(0x20, 0x7F)) + list(range(0xA0, 0x100)) if c in text.cmap]
for size in (18, 24, 28, 36, 48):
    font(text, f"track_fonts_latin_{size}", size, chars, None, "Saira Semi Condensed SemiBold (Latin-1)")
bold = m.Source(HERE / "third_party_fonts" / "SairaSemiCondensed-Bold.ttf")
figures = [c for c in m.NUMBER_CHARS if ord(c) in bold.cmap]
for size in (64, 104, 112):
    font(bold, f"track_fonts_numbers_{size}", size, figures, "track_fonts_latin_48",
         "Saira Semi Condensed Bold, large figures")
# The dash's gear: as large as its panel takes, its own characters only.
font(bold, "track_fonts_gear_200", 200, sorted("0123456789NRPD-"), "track_fonts_latin_48",
     "Saira Semi Condensed Bold, the gear")
print("fonts written to", OUT)
