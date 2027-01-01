"""Lettering of the game: Logo.png for the menu."""
import os, sys
import numpy as np
from PIL import Image, ImageDraw
from metal import *
HERE = os.path.dirname(os.path.abspath(__file__))
S = 2; W0, H0 = 1480, 484; W, HH = W0 * S, H0 * S

def line(text, unit, gap, y, cx=W / 2):
    m = Image.new('L', (W, HH)); draw_text(m, text, cx - text_width(text, unit, gap) / 2, y, unit, gap); return m

def solid(cv, m, stops, bevel, y0, y1, depth, outline):
    a = np.asarray(m, np.float32) / 255
    ex = a.copy()
    for k in range(1, depth + 1): ex = np.maximum(ex, shift(a, (k, 0), order=0))
    rim = grow(ex, outline); cv.put((4, 10, 28), drop(rim, 7 * S, 6 * S) * .75)      # shadow
    cv.put((10, 24, 60), rim)                                                           # dark rim
    y = np.mgrid[0:HH, 0:W][0]; cv.put(ramp(np.clip((y - y1) / depth, 0, 1), [(0, (52, 92, 160)), (1, (20, 44, 96))]), ex)  # thickness
    c, a = metal(m, stops, bevel, y0, y1, .018); cv.put(c, a)

cv = Canvas(W, HH)
big, mid, small = 19.6 * S, 8.6 * S, 8.6 * S
wide = text_width('DEFINITIVE', big, 13 * S)
yb = 131 * S; ys = 19 * S; ye = yb + 10 * big + 34 * S
bars = Image.new('L', (W, HH)); d = ImageDraw.Draw(bars); x0, x1 = W / 2 - wide / 2, W / 2 + wide / 2
for y, t, u, g in ((ys, 'ZH', small, 9 * S), (ye, 'EDITION', mid, 15 * S)):
    half = text_width(t, u, g) / 2 + 30 * S; cy = y + 5 * u
    for k, (o, th) in enumerate(((-15 * S, 9 * S), (4 * S, 9 * S))):
        cut = (14 if k == 0 else 34) * S
        d.polygon([(x0 + cut, cy + o), (W / 2 - half, cy + o), (W / 2 - half - 9 * S, cy + o + th), (x0 + cut + 9 * S, cy + o + th)], fill=255)
        d.polygon([(x1 - cut, cy + o), (W / 2 + half, cy + o), (W / 2 + half + 9 * S, cy + o + th), (x1 - cut - 9 * S, cy + o + th)], fill=255)
solid(cv, bars, NAVY, 3 * S, ys, ye + 10 * mid, 3 * S, 3 * S)
solid(cv, line('ZH', small, 9 * S, ys), ICE, 5 * S, ys, ys + 10 * small, 5 * S, 4 * S)
solid(cv, line('EDITION', mid, 15 * S, ye), ICE, 5 * S, ye, ye + 10 * mid, 5 * S, 4 * S)
solid(cv, line('DEFINITIVE', big, 13 * S, yb), ICE, 9 * S, yb, yb + 10 * big, 10 * S, 6 * S)
im = cv.image((W0, H0)); im.save(os.path.join(HERE, '..', 'pictures', 'Logo.png')); print(im.size, im.getbbox())
