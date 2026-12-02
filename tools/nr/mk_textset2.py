"""280 more text-heavy training pictures (train2/src/t0368.png ..): the callsign banners, exchanges and info lines SSTV pictures carry, in many fonts, sizes, colors,
with and without outline/shadow, over flat colors, gradients, bars and crops of the training photographs. Procedural: no third-party pictures."""
import glob, random, os
from PIL import Image, ImageDraw, ImageFont, ImageOps
random.seed(777)
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
fonts = [f for f in glob.glob('/usr/share/fonts/**/*.ttf', recursive=True) if any(k in f for k in ('DejaVuSans', 'DejaVuSerif', 'DejaVuSansMono', 'Liberation', 'NotoSans-', 'NotoSerif-', 'NotoSansMono-'))]
fonts = [f for f in fonts if not any(x in f for x in ('Khmer', 'Arabic', 'Thai', 'Lao', 'Hebrew', 'Devanagari', 'Bengali', 'Tamil', 'Telugu', 'Armenian', 'Georgian'))]
print(len(fonts), 'fonts')
calls = lambda: random.choice('KNWAV') + random.choice(['', 'A', 'B', 'C', 'D']) + str(random.randint(0, 9)) + ''.join(random.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ') for _ in range(random.randint(1, 3)))
def line():
    c = random.random()
    if c < 0.25: return f'{random.choice(["QSSTV DE ", "CQ CQ DE ", "DE ", "", "73 DE "])}{calls()}'
    if c < 0.45: return random.choice([f'RST {random.randint(3,5)}{random.randint(5,9)}{random.randint(5,9)}', 'RST 595 73', 'Thanks for the QSO', 'Good DX es 73', 'QSL via LoTW'])
    if c < 0.7: return random.choice(['Name: ', 'QTH: ', 'Rig: ', 'Ant: ', 'Pwr: ', 'Grid: ']) + random.choice(['Jason', 'Denver CO', 'IC-7300', 'dipole', '100 W', 'DM79', 'Seattle WA', 'FT-991A', 'EN34'])
    if c < 0.85: return random.choice(['Martin 1', 'Scottie 2', 'Robot 36', 'PD120', 'Martin 2', 'PD50', 'Robot 24', 'Scottie 1'])
    return ''.join(random.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ') for _ in range(random.randint(6, 22))).strip() or 'TEST'
def rc(): return tuple(random.randint(0, 255) for _ in range(3))
def contrast(bg_lum): 
    pal = [(255, 255, 255), (255, 255, 0), (0, 255, 255), (255, 160, 0), (0, 255, 0)] if bg_lum < 128 else [(0, 0, 0), (170, 0, 0), (0, 0, 150), (0, 100, 0), (90, 0, 90)]
    return random.choice(pal)
photos = sorted(glob.glob(f'{W}/train2/src/t0[0-2][0-9][0-9].png'))
start = len(glob.glob(f'{W}/train2/src/t*.png'))
k = start
for n in range(280):
    kind = random.random()
    if kind < 0.3: bg = Image.new('RGB', (320, 256), rc())
    elif kind < 0.5:
        a, b = rc(), rc(); bg = Image.new('RGB', (320, 256)); d0 = ImageDraw.Draw(bg)
        for y in range(256): d0.line([(0, y), (319, y)], fill=tuple(int(a[i] + (b[i] - a[i]) * y / 255) for i in range(3)))
    elif kind < 0.65:
        bg = Image.new('RGB', (320, 256), rc()); d0 = ImageDraw.Draw(bg); m = random.randint(4, 8)
        for i in range(m): d0.rectangle([i * 320 // m, random.randint(0, 100), (i + 1) * 320 // m, 256], fill=rc())
    else: bg = Image.open(random.choice(photos)).convert('RGB')
    d = ImageDraw.Draw(bg)
    y = random.randint(0, 16)
    for _ in range(random.randint(3, 8)):
        size = random.choice([9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 40, 48])
        fnt = ImageFont.truetype(random.choice(fonts), size)
        x = random.randint(1, 40)
        lum = sum(bg.getpixel((min(x + 5, 319), min(y + size // 2, 255)))) / 3
        col = contrast(lum)
        r = random.random()
        if r < 0.35: d.text((x, y), line(), font=fnt, fill=col, stroke_width=1, stroke_fill=(0, 0, 0) if sum(col) > 380 else (255, 255, 255))
        elif r < 0.5: d.text((x + 1, y + 1), line(), font=fnt, fill=(0, 0, 0)); d.text((x, y), '', font=fnt, fill=col)
        else: d.text((x, y), line(), font=fnt, fill=col)
        y += size + random.randint(2, 16)
        if y > 240: break
    bg.save(f'{W}/train2/src/t{k:04d}.png'); k += 1
print('start', start, 'end', k)
