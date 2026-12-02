"""Procedural graphics for the training set (flat colors, gradients, shapes, bars, text), the kind of picture SSTV users send besides photos:
train2/src/t0252.png .. . No third-party pictures, so no license questions. Also the simple test patterns of the repository."""
import glob, os, random, math
from PIL import Image, ImageDraw, ImageFont, ImageOps
random.seed(33)
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: data/, train2/, models/, results/ (default: where you run the script)
fonts = [f for f in glob.glob('/usr/share/fonts/**/*.ttf', recursive=True) if any(k in f for k in ('DejaVuSans', 'Liberation'))]
def rc(): return tuple(random.randint(0, 255) for _ in range(3))
def sat():  # saturated/primary-ish colors like test cards use
    return random.choice([(255,0,0),(0,255,0),(0,0,255),(255,255,0),(0,255,255),(255,0,255),(255,255,255),(0,0,0),(128,128,128),(255,128,0),(0,128,255)])
def gradient(w, h):
    a, b = rc(), rc(); im = Image.new('RGB', (w, h)); px = im.load()
    vert = random.random() < 0.5
    for y in range(h):
        for x in range(w):
            t = (y / (h - 1)) if vert else (x / (w - 1))
            px[x, y] = tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))
    return im
def make():
    w, h = 320, 256
    r = random.random()
    im = gradient(w, h) if r < 0.3 else Image.new('RGB', (w, h), rc() if r < 0.7 else sat())
    d = ImageDraw.Draw(im)
    if random.random() < 0.4:   # color bars
        n = random.randint(4, 9); y0 = random.randint(0, h // 2); hh = random.randint(40, h - y0)
        for i in range(n): d.rectangle([i * w // n, y0, (i + 1) * w // n, y0 + hh], fill=sat() if random.random() < 0.7 else rc())
    for _ in range(random.randint(2, 7)):
        x0, y0 = random.randint(0, w - 30), random.randint(0, h - 30); x1, y1 = x0 + random.randint(20, 200), y0 + random.randint(20, 150)
        c = sat() if random.random() < 0.6 else rc(); k = random.random()
        if k < 0.35: d.rectangle([x0, y0, x1, y1], fill=c, outline=sat() if random.random() < 0.5 else None, width=random.randint(1, 3))
        elif k < 0.7: d.ellipse([x0, y0, x1, y1], fill=c, outline=sat() if random.random() < 0.5 else None, width=random.randint(1, 3))
        elif k < 0.85: d.line([x0, y0, x1, y1], fill=c, width=random.randint(1, 5))
        else: d.polygon([(x0, y0), (x1, y0 + random.randint(0, 40)), (x0 + random.randint(0, 100), y1)], fill=c)
    for _ in range(random.randint(1, 4)):
        txt = random.choice(['QSSTV DE ', 'CQ CQ ', 'DE ', 'TEST ', '73 ', '']) + ''.join(random.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789') for _ in range(random.randint(3, 8)))
        fnt = ImageFont.truetype(random.choice(fonts), random.choice([12, 16, 20, 28, 36, 48, 60]))
        x, y = random.randint(0, 120), random.randint(0, 220)
        c = sat() if random.random() < 0.7 else rc()
        if random.random() < 0.5: d.text((x, y), txt, font=fnt, fill=c, stroke_width=random.randint(1, 2), stroke_fill=sat())
        else: d.text((x, y), txt, font=fnt, fill=c)
    return im
start = len(glob.glob(f'{W}/train2/src/t*.png'))
k = start
for _ in range(110):
    make().save(f'{W}/train2/src/t{k:04d}.png'); k += 1
for f in ('smptebars', 'pm5544'):
    p = f'{REPO}/src/icons/testpatterns/{f}.png'
    if os.path.exists(p):
        im = Image.open(p).convert('RGB')
        for j in range(3):
            c = ImageOps.fit(im, (320, 256), Image.LANCZOS, centering=(random.random(), random.random()))
            c.save(f'{W}/train2/src/t{k:04d}.png'); k += 1
print('start', start, 'end', k)
