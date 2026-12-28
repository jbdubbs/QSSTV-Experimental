# Analog OFDM image modes: JB31 and JB124

Work in progress on the `analog-ofdm` branch. The program receives JB31 (`src/sstv/ofdmrx.*`, started by its VIS code in `sstvRx`) and sends it
(`sstvTx::prepare()` and `sendImage()`; the audio is made from the whole picture before PTT is keyed). The Transmit tab has a Length box, `--encode` has
`--length`.

A picture is sent as the values of the coefficients of a lapped transform (MLT) on OFDM carriers: no bits, no constellation, the values are
the amplitudes of the I and Q parts of the carriers. The picture gets better the longer the transmission lasts, so the length is the
operator's choice and a receiver shows a usable picture early. Two modes on the same modem: **JB31** (320x240) and **JB124** (640x496, the picture of PD120), on 96 carriers between 300 and 2675 Hz, for SSB and
for the audio of FM radios alike. 31 s and 124 s are the default lengths; the operator can send for as long as wanted (10 to 240 s, 30 to 290 s).
A bigger picture has more to send, so JB124 takes about four times as long for as good a picture. There is no header besides the usual SSTV leader and VIS code (an extended 16 bit code) and two training symbols.

## Files

| file | what it holds |
|---|---|
| `aofdm.h` | the interface (plain C++17, no Qt; FFTW3 double) |
| `aofdm_sched.cpp` | the mode configurations and the **scheduler**: which coefficient goes on which carrier in which symbol, and with how much power |
| `aofdm_image.cpp` | picture <-> coefficients (4:2:0, lapped transform of 8x8 blocks) and the smooth (total variation) decoder |
| `aofdm_modem.cpp` | OFDM symbols, VIS header, clipping and filtering, and the receiver: leader, VIS, training, tracking, equalizer, combining, estimates |
| `aofdm_profile.h` | the power profiles (192 numbers each, one for every picture size). Made by `tools/aofdm-profile.py` |

## The receiver

`Receiver` takes 12 kHz audio in pieces of any size and gives the same result whatever the pieces are (tested down to one sample):

```
Receiver r;
r.feed(samples, n);          // from before the leader; it finds leader, VIS code and training symbols itself
r.decode();                  // as many symbols as have arrived (a symbol waits for its successor: the channel estimate needs both)
Snapshot s = r.snapshot();   // a copy: renderImage(s, rgb, smooth, iters) can run on another thread
r.finish(); r.decode();      // at the end of the audio
```

It keeps all audio it is given while it searches, so a program that listens all day should feed it only after it has heard a VIS code
(with what it has kept of the last two or three seconds). `carrierLost()` says that the pilots have been in the noise for 1.35 s.
`renderImage` with 30 iterations of the smooth decoder is good for a live view (0.1 s on a desktop), 120 for the final picture (0.3 s).

**Steps in the timing of the sound.** A sound card, or the USB layer of a virtual machine, that keeps its clock right by dropping a millisecond
every 10 to 15 s (the packet server's CM108 does: 47 samples of 48 kHz every 14.5 s, found with a 60 s JB124 picture sent over the air on
2026-12-23) ruins the symbol that holds the step: all its carriers are wrong, the pilots included, and the receiver believed them, which showed as
faint checkerboard squares in flat areas (about 80 wrong coefficients per step). The receiver keeps where the signal is against its window for every
symbol (`dtau` plus the window slip); where it is at one place for the two symbols before and at another, by more than 5 samples and 6 times the usual
unrest, for the two after, **and** either the step is a whole frame of 1 ms (12 samples at 12 kHz, or two frames) with the timing flat to 0.6 samples on
both sides, or the pilot amplitudes of a symbol next to it disagree across the band (3 times as much as around it), that symbol and
its neighbor across the step are left out (`symbolsErased()`), and the channel estimate of the symbols beside them does not use their pilots. The second
condition (the first form of it is what recognized every step of the four recordings of the air test, the amplitude form only about half of them: where in a symbol the step falls changes how much the pilots show it)
is what keeps it from firing in a fading channel, where the strongest path changes and the timing moves from one level to another without
anything being wrong with the symbols; every coefficient is sent more than once, but not all of them soon, so a symbol left out by mistake costs
real quality (an earlier version that looked only at the pilots two symbols apart lost 2 dB in the fading tests). A symbol is decoded when the two
after it have arrived (one more than before: about 90 ms).

**Jumps in time.** A linked repeater or a jitter buffer drops or repeats a whole block of audio (tens of milliseconds), which puts every symbol after it
outside its window. Where the pilots stop matching the channel of the last good symbols (two symbols together: their two combs tell a move of 5 ms from
none), the receiver looks for the signal up to 250 ms either way, and moves its window when two groups of three symbols agree on where it is
(`jumpsFound()`). The thresholds follow how steady the match usually is, so that noise and fading are not taken for jumps; no search starts on silence
or a tone. In simulation a jump of 2.5 to 200 ms usually costs nothing; jumps of about 8 to 11 ms, where the pilots look almost the same, and very weak
signals are missed more often.

**Noise of each symbol.** The training symbols give the noise once. A symbol whose pilots are far from those two symbols before and after it, by more
than 3 times that noise and 4 times what is usual on this channel (a burst, a crash, a fade on a repeater's input), is believed less in proportion.

Both are in the receiver only: the on-air format is unchanged.

## Preview

`simulateReception()` runs the transmitter and the receiver on a picture with white noise between them (12 kHz, no sound card): what the
Transmit tab shows as the Preview. It agrees with the whole audio chain to about 0.3 dB, and costs about 0.2 s per second of picture. A simulation of the
coefficients alone is not good enough: the receiver's noise depends on the picture (the peak after clipping), by 3 dB between a text card and a photo.

## What is the on-air format

Change any of these and old and new versions can no longer receive each other:

* the numbers in `aofdm_profile.h`, the configurations in `aofdm_sched.cpp` (carriers, design SNR, clip level, pilot amplitude, VIS codes)
* the scheduler, bit for bit: it uses only `+ - * / sqrt` on doubles, with ties broken by index and a fixed pseudo-random factor, and
  `aofdm_sched.cpp` is compiled with `-ffp-contract=off`. `tests/analogofdm/run.sh` checks golden checksums of the schedule
* the symbol layout (FFT 480, cyclic prefix 60 at 12 kHz, pilots on every 8th carrier, the comb shifting by 4 each symbol) and the
  training symbols (two identical chirps)
* the transform and the coefficient order

The receiver's estimator (the prior, the smooth decoder) is not part of the format: it can get better without a new mode.

## Tests

`tests/analogofdm/run.sh` builds `tests/analogofdm/build/ofdmloop` and runs about 25 checks in about a minute: carrier offset, late start,
sound card clock error, HF fading, SNR, progressive order, block structure, the FM chain with a deviation limiter, golden checksums, and
that the application itself decodes nothing from this audio.

The VIS codes are `0x1923` (JB31) and `0x1A23` (JB124). No other mode of the SSTV Handbook's table or of this program uses the high bytes 0x19 and 0x1A (families MP 0x2x, MR 0x4x,
ML 0x8x). A version of JB31 with 104 carriers (to 2875 Hz) for FM radios was tried and gained 0.1 to 0.25 dB at best through the FM chain, and
would need a receive filter wider than the program's 2.8 kHz; it was not made.
