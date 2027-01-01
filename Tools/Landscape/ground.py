"""Definitive Edition: makes the materials of the ground out of the pictures of the original: colour without light + height, normals.

  python ground.py SOURCES OUT [names ...] [-preview]
SOURCES: folder with the pictures of the original (name.png) and the enlarged ones (name_x4.png). OUT gets name.dds, name_rel.dds and ground.txt.
What a texture consists of is written in RECIPES. The structure (blades of grass, stones, cracks, ripples) is made here as a real relief, the
colours and the places of the patches come from the old picture. The painted light of the old picture is taken out."""
import json, math, os, sys, time, zlib
import numpy as np, torch
from PIL import Image
from groundlib import *

N = 2048


def P(**k): return k


def grass(length=(1.1, 2.3), width=(0.13, 0.24), height=(0.5, 1.2), density=13.0, mask=None, **k):
    return dict(k, grass=dict(length=length, width=width, height=height, density=density), mask=mask)


SPRIG = dict(length=(0.35, 0.8), width=(0.09, 0.16), height=(0.15, 0.5), density=26.0, tufts=0.5)
SPECK = dict(length=(0.18, 0.42), width=(0.06, 0.11), height=(0.08, 0.30), density=70.0, tufts=0.15)
CUSHION = dict(size=(0.08, 0.22), height=(0.10, 0.38), density=40.0)
SMALL = dict(length=(0.5, 1.1), width=(0.11, 0.19), height=(0.3, 0.8), density=26.0)
SHORT = dict(length=(0.8, 1.7), width=(0.13, 0.22), height=(0.35, 0.9), density=16.0)
LONG = dict(length=(1.8, 3.6), width=(0.13, 0.25), height=(0.9, 1.9), density=9.0, tufts=0.4)
STRAW = dict(length=(1.6, 3.2), width=(0.10, 0.18), height=(0.7, 1.6), density=16.0, tufts=0.3)
HEATH = dict(leaf=dict(size=(0.25, 0.6), height=(0.2, 1.0), density=9.0))
FINE = dict(grain=0.035, detail=0)

# paint: relief from the painted light, deviation in units | widest, finest: sizes of it in units | light: where it comes from in the picture
# grain: fine roughness | wave: soft bumps | pebble: (number for 100 square units, smallest, biggest radius) | crack: depth of thin dark lines
# crumbs: like pebble, but out of the earth itself and close together | rock: stones that can be seen in the picture (mask, height) | keep: how much of the brightness of the points stays in the colour
# calm: how much painted light and dark of bigger patches is taken out
SAND = dict(sand=1.0, grain=0.035, detail=0, paint=0.05, wave=0.12, pebble=(14, 0.10, 0.33), steep=0.06, keep=0.9)
ROUGH = dict(sand=1.0, grain=0.035, detail=0, paint=0.07, wave=0.10, pebble=(130, 0.09, 0.27), motley=0.55, pits=0.2, steep=0.09, keep=0.9)
CLOD = dict(grain=0.035, detail=0, paint=0.38, crumbs=(500, 0.10, 0.55), pebble=(9, 0.4, 1.2), steep=0.20, keep=0.6)
GRAVEL = dict(grain=0.035, detail=0, paint=0.2, crumbs=(900, 0.08, 0.40), pebble=(35, 0.25, 0.75), steep=0.14, keep=0.6)
CRACK = dict(grain=0.035, detail=0, crack=0.20, deep=0.22, wave=0.15, pebble=(4, 0.1, 0.3), steep=0.05)
# litter: trodden earth with crumbs and small stones, light and dark, and dry twigs. (tries for 100 square units, smallest, biggest radius), height of the twigs
LITTER = dict(grain=0.035, detail=0, paint=0.10, wave=0.15, litter=(2200, 0.06, 0.45), twig=0.10, steep=0.09)
SNOW = dict(grain=0.02, detail=3, paint=0.05, wave=0.12, keep=0.25, steep=0.05)
# rock. steep: slope of the forms, painted, near, broken: shares of the big and small forms of the picture and of plates that are only made here, rough: fine structure, gap, hole: depth of cracks and scars
ROCK = dict(cliff=1.0, steep=0.30)
LAYERS = dict(cliff=1.0, steep=0.30, wide=4.0)                                                    # lies in layers
COLUMNS = dict(cliff=1.0, steep=0.40, wide=0.3)                                                   # stands in columns
SMOOTH = dict(cliff=1.0, steep=0.30, wide=4.0, painted=0.9, broken=0.05, rough=0.03)              # sandstone, ground smooth by the wind
HARD = dict(grain=0.02, detail=4, asphalt=0.10, paint=0.05, steep=0.05, keep=0.5, hand=1, gloss=0.03)
CONCRETE = dict(grain=0.02, detail=4, asphalt=0.05, paint=0.06, steep=0.05, keep=0.6, gloss=0.03)
PAVING = dict(joint=0.5, steep=0.40, keep=0.5, hand=1, detail=4)
CLOVER = dict(size=(0.25, 0.6), height=(0.2, 1.0), density=7.0)
TUFT = dict(length=(0.45, 1.1), width=(0.08, 0.14), height=(0.2, 0.7), density=22.0, tufts=0.6)


def long_lines(dark, length, turns=12, steps=11):
    """how dark it is along the best line through every point: for each direction the middle of the values on the way, the darkest direction counts"""
    best = torch.zeros_like(dark); d = blur(dark, 0.02 * length)
    for k in range(turns):
        a = math.pi * k / turns; way = torch.stack([torch.roll(d, (round(math.sin(a) * length * (j / (steps - 1) - 0.5)), round(math.cos(a) * length * (j / (steps - 1) - 0.5))), (0, 1)) for j in range(steps)])
        best = torch.maximum(best, way.sort(0)[0][2:5].mean(0)); del way  # nearly the whole way has to be dark
    return best


def middle_lines(dark, soft, width):
    """thin lines along the middle of dark streaks: distance to the ridge from the first and second derivatives, and how sharp the ridge is"""
    d = blur(dark, soft); gx, gy = (torch.roll(d, -1, 1) - torch.roll(d, 1, 1)) / 2, (torch.roll(d, -1, 0) - torch.roll(d, 1, 0)) / 2
    xx = torch.roll(d, -1, 1) + torch.roll(d, 1, 1) - 2 * d; yy = torch.roll(d, -1, 0) + torch.roll(d, 1, 0) - 2 * d; xy = (torch.roll(gx, -1, 0) - torch.roll(gx, 1, 0)) / 2
    root = (((xx - yy) / 2) ** 2 + xy ** 2).sqrt(); bend = (xx + yy) / 2 - root; other = (xx + yy) / 2 + root; a = 0.5 * torch.atan2(2 * xy, xx - yy) + math.pi / 2
    away = (gx * torch.cos(a) + gy * torch.sin(a)).abs() / (-bend).clamp(min=1e-7); sharp = (-bend).clamp(min=0) * soft * soft * smooth(1.0, 0.3, (other / bend.clamp(max=-1e-7)).clamp(0, 1))
    return smooth(1.0, 0.35, away / width) * (bend < 0), sharp


def on(ground, plants=SMALL, mask='green', **k):
    """plants in patches on another ground"""
    return {**ground, 'grass': plants, 'mask': mask, 'raise_': 0.12, **k}


def with_(ground, **k): return {**ground, **k}


RECIPES = {
    # ---- grass
    'tmgras31a': grass(**LONG, keep=0.5), 'tmgras23a': grass(**SHORT, tufts=0.75, paint=0.25), 'tmgras22a': grass(**SHORT, tufts=0.75, paint=0.25),
    'tmgras12a': grass(**LONG, lean=(0.0, -0.9), paint=0.15), 'tmgras12b': grass(**LONG, lean=(0.0, -0.9), paint=0.15), 'tmgras11a': grass(**LONG, lean=(0.0, -0.6), paint=0.3, light=(0, -1), widest=16),
    'tmgras11b': grass(**LONG, lean=(0.0, -0.6), paint=0.3, light=(0, -1), widest=16), 'tlgras01a': grass(**SHORT, paint=0.45, widest=14, finest=1.5, calm=0.6),
    'tmgras08a': grass(**LONG, lean=(0.0, -0.7)), 'tmgras09a': grass(**LONG, lean=(0.0, -0.7), paint=0.25, light=(0, -1), widest=16), 'tmgras38': grass(**LONG, lean=(0.0, -0.7), paint=0.25, light=(0, -1), widest=16),
    'tmgras32a': grass(**LONG), 'tlgras02a': grass(**SHORT, paint=0.45, widest=14, finest=1.5, calm=0.6), 'tmgras14a': grass(**SHORT), 'tmgras14c': grass(**SHORT, paint=0.3, widest=14, finest=1.5),
    'txgras01a': grass(**SHORT, keep=0.35), 'tmgras36a': grass(**STRAW), 'tmgras30a': grass(**STRAW), 'tmgras29a': grass(**STRAW, lean=(0.0, -0.8)), 'tmgras10a': grass(**STRAW, lean=(0.0, -0.7)),
    'tmgras37d': grass(**SHORT, leaf=CLOVER), 'tmgras37b': grass(**SHORT, leaf=CLOVER), 'tmgras37f': grass(**SHORT, leaf=CLOVER), 'tmgras37g': grass(**SHORT, leaf=CLOVER, pebble=(6, 0.2, 0.7)),
    'tmgras04a': grass(**LONG, keep=0.4), 'tmgras13a': grass(**SHORT, keep=0.4), 'tmgras33a': grass(**STRAW, keep=0.5), 'tmgras07a': grass(**STRAW, keep=0.5), 'tmgras35a': grass(**SHORT, keep=0.4),
    'tmgras06a': grass(**STRAW, keep=0.5), 'tmgras05a': grass(**SHORT, keep=0.5), 'tmgras02a': grass(**LONG, keep=0.4), 'tmgras03a': grass(**LONG, keep=0.4), 'tmgras27a': grass(**LONG, tufts2=1, paint=0.4, light=(0, -1), keep=0.4),
    'tmgras26a': grass(**SHORT, leaf=CLOVER, paint=0.3), 'tmgras18a': grass(**SHORT, leaf=CLOVER, keep=0.6), 'tmgras14b': grass(**SMALL, leaf=CLOVER, keep=0.6), 'tmgras13b': grass(**SMALL, leaf=CLOVER, keep=0.6),
    'tmgras15a': grass(**SMALL, leaf=CLOVER, keep=0.5), 'tmgras19a': grass(**LONG, paint=0.15), 'tmgras34a': grass(**SHORT, leaf=CLOVER, keep=0.5), 'tmgras16a': grass(**SHORT, keep=0.4, pebble=(10, 0.2, 0.6)),
    'tggrass02': grass(**SHORT, keep=0.5, pebble=(2, 0.2, 0.6)), 'tlgras01b': on(SNOW, SPRIG, 'colour', thr=0.22, keep=0.7), 'tmgras20a': grass(**LONG, keep=0.5),
    'tmgras28c': on(CLOD, SHORT, thr=0.02, paint=0.35), 'tmgras28a': on(CLOD, SHORT, thr=0.02, paint=0.35), 'tmgras21a': on(CLOD, SHORT, thr=0.0, paint=0.35, rock=('bright', 0.7)), 'tmgras25a': on(CLOD, SHORT, thr=0.0, paint=0.35),
    'tmgras17a': grass(**SHORT, mask='notrock', rock=('grey', 1.6), pebble=(5, 0.2, 0.6), paint=0.1), 'tmgras37c': grass(**SHORT, mask='notrock', rock=('grey', 1.1), pebble=(8, 0.2, 0.6), leaf=CLOVER),
    'tmgras24a': grass(**SHORT, mask='notrock', rock=('grey', 1.4), pebble=(8, 0.2, 0.7), paint=0.3), 'tmgras24b': grass(**STRAW, mask='notrock', rock=('grey', 1.4), pebble=(8, 0.2, 0.7), paint=0.3),
    'tmcliff11a': grass(**SHORT, mask='notrock', rock=('bright', 1.4), pebble=(5, 0.2, 0.7), paint=0.25), 'tmgras04b': with_(CLOD, pebble=(12, 0.3, 0.9), rock=('bright', 0.8), rthr=0.17),
    'tmcrops01a': on(CLOD, dict(length=(0.8, 1.9), width=(0.18, 0.34), height=(0.8, 2.0), density=16.0), raise_=0.8, hand=1, thr=0.02),
    # ---- sand
    'tmsand09a': P(**ROUGH), 'tmsand09b': P(**ROUGH), 'tmsand09c': P(**ROUGH), 'tmsand09d': P(**ROUGH), 'tmsand09e': P(**ROUGH), 'tmsand03a': P(**FINE, paint=0.05, light=(0, -1), ripple=(2.6, 0.22, 0.08), pebble=(5, 0.12, 0.3), steep=0.14, keep=0.5),
    'tmsand03b': P(**FINE, paint=0.05, light=(0, -1), ripple=(2.6, 0.22, 0.08), pebble=(5, 0.12, 0.3), steep=0.14, keep=0.5), 'tmsand01a': P(**FINE, paint=0.05, light=(0, -1), ripple=(2.6, 0.22, 0.08), pebble=(5, 0.12, 0.3), steep=0.14, keep=0.5),
    'txsand04b': P(**FINE, ripple=(5.0, 0.4, -0.35), pebble=(3, 0.12, 0.3), steep=0.15), 'txsand03a': P(**FINE, ripple=(4.4, 0.4, 0.45), pebble=(3, 0.12, 0.3), steep=0.15),
    'tlsand03c': P(**SAND), 'tlsand03a': P(**SAND), 'tlsand02a': P(**SAND), 'tlsand01a': P(**SAND), 'tmsand14': P(**SAND), 'tmsand04b': P(**SAND), 'tmsand13a': P(**SAND), 'tmsand02a': with_(LITTER, paint=0.05), 'txsand04c': with_(SAND, pits=0.15), 'txsand05a': with_(SAND, paint=0.14, steep=0.12),
    'txsand02a': with_(ROUGH, keep=0.4), 'txsand01b': with_(ROUGH, keep=0.4), 'txsand04a': with_(SAND, paint=0.14, pits=0.2, steep=0.12), 'tmsand04a': with_(SAND, wave=0.2, paint=0.10, steep=0.08),
    'tlsand05a': with_(SAND, rock=('bright', 0.4)), 'tlsand03f': with_(SAND, rock=('bright', 0.4)), 'tlsand03d': with_(SAND, rock=('bright', 0.4)), 'tmsand04c': with_(SAND, rock=('bright', 0.5)),
    'tmsand13b': with_(SAND, rock=('dark', 0.45), rthr=0.12), 'tmsand13c': with_(SAND, rock=('dark', 0.6), rthr=0.15), 'tmsand13d': with_(SAND, rock=('dark', 0.6), rthr=0.15),
    'tmsand11a': on(SAND, TUFT, 'dark', thr=0.07, plant=0.9, pebble=(12, 0.12, 0.5)), 'tmsand10a': on(SAND, TUFT, pebble=(12, 0.12, 0.5)), 'tmsand10b': on(SAND, TUFT, 'green', thr=-0.13, pebble=(12, 0.12, 0.5)),
    'tmsand07a': on(SAND, SPRIG, thr=-0.15), 'tmsand12a': on(SAND, SPRIG, thr=-0.10), 'tmsand13h': on(SAND, None, 'colour', thr=0.42, leaf=CUSHION), 'tmsand13g': on(SAND, None, 'colour', thr=0.42, leaf=CUSHION), 'tmsand13f': on(SAND, None, 'colour', thr=0.42, leaf=CUSHION), 'tmsand13e': on(SAND, None, 'dark', thr=0.10, leaf=CUSHION),
    'tlsand03b': on(SAND, SPRIG, thr=-0.13), 'tlsand02b': on(SAND, SPRIG, thr=-0.13), 'tlsand03g': on(SAND, SPRIG, thr=-0.09), 'tlsand06a': on(SAND, SPRIG, thr=-0.09), 'tmsand04d': on(SAND, SPRIG, thr=-0.09), 'tmsand04e': on(SAND, SPRIG, thr=-0.07), 'tmsand08a': on(SAND, SPRIG, thr=-0.09),
    'tmsand09f': with_(ROUGH, keep=1.0, paint=0.12), 'tmsand09g': with_(ROUGH, pits=0.1), 'tmsand09h': with_(ROUGH, pits=0.1), 'tmsand09i': with_(ROUGH, pits=0.1), 'txsand09a': with_(ROUGH, keep=0.7), 'txsand07a': with_(ROUGH, keep=0.7), 'tggrcsand01': with_(GRAVEL, keep=0.4),
    # ---- earth
    'tmdirt12a': P(**CLOD), 'tmdirt10a': P(**CLOD), 'tmdirt05a': P(**GRAVEL), 'tmdirt14a': P(**CLOD), 'tmdirt11a': with_(CLOD, pebble=(8, 0.3, 0.8), rock=('bright', 0.8), steep=0.15), 'tmdirt13a': with_(CLOD, pebble=(8, 0.3, 0.8), rock=('bright', 0.6), steep=0.15),
    'tmdirt07e': P(**CRACK), 'tmdirt07d': P(**CRACK), 'tmdirt07b': P(**CRACK), 'tmdirt07a': P(**CRACK), 'tmdirt07c': on(CRACK, thr=-0.09), 'tmdirt15a': P(grain=0.012, detail=3, crack=0.18, deep=0.22, wave=0.12, gloss=0.35, steep=0.04), 'tmdirt03a': P(**LITTER),
    'tmdirt06b': with_(CLOD, steep=0.13, crumbs=(300, 0.08, 0.35), pebble=(3, 0.2, 0.5)), 'tmdirt08a': with_(CLOD, steep=0.16, crumbs=(300, 0.08, 0.35), pebble=(4, 0.2, 0.5)), 'tmdirt09a': with_(CLOD, steep=0.22, widest=14), 'tmdirt06d': with_(CLOD, fine=0.26, steep=0.12, keep=0.7, crumbs=(300, 0.08, 0.35), pebble=(3, 0.2, 0.5)),
    'tmdirt04a': grass(**LONG, keep=0.6, lean=(0.0, -0.7)), 'tmdirt02a': with_(CLOD, fine=0.18, keep=0.9, steep=0.15), 'tmdirt01a': with_(CLOD, keep=0.8, steep=0.15), 'txdirt01a': with_(GRAVEL, keep=0.35), 'txdirt02a': with_(GRAVEL, keep=0.35), 'txdirt03a': with_(GRAVEL, keep=0.35), 'txwood01a': grass(**STRAW, keep=0.3), 'txwood01b': grass(**STRAW, keep=0.3),
    'tmrock01a': with_(GRAVEL, pebble=(110, 0.3, 1.1), steep=0.2), 'tmrock01b': with_(GRAVEL, pebble=(110, 0.3, 1.1), steep=0.2), 'tmrock01c': with_(GRAVEL, pebble=(110, 0.3, 1.1), steep=0.2), 'txrock06a': with_(GRAVEL, pebble=(200, 0.3, 1.0), keep=0.35),
    'txrock01a': with_(GRAVEL, pebble=(200, 0.3, 1.0), keep=0.35), 'txrock02a': with_(GRAVEL, pebble=(200, 0.3, 1.0), keep=0.35), 'txrock04a': with_(GRAVEL, pebble=(200, 0.3, 1.0), keep=0.35), 'txrock03a': with_(GRAVEL, pebble=(340, 0.5, 1.7), keep=0.35), 'txrock03b': with_(GRAVEL, pebble=(340, 0.5, 1.7), keep=0.35),
    # ---- snow
    'tmsnow01a': with_(SNOW, paint=0.08, steep=0.06), 'tmsnow02a': with_(SNOW, rock=('dark', 0.7), rthr=0.07), 'tmsnow03b': on(SNOW, SPECK, 'colour', keep=0.8), 'tmsnow03a': on(SNOW, SPECK, 'colour', keep=0.8), 'tmsnow03c': on(SNOW, SPECK, 'colour', keep=0.8),
    'tlsnow01a': with_(SNOW, paint=0.06, steep=0.07), 'txsnow04a': with_(SNOW, paint=0.10, steep=0.10), 'txsnow02a': with_(SNOW, paint=0.10, steep=0.10), 'txsnow01a': on(SNOW, SPECK, 'colour', thr=0.12, keep=0.95), 'txsnow03a': on(SNOW, SPECK, 'colour', thr=0.12, keep=0.95),
    # ---- roads and yards
    'txconc04a': with_(CONCRETE, paint=0.12, steep=0.09), 'txconc06a': P(**CONCRETE), 'txconc05a': P(**CONCRETE), 'txconc02a': P(**CONCRETE), 'txconc01a': P(**CONCRETE), 'txconc03a': P(**CONCRETE), 'tmconc01a': P(**CONCRETE), 'tmconc01b': with_(CONCRETE, keep=0.9),
    'txasph01a': P(**HARD), 'txasph02a': P(**HARD), 'txasph03a': P(**HARD), 'trtasflt': P(**HARD), 'txpklt01c': with_(HARD, keep=1.0, calm=0.0),
    'txcobb01a': P(**PAVING), 'txrock05a': P(**PAVING), 'txrock07a': P(**PAVING), 'tgcobble01': P(**PAVING), 'tlcobble03': P(**PAVING), 'tlcobble04': P(**ROCK), 'trwood1': with_(HARD, asphalt=0.0),
    # ---- rock
    'tlcliff11a': P(**SMOOTH), 'tmcliff12a': with_(ROCK, steep=0.5, moss='warm', plant=0.9), 'tmcliff23a': with_(ROCK, moss='warm', thr=None), 'tlcliff06b': with_(ROCK, steep=0.3, moss='green', thr=0.05), 'tmcliff01a': with_(ROCK, steep=0.3, moss='green', thr=0.05), 'tmcliff04a': with_(ROCK, moss='warm'),
    'tmcliff06d': with_(ROCK, steep=0.25), 'tlcliff12a': with_(ROCK, steep=0.28), 'tlcliff13a': with_(ROCK, steep=0.28), 'tmcliff15c': with_(ROCK, steep=0.3), 'tmcliff16a': with_(ROCK, steep=0.3), 'tmcliff17c': with_(ROCK, steep=0.3), 'tlcliff01b': with_(ROCK, steep=0.3), 'tmcliff22a': with_(ROCK, steep=0.3),
}
for _n in 'tlcliff08a tmcliff20a tmcliff15b tmcliff05a tlcliff10a tmcliff15a tmcliff05b tmcliff08b tmcliff08a tmcliff21a tmcliff17a tmcliff19a tmcliff06c tlcliff03b tlcliff03a tmcliff24b tmcliff09a tmcliff02a tlcliff07a tlcliff09a tmcliff06b tmcliff10a tmcliff03a tmcliff17b tmcliff10b tmcliff13a tmcliff09b tmcliff13b tmcliff18a tlcliff01a'.split():
    RECIPES[_n] = P(**ROCK)
for _n in ('tmcliff05a', 'tmcliff05b'): RECIPES[_n] = P(**LAYERS)
for _n in ('tmcliff20a', 'tlcliff10a'): RECIPES[_n] = with_(SMOOTH, rough=0.04)
for _n in ('tlcliff08a', 'tmcliff08b'): RECIPES[_n] = P(**COLUMNS)


def picture(folder, name):
    old = Image.open(f'{folder}/{name}.png').convert('RGB'); hi = f'{folder}/{name}_x4.png'
    new = Image.open(hi).convert('RGB') if os.path.exists(hi) else old
    t = lambda im: torch.tensor(np.asarray(im), device=D).float() / 255
    return t(old), t(new)


def cluster(img, what, u, thr=None, size=0.22):
    """0..1: where the picture shows this material"""
    s = blur(img, size * u); Y = lum(s); sat = s.max(-1)[0] - s.min(-1)[0]
    if what == 'all': return torch.ones_like(Y)
    if what == 'green': x = (s[..., 1] - s[..., 0]) / Y.clamp(min=0.05); t = -0.02 if thr is None else thr; return smooth(t - 0.03, t + 0.03, x)
    if what == 'colour': x = sat / Y.clamp(min=0.05); t = 0.2 if thr is None else thr; return smooth(t - 0.05, t + 0.05, x)
    elif what == 'grey': x = Y * 1.5 - sat * 2 + s[..., 2] * 0.5
    elif what == 'bright': x = Y - blur(Y, 3 * u); t = thr or 0.09; return smooth(t - 0.03, t + 0.03, x)
    elif what == 'dark': x = blur(Y, 4 * u) - Y; t = thr or max(0.05, 1.8 * x.std().item()); return smooth(t * 0.8, t * 1.3, x)
    elif what == 'warm': x = (s[..., 0] - s[..., 2]) / Y.clamp(min=0.1)
    elif what == 'white': x = Y - sat
    else: raise ValueError(what)
    t = otsu(x); w = 0.25 * x.std().item()
    return smooth(t - w, t + w, x)


def make(folder, name, r):
    old, img = picture(folder, name); period = old.shape[0] / 3.2; seed = zlib.crc32(name.encode()) % 100000
    times = max(1, round(80 / period)); period *= times
    if times > 1: old = old.repeat(times, times, 1); img = img.repeat(times, times, 1)
    u = N / period; img = resize(img, N).clamp(0, 1); keep, calm = r.get('keep', 0.3), r.get('calm', 0.25)

    plants = r.get('grass') or r.get('leaf') or r.get('moss'); what = r.get('mask') or r.get('moss'); photo = img; mask = torch.ones(N, N, device=D)
    if what == 'notrock': mask = 1 - (cluster(img, r['rock'][0], u, r.get('rthr')) > 0.5).float()
    elif what:
        mask = cluster(img, what, u, r.get('thr')); wide = blur(mask, 0.15 * u); wide = (wide * 2.5).clamp(0, 1)[..., None]  # ground without the plants in the picture
        fill = blur(img * (1 - wide), 1.0 * u) / blur(1 - wide[..., 0], 1.0 * u)[..., None].clamp(min=0.02); far = (img * (1 - wide)).sum((0, 1)) / (1 - wide).sum().clamp(min=1)
        sure = (blur(1 - wide[..., 0], 1.0 * u) * 6).clamp(0, 1)[..., None]; img = img * (1 - wide) + (fill * sure + far * (1 - sure)) * wide

    # ---- colour without light
    Y = lum(img).clamp(min=0.02); low = blur(img, 1.1 * u); Yl = lum(low); wide = blur(img, 9 * u); Yw = lum(wide)
    hue = blur(img, 0.12 * u) / blur(Y, 0.12 * u)[..., None].clamp(min=0.04); hue_low = low / Yl[..., None]
    if 'cliff' in r: wide_hue = blur(img, 4 * u) / lum(blur(img, 4 * u)).clamp(min=0.02)[..., None]; hue_low = torch.lerp(wide_hue, hue_low, 0.85 * smooth(0.6, 1.0, Yl / lum(blur(img, 4 * u)))[..., None])
    hue = hue_low + (hue - hue_low) * (r.get('tint', 0.7) * smooth(0.65, 1.0, Y / Yl))[..., None]  # dark points have no reliable hue
    level = Yl * (Yw / Yl) ** calm; tone = (Y / Yl).clamp(0.72 if keep < 0.8 else 0.55, 1.45) ** keep
    if 'cliff' in r or r.get('sand'): tone = unpainted(Y, Yl, u, r.get('light', (-0.5, -1) if 'cliff' in r else (-1, -1)), r.get('real', 0.45)) if r.get('sand') else (blur(Y, 0.14 * u) / Yl).clamp(0.68, 1.35) ** r.get('real', 0.62); hue = hue_low + (blur(img, 0.3 * u) / blur(Y, 0.3 * u)[..., None].clamp(min=0.04) - hue_low) * (0.85 if 'cliff' in r else 0.6)
    loose = 'crumbs' in r or ('asphalt' in r and keep < 1.0)
    if loose: tone = (blur(Y, r.get('fine', 0.45) * u) / Yl).clamp(0.6, 1.4) ** keep; hue = hue_low + (blur(img, 0.45 * u) / blur(Y, 0.45 * u)[..., None].clamp(min=0.04) - hue_low) * 0.7  # finer than that the enlarged picture has only worms, crumbs and stones are made here
    flat = hue * (level * tone)[..., None]; target = hue_low * level[..., None]  # target: what it looks like from far away

    h = torch.zeros(N, N, device=D); color = flat.clone(); lean = None; soil = torch.ones(N, N, device=D)
    # ---- the ground itself
    if 'wave' in r: h += r['wave'] * noise(N, period / 9, seed + 1, 3)
    if 'paint' in r:
        p = from_paint(torch.log(Y), u, r.get('light', (-1, -1)), r.get('widest', 7.0), r.get('finest', 0.50 if loose else 0.12)); h += r['paint'] * (p / p.std()).clamp(-3, 3)
    if 'cliff' in r:
        # The picture decides what kind of rock it is: smooth faces stay smooth, its cracks, scars and layers are the only ones. What is made here is only finer than the picture can show
        light = r.get('light', (-0.5, -1)); a = r['cliff']; rms = lambda x: slopes(blur(x, 0.2 * u), u).pow(2).sum(-1).mean().sqrt().clamp(min=1e-6); own_ = lambda x: (x / x.std()).clamp(-3, 3)
        # Big forms: from the painted light. Small ones: what is dark lies deep. Painted light at that size would only turn spots and grains into streaks
        L = torch.log(Y); big = own_(from_paint(L, u, light, 16.0, r.get('form', 1.6))) + 0.6 * own_(blur(L, 0.7 * u) - blur(L, 5.0 * u)); near = own_(blur(L, 0.16 * u) - blur(L, 1.1 * u)); near = torch.where(near > 0, 0.45 * near, near)
        f = fracture(N, period, seed + 3, r.get('plates', (13, 5.5)), r.get('wide', 1.5)); f = blur(f / f.std(), 0.06 * u); fine = fracture(N, period, seed + 5, (2.2, 0.9), r.get('wide', 1.5)); fine = blur(0.5 * fine / fine.std() + 0.35 * noise(N, period / 1.8, seed + 4, 3, 0.65), 0.04 * u)
        rough = blur((torch.log(blur(Y, 0.12 * u)) - torch.log(blur(Y, 0.7 * u))).abs(), 1.5 * u); rough = (rough / rough.mean()).clamp(0.25, 1.8)  # where the picture is calm the stone is smooth
        # cracks: thin lines along the middle of long dark streaks. Scars: whole dark places with their own outline
        thin = (blur(Y, 1.2 * u) / blur(Y, 0.08 * u) - 1).clamp(0, 1.2); line_ = long_lines(thin, r.get('long', 3.0) * u); t = max(0.09, torch.quantile(line_.flatten()[::13], r.get('few', 0.93)).item())
        way = smooth(t * 0.6, t * 1.5, line_); width = (0.05 + 0.10 * smooth(t * 0.7, t * 3.0, line_)) * (0.7 + 0.6 * smooth(-0.9, 0.9, noise(N, period / 5, seed + 70, 3))) * u; mid, sharp = middle_lines(thin, 0.15 * u, width)
        line = blur(mid * way * smooth(0.006, 0.040, sharp), 0.025 * u).clamp(0, 1); dark = (blur(Y, 4.0 * u) / blur(Y, 0.28 * u) - 1).clamp(0, 3); scar = blur(smooth(r.get('scar', 0.55), r.get('scar', 0.55) + 0.7, dark), 0.08 * u)
        groove = torch.maximum(line * (0.35 + 0.65 * smooth(t * 0.7, t * 2.6, line_)), scar)
        h += a * (r['steep'] * (r.get('painted', 0.60) * big / rms(big) + r.get('near', 0.60) * near / rms(near) + r.get('broken', 0.15) * f / rms(f)) + r.get('rough', 0.05) * rough * fine / rms(fine)) - r.get('gap', 0.22) * line * (0.4 + 0.6 * way) - r.get('hole', 0.34) * scar
        k_, hue_, pore = rock_colour(h, None, period, u, seed); h = h - 0.02 * pore
        color = flat * (1 + 0.55 * (k_ - 1))[..., None] * (1 + 0.4 * (hue_ - 1)) * (1 - 0.22 * groove)[..., None]  # the relief makes them dark as well
    if 'ripple' in r:
        w, a, turn = r['ripple']; fy, fx = torch.meshgrid((torch.arange(N, device=D) + 0.5) / N, (torch.arange(N, device=D) + 0.5) / N, indexing='ij')
        rows = round(period / w); push = 0.35 * noise(N, period / 14, seed + 5, 3, 0.5, (1.0, 1.6)) + 0.10 * noise(N, period / 3, seed + 6, 2)
        k = round(rows * turn); ph = (fy * rows + fx * k + push) % 1.0; s = torch.where(ph < 0.68, ph / 0.68, (1 - ph) / 0.32); s = blur(s * s * (3 - 2 * s), 0.12 * u)
        h += a * 2 * (s - 0.5) * (0.35 + 0.65 * smooth(-0.9, 0.7, noise(N, period / 16, seed + 7, 2)))
    if 'crack' in r:  # A crack is a long connected line. Dark dots, commas and rings of the picture are no cracks: they stay as a soft change of tone
        thin = (blur(Y, 1.2 * u) / blur(Y, 0.05 * u) - 1).clamp(0, 1.0); line_ = long_lines(thin, r.get('long', 1.1) * u); t = max(0.05, torch.quantile(line_.flatten()[::13], r.get('few', 0.88)).item())
        way = smooth(t * 0.35, t * 1.1, line_); wide_ = (0.035 + 0.075 * smooth(t * 0.5, t * 2.5, line_)) * (0.7 + 0.6 * smooth(-0.9, 0.9, noise(N, period / 5, seed + 70, 3))) * u
        mid, sharp = middle_lines(thin, 0.13 * u, wide_); d = mid * way * smooth(0.004, 0.030, sharp) * (0.30 + 0.70 * smooth(t * 0.6, t * 2.6, line_)); groove = blur(d, 0.02 * u).clamp(0, 1); groove_ = -r['crack'] * groove - 0.06 * r['crack'] * blur(d, 0.5 * u)
        soft = (blur(Y, 0.13 * u) / Yl).clamp(0.50, 1.18) ** r.get('tone', 0.55); near = blur(cluster(img, 'bright', u, 0.15), 0.45 * u); soft = torch.lerp(soft, torch.ones_like(soft), smooth(0.05, 0.30, near)); soft = soft * (1 + 0.10 * noise(N, period / 0.8, seed + 71, 4, 0.65) * smooth(0.98, 0.80, soft))
        color = target * (1 + 0.03 * noise(N, period * 2, seed + 8, 3))[..., None] * soft[..., None] * (1 - r.get('deep', 0.30) * groove)[..., None]
    if 'litter' in r:  # The points of the picture are small stones and crumbs. As they are pixels there, only their number, place and colour are taken over, the form is made here
        fine = torch.log(blur(Y, 0.10 * u)) - torch.log(blur(Y, 0.9 * u)); rough = blur(fine.abs(), 0.8 * u); rough = smooth(0.75, 1.9, rough / rough.mean()); soft = (blur(Y, 0.55 * u) / Yl).clamp(0.6, 1.15)
        color = target * (soft * (1 + 0.05 * noise(N, period / 0.7, seed + 71, 4, 0.65)))[..., None]; many, a, b = r['litter']; tries = int(many * period * period / 100)
        q = stones(N, u, seed + 72, tries, (a, b), (0.18, 0.45), 2.6, 0.12 + 0.60 * rough, sink=0.32, round_=0.45); one, two = q['r'][2][q['b']], q['r'][1][q['b']]
        root = blur(img, 0.10 * u)[q['y'], q['x']][q['b']]; at = target[q['y'], q['x']][q['b']]; k_ = (lum(root) / lum(at).clamp(min=0.03)).clamp(0.55, 1.35); own_ = torch.where(two < 0.28, 0.58 + 0.25 * one, torch.where(two < 0.75, 0.84 + 0.20 * one, 1.10 + 0.35 * one))
        litter = dict(q, tint=torch.lerp(at, lum(at)[..., None].expand_as(at), (0.05 + 0.30 * one)[..., None]) * (0.4 * k_ + 0.6 * own_)[..., None])
        thin = (blur(Y, 1.2 * u) / blur(Y, 0.08 * u) - 1).clamp(0, 1.0); line_ = long_lines(thin, 3.4 * u); mid, sharp = middle_lines(thin, 0.20 * u, 0.13 * u)
        twig = blur(mid * smooth(0.10, 0.22, line_) * smooth(0.01, 0.04, sharp), 0.025 * u).clamp(0, 1); color = torch.lerp(color, target * torch.tensor([0.50, 0.42, 0.36], device=D), (0.9 * smooth(0.25, 0.7, twig))[..., None])
    if 'pits' in r:
        b, _, who = cells(N, round(period / 1.1), seed + 9); size = (torch.rand(round(period / 1.1) ** 2, device=D, generator=gen(seed)) ** 3)[who]
        h -= r['pits'] * smooth(0.45 * size + 0.02, 0.0, b) * smooth(-0.6, 0.8, noise(N, period / 12, seed + 10, 2))
    if 'joint' in r:  # paving stones: the dark lines of the picture are the joints
        d = blur(Y, 0.9 * u) / blur(Y, 0.08 * u) - 1; groove = smooth(0.03, 0.30, d); high = 1 - blur(groove, 0.12 * u); h += r['joint'] * (high + 0.06 * noise(N, period / 2, seed + 17, 3)); color = flat * (1 - 0.3 * groove)[..., None]
    if r.get('sand'):  # wind: loose sand has small ripples, between it lies a crust with coarse grains
        rough = smooth(-0.5, 0.9, noise(N, period / 13, seed + 62, 3, 0.55) - 2.2 * torch.log(blur(Y, 0.8 * u) / Yw)); k_, drift = sand_colour(rough, period, u, seed)
        fy, fx = torch.meshgrid((torch.arange(N, device=D) + 0.5) / N, (torch.arange(N, device=D) + 0.5) / N, indexing='ij'); rows = round(period / 1.05)
        ph = (fy * rows + fx * round(rows * 0.35) + 0.9 * noise(N, period / 9, seed + 63, 4, 0.55)) % 1.0; w_ = torch.where(ph < 0.64, ph / 0.64, (1 - ph) / 0.36); w_ = blur(w_ * w_ * (3 - 2 * w_), 0.05 * u)
        loose = smooth(0.35, 0.0, rough) * smooth(-0.2, 1.0, noise(N, period / 10, seed + 64, 2)); h = h + r['sand'] * (0.055 * loose * (w_ - 0.5) + 0.03 * rough * noise(N, period / 0.9, seed + 65, 3, 0.7)) * 3
        color = color * k_[..., None]
    if 'grain' in r:
        g = noise(N, period * 3.2, seed + 2, 3, 0.7); h += r['grain'] * g; color = color * (1 + 0.035 * g)[..., None]
    if 'asphalt' in r:
        q = stones(N, u, seed + 11, int(period * period * 5), (0.12, 0.3), (0.35, 0.6), 1.0); h += torch.where(q['hit'], q['h'] * r['asphalt'], 0.0)
        color = color * torch.where(q['hit'], 0.9 + 0.25 * q['r'][0][q['b']], torch.full_like(h, 0.93))[..., None]
    if 'crumbs' in r:  # more of them where the picture is rough
        many, a, b = r['crumbs']; rough = blur((torch.log(Y) - blur(torch.log(Y), 0.6 * u)).abs(), 1.2 * u); rough = smooth(0.4, 1.7, rough / rough.mean()) * 0.8 + 0.2
        q = stones(N, u, seed + 18, int(many * period * period / 100), (a, b), (0.35, 0.65), 1.6, rough, sink=0.35, round_=0.5); crumb = q['h'] * r.get('crumb', 0.8)
        own_ = (blur(Y, 0.12 * u) / blur(Y, 0.45 * u))[q['y'], q['x']].clamp(0.6, 1.5) ** 0.8; one = q['r'][0]  # light and dark crumbs in the same numbers as in the picture
        color = color * torch.where(q['hit'], (own_ * (0.88 + 0.24 * one))[q['b']], torch.full_like(h, 0.93))[..., None]
    own = slopes(blur(h, 1.0), u); factor = 1.0 if 'cliff' in r else r.get('steep', 0.08) / own.pow(2).sum(-1).mean().sqrt().clamp(min=1e-6)  # the sun is low, little is enough
    h = h * factor
    if 'crack' in r: h = h + groove_
    if 'crumbs' in r: h = h + crumb
    if 'litter' in r: h = h + r['twig'] * twig
    own = slopes(h, u); q = own.norm(dim=-1, keepdim=True); slope = own * (torch.tanh(q / 1.6) * 1.6 / q.clamp(min=1e-4))

    # ---- stones
    def lay(q, tint, grow=1.0, rough=0.10):
        nonlocal h, color, slope
        z = q['h'] * grow; s = slopes(z, u); k = s.norm(dim=-1, keepdim=True); s = s * (torch.tanh(k / 1.8) * 1.8 / k.clamp(min=1e-4)); hit = q['hit']
        c = tint * (0.90 + 0.22 * q['r'][0][q['b']])[..., None] * (1 + rough * 0.5 * noise(N, period * 1.5, seed + 12, 3))[..., None]
        h = torch.where(hit, blur(h, 0.4 * u) + z, h); color = torch.where(hit[..., None], c, color); slope = torch.where(hit[..., None], s + 0.25 * slope, slope)
    if 'litter' in r: lay(litter, litter['tint'], rough=0.14)
    if 'pebble' in r:
        many, a, b = r['pebble']; q = stones(N, u, seed + 13, int(many * period * period / 100), (a, b), sink=0.3); root = flat[q['y'], q['x']][q['b']]
        k_ = r.get('motley', 0.0); two_ = (q['r'][1][q['b']] - 0.5) * 2; lay(q, (root * 0.75 + 0.25 * r.get('stone', 1.0) * target) * (1 + k_ * two_.sign() * two_.abs() ** 0.6 * 0.9)[..., None])
    if 'rock' in r:
        what, high = r['rock']; m = cluster(img, what, u, r.get('rthr')); m = (blur(m, 0.12 * u) > 0.5).float(); steps = int(1.4 * u); d = distance(m, steps) / u
        if what != 'dark' and r.get('slabs', 1):  # The stones of the picture: outline and colour are kept, the dark side (lower right) belongs to the stone as well
            k = int(0.10 * u); m = (blur(torch.maximum(m, torch.roll(m, (k, k), (0, 1)) * 0.9), 0.10 * u) > 0.36).float(); steps = int(1.4 * u); d = distance(m, steps) / u; soft = blur(m, 0.25 * u)
            b0, b1, who = cells(N, round(period / 2.2), seed + 14, warp=0.15); g = gen(seed + 15); n_ = round(period / 2.2) ** 2 + int(who.max()) + 1; big = smooth(0.05, 0.55, blur(d, 0.3 * u))
            top = smooth(0.0, 0.22, d) ** 0.7 * (0.35 + 0.65 * big); z = high * 0.62 * top * (1 + 0.16 * noise(N, period / 1.3, seed + 16, 4, 0.65) + 0.035 * noise(N, period / 0.35, seed + 17, 2, 0.6))
            c = blur(img * m[..., None], 0.07 * u) / blur(m, 0.07 * u)[..., None].clamp(min=0.05); mean = (img * m[..., None]).sum((0, 1)) / m.sum().clamp(min=1); hue_ = c / lum(c)[..., None].clamp(min=0.04); c = hue_ * (lum(mean) * (lum(c) / lum(mean)).clamp(0.55, 1.5) ** 0.6)[..., None]
            q = dict(hit=(m > 0) & (z > 0.03), h=z, b=who, r=[torch.rand(n_, device=D, generator=g) * 0.5 + 0.25]); lay(q, c, rough=0.07)
            if plants: mask = mask * (1 - q['hit'].float())
        elif what != 'dark':  # Whole stones where the picture shows the lit side of one. The light of the pictures comes from the upper left.
            w = 2 * int(0.22 * u) + 1; soft = blur(d, 0.10 * u); peak = soft >= tf.max_pool2d(tf.pad(soft[None, None], (w // 2,) * 4, mode='circular'), w, 1)[0, 0] - 1e-7
            yy, xx = torch.where(peak & (d > 0.10)); size = (d[yy, xx] * 1.55 + 0.10).clamp(max=1.9); s = 0.35 * d[yy, xx] * u
            q = stones(N, u, seed + 14, 0, at=((xx + s) % N, (yy + s) % N, size), flat=(0.55 * high / 1.1, 0.95 * high / 1.1), sink=0.2, round_=0.45)
            c = blur(img * m[..., None], 0.35 * u) / blur(m, 0.35 * u)[..., None].clamp(min=0.02); mean = (img * m[..., None]).sum((0, 1)) / m.sum().clamp(min=1); q['h'] = q['h'] * (1 + 0.10 * noise(N, period / 0.6, seed + 16, 3, 0.6))
            root = c[q['y'], q['x']][q['b']]; moss_ = smooth(0.2, 1.2, noise(N, period / 2.5, seed + 19, 3))[..., None]; lay(q, (root * 0.75 + 0.25 * mean) * (1 - 0.25 * moss_) + 0.20 * moss_ * target, rough=0.22)
            if plants: mask = torch.where(q['hit'], 0.0, torch.ones_like(mask)) if r.get('mask') == 'notrock' else mask * (~q['hit'])
        if what == 'dark':
          dome = torch.sqrt((1 - (1 - (d / 1.3).clamp(0, 1)) ** 2).clamp(min=0)); b0, b1, who = cells(N, round(period / 1.6), seed + 14, warp=0.15); g = gen(seed + 15); k = len(who.unique()) + round(period / 1.6) ** 2
          tx, ty = (torch.rand(k, device=D, generator=g) - 0.5)[who], (torch.rand(k, device=D, generator=g) - 0.5)[who]
          z = high * dome * (0.75 + 0.18 * noise(N, period / 3, seed + 16, 4, 0.6)) - 0.12 * high * smooth(0.12, 0.0, b1 - b0) * dome
          k_ = (m * (blur(Y, 4 * u) - Y).clamp(min=0) ** 1.5)[..., None]; mean = (img * k_).sum((0, 1)) / k_.sum().clamp(min=1e-3); c = blur(img * k_, 0.3 * u) / blur(k_[..., 0], 0.3 * u)[..., None].clamp(min=1e-4)  # the stone is the dark part of the spot, not the ground around it
          c = torch.where(blur(k_[..., 0], 0.3 * u)[..., None] > 1e-4, c, mean.expand_as(c)) * 1.35
          q = dict(hit=(m > 0) & (z > 0.02), h=z, b=who, r=[torch.rand(k, device=D, generator=g)]); lay(q, c * 0.7 + 0.3 * mean); target = torch.lerp(target, c, blur(m, 0.5 * u)[..., None] * 0.0)
    # ---- plants
    if plants:
        k = dict(r.get('grass') or (SMALL if r.get('moss') else {})); m = mask
        lift = r.get('raise_', 0.0); clump = noise(N, period / r.get('clumps', 4.0), seed + 22, 3, 0.6)
        if lift: s = blur(m, 0.35 * u) * lift; h = h + s; slope = slope + slopes(s, u)
        bump = 0.22 * clump * blur(m, 0.3 * u); h = h + bump; slope = slope + slopes(bump, u); base = blur(h, 0.25 * u); sets = []
        if what in ('green', 'colour', 'dark'):  # the plants of the picture themselves: there the blades have their roots, there the colour comes from
            fine_ = m * cluster(photo, what, u, r.get('thr'), 0.06); want = (fine_ > 0.5).float().mean().item() * r.get('more', 1.0); m = m * 0.06 + 0.94 * fine_
        if what and what != 'notrock':  # colour of the plants alone, not of the ground between them
            w = (m ** 2)[..., None]; own_ = blur(photo * w, 0.35 * u) / blur(w[..., 0], 0.35 * u)[..., None].clamp(min=0.02); some = (blur(m, 0.35 * u) * 4).clamp(0, 1)[..., None]
            mean = (photo * w).sum((0, 1)) / w.sum().clamp(min=1); flat = own_ * some + mean * (1 - some); flat = flat * r.get('plant', 1.0)
            q = (blur(m, 0.3 * u) * 1.3).clamp(0, 1)[..., None]; target = target * (1 - q) + flat * q
        flat = flat * (1 + 0.07 * clump)[..., None]; tufts = r.get('tufts', k.pop('tufts', 0.0)); k.pop('tufts2', None)
        leaf = dict(r['leaf']) if r.get('leaf') else None; tries = 5 if what in ('green', 'colour', 'dark') else 1
        for i in range(tries):  # patches of plants cover as much ground as the plants of the picture do
            sets = []
            if k.get('density') and not (r.get('leaf') and not r.get('grass')): sets.append(blades(N, u, seed + 20, m, tufts=tufts, lean=r.get('lean'), base=base, **k))
            if leaf: sets.append(leaves(N, u, seed + 21, m, **leaf))
            if tries > 1 and sets:
                cover = torch.zeros(N, N, dtype=torch.bool, device=D)
                for q in sets: cover |= q['hit'] & (q['h'] > h)
                cover = cover.float().mean().item(); r['_cover'] = (want, cover)
                if abs(cover / max(want, 1e-3) - 1) < 0.05: break
                f_ = min(max((want / max(cover, 1e-3)) ** 1.15, 0.2), 3.0)
                if k.get('density'): k['density'] *= f_
                if leaf: leaf['density'] *= f_
        if not what: color = color * 0.72; h = h - 0.25  # earth between the roots
        if what in ('green', 'colour', 'dark'):
            # The patches of the picture are made of light green, black and soil. What is left of their colour without the soil that is still visible
            # belongs to the blades: from far away the patch looks like the old one.
            cover_ = torch.zeros(N, N, dtype=torch.bool, device=D)
            for q in sets: cover_ |= q['hit'] & (q['h'] > h)
            share = blur(cover_.float(), 0.5 * u)[..., None]; zone, ground_ = blur(photo, 0.5 * u), blur(color, 0.5 * u); k_ = share.clamp(min=0.3); plant = ((zone - (1 - k_) * ground_) / k_).clamp(min=0.0)
            Yz = lum(zone)[..., None]; Yp = lum(plant)[..., None].clamp(min=0.02); plant = plant * (Yp.clamp(min=0.03).minimum(Yz * 1.25).maximum(Yz * 0.35) / Yp); w = (share.clamp(0, 1) ** 2) * (blur(m, 0.5 * u)[..., None] + 0.05); mean = (plant * w).sum((0, 1)) / w.sum().clamp(min=1e-3)
            flat = torch.lerp(mean.expand_as(plant), plant, 0.7 * smooth(0.25, 0.7, share)) * r.get('plant', 1.0) * (1 + 0.07 * clump)[..., None]; far = blur(photo, 1.1 * u); q = (blur(mask, 0.3 * u) * 1.3).clamp(0, 1)[..., None]; target = target * (1 - q) + far * q
        for q in sets:
            top = q['hit'] & (q['h'] > h); root = flat[q['y'], q['x']][q['b']]; one = q['r'][7][q['b']]
            c = root * ((0.74 + 0.46 * one if what in ('green', 'colour', 'dark') else 0.80 + 0.30 * one) + 0.16 * (q['at'] - 0.5))[..., None]; c = c * (1 + (0.05 * (q['r'][6][q['b']] - 0.5))[..., None] * torch.tensor([2.0, 0.5, -1.5], device=D))
            color = torch.where(top[..., None], c, color); slope = torch.where(top[..., None], q['slope'] + 0.35 * slopes(base, u), slope); h = torch.where(top, q['h'], h)

    # ---- height 0..1, brightness like the original
    h = h - 0.85 * blur(h, 2.0 * u); lo, hi = torch.quantile(h.flatten()[::11], torch.tensor([0.01, 0.995], device=D)).tolist(); depth = max(hi - lo, 0.05); h01 = ((h - lo) / depth).clamp(0, 1); h01 = h01 ** r.get('gamma', 1.0)
    color = color.clamp(0.0, 1.0)
    for _ in range(2):
        there = 0
        for sun in SUNS: c, plain = shade(color, h01, slope, depth, u, sun, steps=0); there = there + c / min(plain, 1.0) / len(SUNS)
        gain = (blur(lum(target), 7 * u) / blur(lum(there), 7 * u).clamp(min=0.01)).clamp(0.75, 1.35); color = color * gain[..., None]; color = color / color.max(-1, keepdim=True)[0].clamp(min=1.0)
    color = color * (old.reshape(-1, 3).mean(0) / color.reshape(-1, 3).mean(0)).mean().clamp(0.85, 1.1)  # measured in the game: as bright as the old one
    own_shadow = (seen(color, h01, slope, depth, u, 5) / seen(color, h01, slope, depth, u)).item()
    info = dict(shadow=own_shadow, mean=h01.mean().item(), period=period, relief=r.get('relief', 1.0), depth=depth, gloss=r.get('gloss', 0.0), detail=r.get('detail', 1 if r.get('grass') else 2 if r.get('cliff') else 0), hand=int(r.get('hand', 0)), mask=mask.mean().item() if plants else 0.0)
    return old, color, h01, slope, info


def preview(old, color, h01, slope, info, size=512):
    """old | new, the whole picture like from the normal camera, and a part of 32 units like zoomed in"""
    p = info['period']; u = N / p; sun = (0.81, -0.38, 0.45); lit, plain = shade(color, h01, slope, info['depth'], u, sun); plain = min(plain, 1.0)
    dark = shade(color, h01, slope, info['depth'], u, sun, cast=True)[0] * 1.6
    im = lambda x, n: tf.interpolate(x.permute(2, 0, 1)[None], (n, n), mode='bicubic' if x.shape[0] < n else 'area')[0].permute(1, 2, 0)
    far = int(p * 4); a, b = im(old * plain, far), im(lit, far); k = int(min(64, p) * 4); half_ = [a[:k * 1, :k], b[:k, :k]]
    c = int(32 / p * old.shape[0]); d = int(32 * u); half_ += [im(old[:c, :c] * plain, 256), im(lit[:d, :d], 256), im(dark[:d, :d], 256), im(h01[:d, :d, None].expand(-1, -1, 3), 256)]
    return (torch.cat([x[:256, :256] for x in half_], 1).clamp(0, 1) * 255).byte().cpu().numpy()


def growth(name, r, info):
    """share of the ground with grass, length of the blades in units, share of loose sand and dust, share of snow"""
    plants = r.get('grass') or r.get('moss'); share = info['mask'] if plants and 'crops' not in name else 0.0; long_ = sum(r['grass']['length']) / 2 if r.get('grass') else 0.8
    dust = 1.0 if 'sand' in name else 0.6 if 'dirt' in name and 'dirt15' not in name else 0.0; snow = 1.0 if 'snow' in name else 0.7 if name == 'tlgras01b' else 0.0
    return share, long_, dust * (1 - 0.8 * share), snow * (1 - 0.6 * share)


def details(out):
    """fine structure for the near view, 17 units wide: slope in R and G, brightness in B, change of the gloss in A, 128 is neutral in all (MATERIAL.md, section 4)"""
    n, u = 512, 512 / 17
    def one(i, h, tone):
        s = slopes(h, u); k = s.norm(dim=-1, keepdim=True); s = s * torch.tanh(k) / k.clamp(min=1e-4); im = torch.cat([s * 0.5 + 0.5, (0.5 + tone - tone.mean())[..., None].clamp(0, 1), torch.full((n, n, 1), 128 / 255, device=D)], -1)
        data, levels = b'', 0
        while True:
            data += bc7(im); levels += 1
            if im.shape[0] == 1: break
            im = half(im)
        dds(f'{out}/detail{i}.dds', n, levels, 98, data)
    g = noise(n, 110, 1, 1); s = noise(n, 60, 2, 2); one(0, 0.012 * g + 0.012 * s, 0.03 * g)                       # sand
    one(1, 0.02 * noise(n, 70, 3, 2, 0.5, (1.0, 2.2)), 0.03 * noise(n, 90, 4, 1))                                    # plants
    one(2, 0.03 * noise(n, 30, 5, 4, 0.7) - 0.03 * (noise(n, 12, 6, 3).abs() < 0.06).float(), 0.03 * noise(n, 40, 7, 3))  # rock
    one(3, 0.010 * noise(n, 120, 8, 1), 0.02 * noise(n, 150, 9, 1))                                                  # snow
    one(4, 0.02 * noise(n, 90, 10, 2, 0.7), 0.05 * noise(n, 100, 11, 1))                                             # asphalt, concrete


if __name__ == '__main__':
    src, out = sys.argv[1], sys.argv[2]; only = [a for a in sys.argv[3:] if a[0] != '-']; look = '-preview' in sys.argv
    os.makedirs(out, exist_ok=True); names = only or list(RECIPES); rows = []; table = {}
    if os.path.exists(out + '/ground.txt') and (only or '-missing' in sys.argv): table = {l.split()[0]: l for l in open(out + '/ground.txt').read().splitlines() if l}
    if not look and not ('-missing' in sys.argv and os.path.exists(out + '/detail4.dds')): details(out)
    for name in names:
        if '-missing' in sys.argv and name in table and os.path.exists(f'{out}/{name}_rel.dds'): continue
        t = time.time(); tidy(); old, color, h01, slope, i = make(src, name, RECIPES[name])
        if look: rows.append(preview(old, color, h01, slope, i))
        else: save_material(f'{out}/{name}', color, h01, slope, i['depth'], N / i['period'])
        table[name] = f"{name} {i['period']:g} {i['relief']:g} {i['depth']:.3f} {i['gloss']:g} {i['detail']} {i['hand']} {i['mean']:.3f} {i['shadow']:.3f} " + ' '.join('%.2f' % v for v in growth(name, RECIPES[name], i)); print(table[name], '%.1f s' % (time.time() - t), flush=True)
        if not look: open(out + '/ground.txt', 'w').write('\n'.join(table.values()) + '\n')  # a stop loses nothing
    if look: Image.fromarray(np.concatenate(rows)).save(out + '/preview.jpg', quality=92)
    else: open(out + '/ground.txt', 'w').write('\n'.join(table.values()) + '\n')
