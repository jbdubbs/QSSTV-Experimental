"""Training sources for the shipped model: your own photos (NR_PHOTOS) + scikit-image public-domain images, random crops, half of them with
callsign-style text banners (SSTV pictures carry text; the net must keep it). Output: train2/src/t<k>.png (320x256)."""
import glob, os, random, numpy as np
from PIL import Image, ImageOps, ImageDraw, ImageFont
import skimage.data as d
random.seed(21)
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(HERE + '/../..')
W = os.environ.get('NR_WORK', os.getcwd())   # the work directory: data/, train2/, models/, results/ (default: where you run the script)
H = os.path.expanduser('~')
# NR_PHOTOS: folders (separated by ':') with photographs you may use for training; NR_HELDOUT: names (separated by ',') of the photographs kept for testing (src/p<i>.png)
test_files = set(filter(None, os.environ.get('NR_HELDOUT', '').split(',')))
files = []
for d_ in filter(None, os.environ.get('NR_PHOTOS', '').split(':')):
    files += [f for f in glob.glob(os.path.join(os.path.expanduser(d_), '*')) if f.lower().endswith(('.jpg', '.jpeg', '.png')) and os.path.basename(f) not in test_files]
ims = []
for f in files:
    try: ims.append(('own:' + os.path.basename(f), ImageOps.exif_transpose(Image.open(f)).convert('RGB')))
    except Exception as e: print('skip', f, e)
for n in ('astronaut', 'coffee', 'chelsea', 'rocket'):
    a = getattr(d, n)()
    ims.append(('skimage:' + n, Image.fromarray(np.asarray(a)[..., :3].astype(np.uint8))))
fonts = [f for f in glob.glob('/usr/share/fonts/**/*.ttf', recursive=True) if any(k in f for k in ('DejaVuSans', 'Liberation', 'NotoSans-'))]
print(len(ims), 'sources,', len(fonts), 'fonts')
def banner(im):
    dr = ImageDraw.Draw(im)
    for _ in range(random.randint(1, 3)):
        txt = random.choice(['QSSTV DE ' , 'CQ CQ ', 'DE ', '73 ', '']) + ''.join(random.choice('ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789') for _ in range(random.randint(3, 6)))
        size = random.choice([14, 18, 24, 32, 40])
        try: fnt = ImageFont.truetype(random.choice(fonts), size)
        except Exception: fnt = ImageFont.load_default()
        x = random.randint(2, 200); y = random.randint(2, 220)
        col = tuple(random.randint(0, 255) for _ in range(3))
        if random.random() < 0.6:
            oc = tuple(255 - c for c in col); dr.text((x, y), txt, font=fnt, fill=col, stroke_width=1, stroke_fill=oc)
        else: dr.text((x, y), txt, font=fnt, fill=col)
    return im
k = 0
for name, im in ims:
    Wd, Ht = im.size
    for j in range(12):
        sc = random.uniform(0.3, 1.0)
        cw = int(min(Wd, Ht * 1.25) * sc); ch = int(cw / 1.25)
        if cw < 64 or ch < 64: continue
        x0 = random.randint(0, max(0, Wd - cw)); y0 = random.randint(0, max(0, Ht - ch))
        c = im.crop((x0, y0, x0 + cw, y0 + ch)).resize((320, 256), Image.LANCZOS)
        if random.random() < 0.5: c = ImageOps.mirror(c)
        if random.random() < 0.5: c = banner(c)
        os.makedirs(f'{W}/train2/src', exist_ok=True)
        c.save(f'{W}/train2/src/t{k:04d}.png'); k += 1
print(k, 'crops')
