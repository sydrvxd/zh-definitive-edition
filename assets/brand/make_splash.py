"""Start picture: own world map, own lettering. Splash.bmp"""
import os
from PIL import Image, ImageDraw, ImageEnhance, ImageFilter
HERE = os.path.dirname(os.path.abspath(__file__)); P = os.path.join(HERE, '..', 'pictures')
W, H = 960, 600
m = Image.open(os.path.join(P, 'Map.png')).convert('RGB'); s = max(W / m.width, H / m.height) * 1.02
m = m.resize((int(m.width * s), int(m.height * s)), Image.LANCZOS); x, y = (m.width - W) // 2, (m.height - H) // 2
m = ImageEnhance.Brightness(m.crop((x, y, x + W, y + H))).enhance(.80)
glow = Image.new('L', (W, H)); ImageDraw.Draw(glow).ellipse([60, 150, W - 60, H - 150], fill=130)
m.paste((3, 9, 26), (0, 0), glow.filter(ImageFilter.GaussianBlur(70)))
d = ImageDraw.Draw(m, 'RGBA')
for x in range(0, W, 8):
    n = 10 if x % 80 == 0 else 5
    d.line([(x, 14), (x, 14 + n)], fill=(110, 165, 235, 120)); d.line([(x, H - 15), (x, H - 15 - n)], fill=(110, 165, 235, 120))
d.rectangle([14, 14, W - 15, H - 15], outline=(110, 165, 235, 190)); d.rectangle([0, 0, W - 1, H - 1], outline=(20, 44, 96, 255))
l = Image.open(os.path.join(P, 'Logo.png')); w = 720; l = l.resize((w, w * l.height // l.width), Image.LANCZOS)
m.paste(l, ((W - w) // 2, (H - l.height) // 2 - 4), l); m.save(os.path.join(HERE, 'Splash.bmp'))
