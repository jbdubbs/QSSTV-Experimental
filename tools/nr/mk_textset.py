"""Text-heavy test pictures (never trained on: other seed): src/p6.png .. p13.png. Callsign banners, small and large type, light on dark and
dark on light, with and without outline, over flat, gradient and photo backgrounds."""
import os
import glob, random
from PIL import Image, ImageDraw, ImageFont, ImageOps
random.seed(4242)
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: src/, data/, train2/, models/, results/ (default: where you run the script)
fonts = [f for f in glob.glob('/usr/share/fonts/**/*.ttf', recursive=True) if any(k in f for k in ('DejaVuSans.', 'DejaVuSans-Bold', 'DejaVuSansMono.', 'LiberationSans-Regular', 'LiberationSans-Bold', 'LiberationMono-Regular', 'LiberationSerif-Regular'))]
print(len(fonts), 'fonts')
words = ['QSSTV DE N0CALL', 'CQ CQ CQ DE W1AW', 'RST 595 73', 'Name: Jason  QTH: Denver CO', 'Martin 1  Robot 36', 'THANKS FOR THE QSO', 'Grid DM79  Rig: IC-7300', 'TEST PICTURE 1234567890']
for k in range(8):
    kind = k % 4
    if kind == 0: bg = Image.new('RGB', (320, 256), random.choice([(0, 0, 0), (20, 30, 80), (255, 255, 255), (230, 220, 160)]))
    elif kind == 1:
        bg = Image.new('RGB', (320, 256)); d0 = ImageDraw.Draw(bg)
        a, b = (random.randint(0, 255), random.randint(0, 255), random.randint(0, 255)), (random.randint(0, 255), random.randint(0, 255), random.randint(0, 255))
        for y in range(256): d0.line([(0, y), (319, y)], fill=tuple(int(a[i] + (b[i] - a[i]) * y / 255) for i in range(3)))
    else: bg = ImageOps.fit(Image.open(f'{W}/src/p{random.randint(0, 5)}.png').convert('RGB'), (320, 256), Image.LANCZOS)
    d = ImageDraw.Draw(bg)
    y = random.randint(2, 12)
    for line in range(random.randint(4, 7)):
        size = random.choice([10, 12, 14, 16, 20, 24, 32, 44])
        fnt = ImageFont.truetype(random.choice(fonts), size)
        txt = random.choice(words)
        dark = sum(bg.getpixel((10, min(y, 250)))) < 380
        col = random.choice([(255, 255, 255), (255, 255, 0), (0, 255, 255)]) if dark else random.choice([(0, 0, 0), (180, 0, 0), (0, 0, 160)])
        x = random.randint(2, 30)
        if random.random() < 0.4: d.text((x, y), txt, font=fnt, fill=col, stroke_width=1, stroke_fill=(0, 0, 0) if sum(col) > 380 else (255, 255, 255))
        else: d.text((x, y), txt, font=fnt, fill=col)
        y += size + random.randint(3, 14)
        if y > 235: break
    bg.save(f'{W}/src/p{6 + k}.png')
print('ok')
