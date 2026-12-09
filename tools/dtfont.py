#!/usr/bin/env python3
"""Convert Atkinson Hyperlegible (SIL OFL 1.1) into compact anti-aliased (4-bit)
bitmap fonts for Dipper's screens on the 2.8" NanoVNA-H.

    python3 tools/dtfont.py [outdir]     # writes outdir/dt_fonts.c, dt_fonts.h (default gfx/)

Needs Pillow. The TTFs are in tools/fonts/ with their licence (OFL.txt).

Character codes: 0x20..0x7E ASCII, plus single-byte codes for the symbols the
screens use (see DT_S_* in the generated dt_fonts.h).

The sizes follow doc/ui-plan.md ("Visual system"). Each font carries only the
characters its screens need, to keep flash down; drawing a character a font
lacks shows '?' (or nothing).

Based on DipStick-H's tools/dtfont.py (github.com/jiannazzone/NanoVNA-DipStick-H).
GPL v3 or later, same as the rest of Dipper.
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ATK = {400: os.path.join(HERE, 'fonts', 'AtkinsonHyperlegible-Regular.ttf'),
       700: os.path.join(HERE, 'fonts', 'AtkinsonHyperlegible-Bold.ttf')}

# Symbols beyond ASCII: code -> (character, C macro name)
EXTRA = {
    0x7F: ('Ω', 'OHM'),       # Ω (Greek capital omega; Atkinson has no U+2126)
    0x80: ('·', 'MIDDOT'),    # ·
    0x81: ('−', 'MINUS'),     # −
    0x82: ('°', 'DEGREE'),    # °
    0x83: ('–', 'ENDASH'),    # –
    0x84: ('µ', 'MICRO'),     # µ
    0x85: ('‹', 'LSAQUO'),    # ‹  back
    0x86: ('›', 'RSAQUO'),    # ›  more
    0x87: ('…', 'ELLIPSIS'),  # …
}
SYMBOLS = ''.join(chr(c) for c in EXTRA)
ASCII = ''.join(chr(c) for c in range(0x20, 0x7F))
DIGITS = '0123456789'
LETTERS = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz'

# name, weight, pixel size, charset, use. Each font is run-length encoded when
# that makes it at least 10 % smaller (decoding costs a little drawing time).
# A font with '.' needs ',' too: 'config separator 1' prints numbers with ','.
FONTS = [
    ('dt_font_huge',  700, 48, ' .,>' + DIGITS,                'SWR readout'),
    ('dt_font_title', 700, 22, ' .,-' + DIGITS + 'GHMkz',      'Tune frequency'),
    ('dt_font_head',  700, 16, ASCII + SYMBOLS,                'headings, row labels, quality word, messages'),
    ('dt_font_bold',  700, 13, ASCII + SYMBOLS,                'title bar, soft keys, badges'),
    ('dt_font_body',  400, 13, ASCII + SYMBOLS,                'details, help text'),
    ('dt_font_small', 400, 11, ASCII + SYMBOLS,                'notes, status bar'),
    ('dt_font_tiny',  400,  9, ' .,:-+' + DIGITS + 'GHMkz',     'chart labels'),
]
DEFAULT_FONT = 'dt_font_body'   # drawn when a text primitive names a font not in the table


def rle_encode(nibs):
    # byte = value << 4 | (run length - 1), runs of 1..16
    out, i = bytearray(), 0
    while i < len(nibs):
        v, n = nibs[i], 1
        while i + n < len(nibs) and nibs[i + n] == v and n < 16:
            n += 1
        out.append((v << 4) | (n - 1))
        i += n
    return out


def render_font(name, weight, size, charset, use):
    raw, rle = render(name, weight, size, charset, use, False), render(name, weight, size, charset, use, True)
    return rle if len(rle['data']) <= 0.9 * len(raw['data']) else raw


def render(name, weight, size, charset, use, rle):
    if '.' in charset and ',' not in charset:
        sys.exit(f'{name}: has "." but no ",", the decimal separator \'config separator 1\' uses')
    font = ImageFont.truetype(ATK[weight], size)
    asc, desc = font.getmetrics()
    codes = sorted(set(ord(c) for c in charset))
    first, last = codes[0], codes[-1]
    glyphs, data = [], bytearray()
    for code in range(first, last + 1):
        if code not in codes:
            glyphs.append(None)                  # not in this font
            continue
        ch = EXTRA[code][0] if code in EXTRA else chr(code)
        adv = int(round(font.getlength(ch)))
        bbox = font.getbbox(ch)              # relative to the left / line-top origin
        w, h = bbox[2] - bbox[0], bbox[3] - bbox[1]
        if ch == ' ' or w <= 0 or h <= 0:
            glyphs.append((len(data), 0, 0, 0, 0, adv))
            continue
        img = Image.new('L', (w, h), 0)
        ImageDraw.Draw(img).text((-bbox[0], -bbox[1]), ch, font=font, fill=255)
        px = img.load()
        nib = [min(15, int(px[x, y] * 15 / 255 + 0.5)) for y in range(h) for x in range(w)]
        off = len(data)
        if rle:
            data += rle_encode(nib)
        else:
            for i in range(0, len(nib), 2):
                a = nib[i]
                b = nib[i + 1] if i + 1 < len(nib) else 0
                data.append((a << 4) | b)
        glyphs.append((off, w, h, bbox[0], bbox[1], adv))
    if len(data) > 0xFFFF:
        sys.exit(f'{name}: {len(data)} bytes, more than a glyph offset can hold')
    return dict(name=name, first=first, last=last, glyphs=glyphs, data=data,
                height=asc + desc, ascent=asc, size=size, weight=weight, rle=rle, use=use)


def emit(fonts, cpath, hpath):
    names = [f['name'] for f in fonts]
    h = ['// Generated by tools/dtfont.py, do not edit.',
         '// Bitmaps converted from Atkinson Hyperlegible, Copyright 2020 Braille Institute',
         '// of America, Inc., SIL Open Font License 1.1: see gfx/FONTS-LICENSE.md.',
         '#pragma once', '#include <stdint.h>', '',
         '// 7 bytes a glyph (packed: off is read as two bytes on the M0, at no real cost)',
         'typedef struct __attribute__((packed)) { uint16_t off; uint8_t w, h; int8_t xo, yo; uint8_t adv; } dt_glyph_t;',
         '// map: NULL when g has an entry for every code first..last (zeros for one the',
         '// font lacks); for a font with few of them, g\'s index for code - first, 0xFF for none',
         'typedef struct { const dt_glyph_t *g; const uint8_t *bits; const uint8_t *map; uint8_t first, last, height, ascent, rle; } dt_font_t;',
         '', '// Fonts: weight, size, line height (the text y is the top of the line)']
    c = ['// Generated by tools/dtfont.py, do not edit. See dt_fonts.h for the licence.',
         '#include <stddef.h>',
         '#include "dt_fonts.h"', '']
    total = 0
    for f in fonts:
        n = f['name']
        h.append(f'extern const dt_font_t {n};{" " * (14 - len(n))}// {f["weight"]} {f["size"]:2d}px, line {f["height"]:2d}: {f["use"]}')
        codes = len(f['glyphs'])
        have = [i for i, g in enumerate(f['glyphs']) if g is not None]
        use_map = 7 * len(have) + codes < 7 * codes     # a byte a code beats an empty glyph a code
        c.append(f'static const dt_glyph_t {n}_g[] = {{')
        for i, g in enumerate(f['glyphs']):
            if g is None:
                if use_map:
                    continue
                g = (0, 0, 0, 0, 0, 0)
            off, w, hh, xo, yo, adv = g
            code = f['first'] + i
            label = chr(code) if 0x20 < code < 0x7F and chr(code) != '\\' else hex(code)
            c.append(f'  {{{off:5d},{w:3d},{hh:3d},{xo:3d},{yo:3d},{adv:3d}}}, // {label}')
        c.append('};')
        if use_map:
            idx = [have.index(i) if i in have else 0xFF for i in range(codes)]
            c.append(f'static const uint8_t {n}_m[{codes}] = {{')
            for i in range(0, codes, 24):
                c.append('  ' + ','.join(f'{v:3d}' for v in idx[i:i + 24]) + ',')
            c.append('};')
        c.append(f'static const uint8_t {n}_b[{len(f["data"])}] = {{')
        d = f['data']
        for i in range(0, len(d), 24):
            c.append('  ' + ','.join(f'0x{b:02x}' for b in d[i:i + 24]) + ',')
        c.append('};')
        m = f'{n}_m' if use_map else 'NULL'
        c.append(f'const dt_font_t {n} = {{{n}_g, {n}_b, {m}, 0x{f["first"]:02x}, 0x{f["last"]:02x}, {f["height"]}, {f["ascent"]}, {1 if f["rle"] else 0}}};')
        c.append('')
        size = len(d) + (7 * len(have) + codes if use_map else 7 * codes)
        total += size
        print(f'{n:14s} {"rle" if f["rle"] else "raw"} {f["weight"]} {f["size"]:3d}px  glyphs {len(have):3d}  {size / 1024:5.1f} KB', file=sys.stderr)
    print(f'total {total / 1024:.1f} KB', file=sys.stderr)
    h += ['', '// Every font dt_gfx can draw, by index (a text primitive keeps one byte)',
          f'#define DT_FONT_COUNT   {len(fonts)}',
          f'#define DT_FONT_DEFAULT {names.index(DEFAULT_FONT)}   // {DEFAULT_FONT}',
          'extern const dt_font_t *const dt_font_table[DT_FONT_COUNT];',
          '', '// Symbols beyond ASCII, for C strings: "50 " DT_S_OHM']
    for code, (ch, macro) in EXTRA.items():
        h.append(f'#define DT_S_{macro:9s} "\\x{code:02x}"   // U+{ord(ch):04X}')
    c.append('const dt_font_t *const dt_font_table[DT_FONT_COUNT] = {')
    c.append('  ' + ', '.join(f'&{n}' for n in names))
    c.append('};')
    with open(cpath, 'w') as fc:
        fc.write('\n'.join(c) + '\n')
    with open(hpath, 'w') as fh:
        fh.write('\n'.join(h) + '\n')


if __name__ == '__main__':
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(HERE, '..', 'gfx')
    emit([render_font(*f) for f in FONTS], os.path.join(out, 'dt_fonts.c'), os.path.join(out, 'dt_fonts.h'))
