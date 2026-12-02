# tools/nr: how the noise reduction network is made (issue #218)

`src/nr/weights.bin` (410 KB) is the network that **Clean up noise** runs (`src/nr/nrnet.cpp`). It is a small two-level U-Net (102,675 weights) trained here, on pairs
of pictures made by this program itself, so there is no third-party model, code or training data in the program. Nothing in this directory is built into the
program; it is what you need to retrain or check the network.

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

## What the shipped network does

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
