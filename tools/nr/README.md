# tools/nr: how the noise reduction network is made (issue #218)

The noise reduction of the program (**Denoise**, `src/nr/nrpost.cpp`) is a chain of four steps, see [The shipped chain](#the-shipped-chain) below:
`src/nr/weights.bin` (a small two-level U-Net, 102,819 weights, 411 KB, `src/nr/nrnet.cpp`) removes the noise, a bilateral filter smooths the blotches it
leaves, a strict edge gate finds real edges and text, and `src/nr/corr.bin` (the same small U-Net) sharpens only there. The first network was trained to
reproduce the cleaned pictures of the pretrained **SCUNet** model (<https://github.com/cszn/SCUNet>, Kai Zhang et al., Apache 2.0; SCUNet itself is not in the
program, see `THIRD_PARTY_LICENSES.md`); the correction network only on pairs of pictures made by this program itself. Nothing in this directory is built
into the program; it is what you need to retrain or check the networks. The first network also takes the receiver's confidence map and deep fades are filled
after the chain, see [The confidence map](#the-confidence-map). The sections after the chain describe the first version (10.2), whose scripts are still the basis.

## What it learns

The input is a received analog SSTV picture (RGB) and one more plane holding the noise level of the picture; the output is the picture minus the noise.
The noise level is the median of the differences between neighboring lines (`dn.py sigma_est`, `src/nr/nrnet.cpp noiseLevel()`): the noise of a received picture
is correlated along a line but independent from line to line, so it shows in those differences and the picture does not. The net uses it to decide how much to smooth,
and has been trained on clean pictures too, so a good picture comes out as it went in.

## The pairs

For every training picture (your own photographs, scikit-image's public-domain test images, generated graphics and the SMPTE bars and 280 text-heavy pictures, cut into 320 x 256 crops,
half of the photographs with a callsign-style text banner) the program is the channel:

1. `qsstv --encode picture.png --mode M2 --wav-out c.wav` sends it (a random one of M2, S2, R36, R72, PD50, BW12, R24, M1, S1, BW8, PD120),
2. `tests/slant/sweep/impair.py` (band-limited noise at 0 to 35 dB SNR), plus `qrn.py` (impulsive static, bursts of it) or fading make it a weak signal,
3. `qsstv --batch --min-complete 0` receives the clean and the noisy recording: the pair is the two pictures, so what the network has to undo is exactly what our
   receiver does to a weak signal, not what a camera does.

## Reproduce

Scripts are run from a work directory (`NR_WORK`, default the current one) that gets `src/ data/ train2/ models/ results/`. Use a **copy** of the program for the generators
(`NR_QSSTV`): rebuilding the program while they run makes them fail. Set `OMP_NUM_THREADS=1`; each channel simulation peaks at about 1 GB, so keep the number of workers modest.

```
export NR_WORK=~/nr-work; mkdir -p $NR_WORK; cd $NR_WORK
python3 -m venv venv && venv/bin/pip install numpy scipy pillow opencv-python-headless scikit-image torch   # the CPU build of torch is enough
T=<repo>/tools/nr; cp <repo>/build-cmake/qsstv-experimental ./qsstv-gen; export NR_QSSTV=$PWD/qsstv-gen OMP_NUM_THREADS=1
# test pictures (never trained on), 320 x 256 PNGs: src/p0.png .. p5.png photographs of yours, then p6 .. p13 = text pictures:
venv/bin/python $T/mk_textset.py
venv/bin/python $T/gen.py --jobs 6                                   # the test set data/<mode>/p<i>_<condition>.png (+ _clean.png)
venv/bin/python $T/gen.py --pics 6,7,8,9,10,11,12,13 --snrs snr5,snr10,snr18,snr35,qrnA --jobs 6
# training pictures: crops of your photographs (NR_PHOTOS, folders separated by ':'; NR_HELDOUT names the test photographs),
# generated graphics, 280 text-heavy pictures, and their pairs through the program
NR_PHOTOS=~/Pictures/mine venv/bin/python $T/mk_train_src2.py && venv/bin/python $T/mk_graphics.py && venv/bin/python $T/mk_textset2.py
venv/bin/python $T/gen_train2.py 6
# the sharp targets: the transmitted picture lined up with each decode (per-mode sub-pixel offset)
venv/bin/python $T/calib_shift.py && venv/bin/python $T/make_targets.py
venv/bin/python $T/train_tiny3.py --steps 24000 --threads 14 --target src --width 16,32,48 --grad 1 --edge 4 --pickedge 0.5 --out models/tiny3f1_16_32_48.pt   # about 35 minutes, 3 GB of RAM
venv/bin/python $T/bench_edge.py --methods none,tiny3f1_16_32_48 --ref src --out results/text.csv && venv/bin/python $T/summ_edge.py results/text.csv
venv/bin/python $T/export_weights.py models/tiny3f1_16_32_48.pt <repo>/src/nr/weights.bin --golden data/R36/p3_snr8.png <repo>/tests/nr/golden/g120x96
venv/bin/python $T/export_weights.py models/tiny3f1_16_32_48.pt /dev/null --golden data/M2/p4_qrnB.png <repo>/tests/nr/golden/g117x93 --crop 117 93
```

Then rebuild the program and run `tests/nr/build.sh` (the C++ network equals PyTorch on the golden files), `tests/nr/run.sh` (the command line improves noisy pictures,
leaves good ones alone) and `tests/nr/gui.sh` (the real window).

## Why the target is the transmitted picture

The first version learned to reproduce the *clean decode* of a picture, which is already blurred by the receiver (a clean decode keeps 72 to 94 % of the edge sharpness of what was sent),
so it could never be sharper than that. The pairs now carry the transmitted picture, resampled to the mode's size and lined up with the decode (each mode has a small constant offset
of up to 0.45 pixel along the line, found by `calib_shift.py`), as the target, and the loss counts edges more (`--edge`: weight 1 + 4 x gradient of the target; `--grad`: L1 on the
gradients; `--pickedge`: half of the training patches are the most edgy of four). A wider network (24, 48, 72 channels) gained only 0.1 dB and was not worth twice the time.
Plain sharpening (unsharp mask) of a clean decode raises the gradients but lowers the PSNR against the transmitted picture: what the receiver loses is mostly timing jitter, chroma and bandwidth, not simple blur.

## What the 10.2 network did

Text pictures (8 pictures with callsign banners and exchange lines in eight modes, 5 noise conditions), scored against the transmitted picture:

| | PSNR | PSNR on edges (text, outlines) | edges kept (gradient of the result / of the transmitted picture, on the edge pixels) |
|---|---|---|---|
| unfiltered | 19.5 | 17.9 | (noise inflates it) |
| first version (clean decode as target) | 21.2 | 18.6 | 0.71 |
| shipped | 21.8 | 19.2 | 0.79 (at 10 dB SNR: 0.77, was 0.66) |

Photographs (6 pictures, 11 modes, 12 conditions): mean PSNR gain over the unfiltered picture against the clean decode, by mode:

| M2 | S2 | R36 | R72 | PD50 | BW12 | R24 | M1 | S1 | BW8 | PD120 |
|---|---|---|---|---|---|---|---|---|---|---|
| 6.0 | 5.8 | 8.0 | 9.3 | 7.7 | 5.2 | 8.9 | 7.8 | 7.0 | 4.8 | 8.9 |

(9 to 11 dB at 0 to 5 dB SNR; the black-and-white modes score lower against the clean decode because the network deliberately sharpens beyond it; against the transmitted picture every mode is
better than with the first version.) It takes 0.2 s for a 320 x 256 picture on one core, 1.2 s for 800 x 616 (0.4 s on four cores).
For comparison on the same pictures a 5x5 median gains 3.7 to 6.0, non-local means after a median 4.2 to 7.4, BM3D 5.0 (12 s), the pretrained SCUNet 6.6 to 10 (7 s, 68 MB, and blurrier on text).
It does not repair lines that static destroyed completely (they stay as streaks), and the weak-signal noise of a real band is rougher than the simulated one:
a very noisy real picture comes out much cleaner and its text sharper, not clean.

`bench_edge.py` and `summ_edge.py` score edges (text) and how much of their sharpness is kept; `dn.py` is the noise estimate and the classical filters the network was compared with (median, NLM, BM3D, TV), `tiny.py` the architecture, `ai.py` the pretrained
networks (DRUNet, SCUNet; need `deepinv`), `bench.py` and `summ.py` the benchmark. The weight file format is described at the top of `export_weights.py` and `src/nr/nrnet.h`.

## The shipped chain

The 10.2 network was trained against clean pictures; by PSNR it was close to SCUNet, but side by side SCUNet looked clearly better on every picture, mostly
because small networks leave a blotchy (splotchy) texture in flat areas. Trying to fix that inside one small network failed (wider, deeper, longer training,
kernel prediction, a flat-area loss: all stopped at the same quality), so the chain does it in steps:

    a = first network on the received picture x, clipped to 0..1         weights.bin, trained with SCUNet's outputs as targets
    b = bilateral filter of a (OpenCV, d = -1, sigma color 0.10, sigma space 6)
    g = strict edge gate of b (gate2.py)                                  gradient 3x / 6x the picture's own noise floor, coherent orientation,
                                                                          connected to a strong edge, pieces >= 20 px, widened 2 px
    c = correction network on b                                           corr.bin, trained against the transmitted picture, only inside the gate
    out = b + g * (c - b)                                                 flat areas exactly as the bilateral left them, edges and text sharper

Both networks get the noise level of x. `pipeline.py` is the Python reference; `src/nr/nrpost.cpp` equals it (tests/nr: mean error 2e-7).
The gate matters: a first version opened wherever the luma gradient was above a fixed 0.01, which on a noisy picture is 80 to 97 % of it, so the correction
learned to denoise as well and the result looked worse. With the strict gate the correction opens on 14 to 27 % of a noisy picture (the edges) and flat areas
are untouched.

Blotches (the leftover error of blob size, 3 to 25 px, where the clean decode is flat, RMS x 1000; 240 simulated pictures, 5 and 10 dB SNR) and edge sharpness
(gradient on edges / that of the clean decode):

| | blotches luma / chroma | sharpness | sharpness on text |
|---|---|---|---|
| 10.2 network | 5.9 / 7.2 | 0.88 | 0.88 |
| first network alone | 8.7 / 6.2 | 0.86 | 0.83 |
| first network + bilateral | 4.2 / 3.2 | 0.78 | 0.77 |
| **the chain (+ edge correction)** | **4.2 / 3.2** | **0.86** | **0.88** |
| SCUNet | 3.4 / 1.6 | 0.88 | 0.89 |

On real off-air pictures the chain is much cleaner than the 10.2 network (judged side by side); SCUNet is still cleaner on the heaviest noise and invents texture there.
At 35 dB SNR the chain is +0.4 dB closer to the transmitted picture (worst -0.2), but up to several dB further from the receiver's own blurred decode, because it sharpens.
It takes 0.45 s for 320 x 256 on one core (0.14 s on four), 0.9 s for 800 x 616 on four.

### Reproduce the chain

In the work directory of [Reproduce](#reproduce) above, after `gen_train2.py` and `make_targets.py`:

```
# SCUNet targets for a sample of the training pairs (and, optionally, real off-air decodes *-qsstv.png in NR_REAL; NR_REAL_HELDOUT=name1,name2 keeps some out)
OMP_NUM_THREADS=1 venv/bin/python $T/distill_targets.py                         # ~1400 pictures, 3 workers, about 30 minutes; ~850 MB per worker
venv/bin/python $T/train_distill.py --out models/dist_A_16_32_48.pt --width 16,32,48 --steps 20000 --threads 6     # about 35 minutes
OMP_NUM_THREADS=1 venv/bin/python $T/corr_prep.py                               # bilateral(first network) of ~2600 training pictures -> corr/
venv/bin/python $T/train_corr2.py --out models/corr2_A.pt --steps 15000          # about 25 minutes
venv/bin/python $T/export_weights.py models/dist_A_16_32_48.pt <repo>/src/nr/weights.bin
venv/bin/python $T/export_weights.py models/corr2_A.pt <repo>/src/nr/corr.bin
venv/bin/python $T/export_golden.py models/dist_A_16_32_48.pt models/corr2_A.pt data/R36/p3_snr8.png <repo>/tests/nr/golden/g120x96
venv/bin/python $T/export_golden.py models/dist_A_16_32_48.pt models/corr2_A.pt data/M2/p4_qrnB.png <repo>/tests/nr/golden/g117x93 --crop 117 93
```

`distill_targets.py` needs `ai.py` (deepinv downloads the SCUNet weights `scunet_color_real_psnr` into `models/torch`).

## The confidence map

While it receives, the program measures how much each sample of the signal can be trusted (`src/dsp/cnrmeter.cpp`: the carrier-to-noise ratio, power in
the picture filter's band against the noise measured at the same time in 500-1000 and 2400-2700 Hz, 0..20 dB -> 0..255, and 0 where the noise blanker
replaced the audio) and saves it per pixel with every received picture as `<dir>/.confidence/<name>.png` (`--batch/--listen --confidence` on the command line).
The first network has it as a fifth input plane (weight file version 2, `tiny.Tiny(conf_in=True)`); a picture without a map gets all 1 (trusted).
After the chain, `postfill.py` (`nr::fillFades`, `nr::flatClean`, `nr::neutralFix` in `src/nr/nrpost.cpp`) does three things:

* **fill**: rows the receiver trusted much less than the rows around them are filled from the cleaned rows above and below. Two weights, the larger counts:
  deep fades (the confidence over 31 x 3 px under 0.35, all filled under 0.12) and thin lines (the confidence along the row against the median of the
  same column 2-16 rows above and below, ratio 0.75 -> 0.45). A thin line is filled only where the cleaned picture shows one (the row differs from the
  rows 1 or 2 above and below while those agree), and not near the upright strokes of letters (density of |Sobel x| > 0.20 over 15 x 9), whose tops
  and bottoms look like lines. This removes the dashed lines of Robot 36 pictures that the first version (deep fades only) left.
* **flat_clean**: where the receiver had little confidence and the picture is flat (luma std over 7 x 7 under 0.07), a bilateral filter with a wide
  color tolerance (0.25, space 8) takes away the specks.
* **neutral**: the first network can tint a white background a faint pink (green 3 levels low). Where the received picture's 61 x 61 average and the
  result's are nearly neutral and the result is bright, the result's average chroma is moved to the received picture's and weak chroma fades out.
  This one runs with or without a map.

Prototyped as `audio/postfill2.py` in the training folder (version 4: line fill with text protection, then the flat clean-up, then the neutral fix);
the snapping of the fill to one side at letter edges was left out. `tools/nr/export_post_golden.py` writes the golden files the C++ is checked against
(`tests/nr/golden/p160x128`: a crop of a real faded Martin 2 picture with text, a white background and faded rows):

```
venv/bin/python $T/export_post_golden.py models/dist_A5m.pt models/corr2_A.pt <picture>.png <its .confidence map>.png <repo>/tests/nr/golden/p160x128 --crop 40 0 160 128
```

What it took (Dec 2026, simulated test photos, 24 per condition, PSNR against the clean decode, gain over the chain without the map):
irregular fading `fadeB` +1.16 dB (of which the fill +0.84), slow deep fading +0.45, heavy crackle +0.54, 3 dB noise +0.44, 8 dB noise -0.04. Two findings:

* Trained with SCUNet's outputs as targets only, the map gained under 0.3 dB and did not show: SCUNet does not know where the signal faded, so a network
  that imitates it has no use for the map. `train_distill5.py --cleanmix` takes the clean decode as the target where the confidence is low (below 0.2,
  blended up to 0.8) and SCUNet's output elsewhere; that is the shipped network.
* A band of 10 or more rows of pure noise (a deep fade) survives any network of this size. Filling it before the networks (from noisy neighbors) made
  rainbow stripes; filling it after them, from cleaned rows, is what makes the bands go away. A retrained correction network was worse than the old one,
  so `corr.bin` is unchanged.

Training data: the pictures of the first distillation decoded again by the current receiver with maps, plus irregular fading (`fade.py`: Rician/Rayleigh,
fade rates 0.04-0.3 Hz, like 20 m) and heavy crackle, 1830 pictures (`gen_conf.py`), and real off-air pictures decoded with `--confidence`.

```
NR_QSSTV=<a copy of the program> OMP_NUM_THREADS=1 venv/bin/python $T/gen_conf.py 4          # distill5/*_X.png + _C.png, about 70 minutes
NR_REALCONF=<folder of recordings decoded with --batch --confidence> NR_REAL_HELDOUT=<recordings kept out> OMP_NUM_THREADS=1 venv/bin/python $T/teacher5.py   # ~45 minutes
venv/bin/python $T/train_distill5.py --out models/dist_A5.pt --init models/dist_A_16_32_48.pt                                  # about 35 minutes
venv/bin/python $T/train_distill5.py --out models/dist_A5m.pt --init models/dist_A5.pt --cleanmix --steps 15000 --lr 1e-3     # about 25 minutes
venv/bin/python $T/export_weights.py models/dist_A5m.pt <repo>/src/nr/weights.bin
venv/bin/python $T/export_golden.py models/dist_A5m.pt models/corr2_A.pt <crop of a faded picture>.png <repo>/tests/nr/golden/g120x96 --conf <its map>.png
venv/bin/python $T/export_golden.py models/dist_A5m.pt models/corr2_A.pt <another>.png <repo>/tests/nr/golden/g117x93 --conf <its map>.png --crop 117 93
```

The golden crops are 120 x 96 of a Martin 2 picture with fading 0.06 Hz (rows 148-243, columns 200-319) and 117 x 93 of a B/W 12 picture with slow deep
fading, both with rows that the fill changes. `fade.py` writes 16-bit audio: give it a signal with headroom (a fade raises the level up to about 3x).
