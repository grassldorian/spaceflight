"""Makes the interface's figures font from B612 Mono: python Tools/figure_font.py

B612 Mono gives a full stop the width of a digit, which pulls figures apart ("1. 65", "15: 01: 10"). Here digits keep
their one width, so figures stay put while they change, and the points, colons, commas and spaces between them are
narrow. Writes Data/UI/Fonts/Figures-*.ttf (SIL Open Font License, like the original). Needs fontTools."""
import pathlib

from fontTools.ttLib import TTFont

FONTS = pathlib.Path(__file__).resolve().parent.parent / "Data" / "UI" / "Fonts"
SIDE = 95        # room on either side of a point, in font units (a digit is 1300 wide)
SPACE = 680

for weight in ("Regular", "Bold"):
    font = TTFont(FONTS / f"B612Mono-{weight}.ttf")
    glyphs, widths, names = font["glyf"], font["hmtx"], font.getBestCmap()
    for char in ".,:;":
        name = names[ord(char)]
        glyph = glyphs[name]
        shift = SIDE - glyph.xMin
        glyph.coordinates.translate((shift, 0))
        glyph.removeHinting()
        glyph.recalcBounds(glyphs)
        widths[name] = (glyph.xMax + SIDE, SIDE)
    for char in (" ", "\u00a0"):
        widths[names[ord(char)]] = (SPACE, 0)
    # No longer one width for all; and the tables of widths at small sizes are out of date.
    font["post"].isFixedPitch = 0
    font["OS/2"].panose.bProportion = 0
    for table in ("hdmx", "VDMX", "LTSH", "DSIG"):
        if table in font:
            del font[table]
    family = "PlanetSim Figures"
    for record in font["name"].names:
        text = {1: family, 3: f"{family} {weight}", 4: f"{family} {weight}", 6: f"PlanetSimFigures-{weight}", 16: family}.get(record.nameID)
        if text:
            record.string = text
    path = FONTS / f"Figures-{weight}.ttf"
    font.save(path)
    print(path.name, {char: widths[names[ord(char)]][0] for char in "0.,: "})
