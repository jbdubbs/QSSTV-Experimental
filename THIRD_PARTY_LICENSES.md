# Attribution and third-party licenses

QSSTV-Experimental is a fork of **QSSTV 9.5.11** by Johan Maes, ON4QZ (copyright 2000-2019,
<https://www.qsl.net/o/on4qz>) and, like QSSTV, is released under the **GNU General Public License v3**
(see `COPYING` and `LICENSE`). Changes made in this fork are Copyright 2026 Jason Weisberger (NT0Y) and
contributors, under the same license.

Credits of the original QSSTV (<https://www.qsl.net/o/on4qz/qsstv/faq.html#Credits>): Johan Maes thanks VK4AES (Erik) for his
program EasyPal, used extensively during testing (BSR and Hybrid mode are compatible with EasyPal, all credits to Erik). He also thanks David (KI6ZHD), Guido (ON4BAG), Franco (IW2DHW),
Richard (KF5OIM), Gilles (VE2GQF), Murry (VE9MB), Claude (F5BAI), Al (W2ADS), David (F4BPP) for the installation tutorials,
all users of QSSTV, everyone who put the latest versions in the different distributions, and everyone who suggested features.
QSSTV-Experimental is built on their work.

This file lists everything in the source tree, and everything shipped in binary releases, that comes from
somebody else. Original copyright notices inside the source files are kept and take precedence.

## Code in the source tree

| Component | Where | Author / origin | License |
|---|---|---|---|
| QSSTV 9.5.11 (all code not listed elsewhere) | `src/` | Johan Maes, ON4QZ, and QSSTV contributors (Jörg Wunsch DL8DTL, Daniele Forsi, hspil, Ruxton, AsciiWolf, Barry de Graaff, Greg Tangey, Sam Saccone) | GPL v3 |
| HAMDRM receiver (RXAMADRM) | `src/drmrx/` | M. Bos, PA0MBO | GPL (see the headers) |
| Viterbi decoder, `msd*`, `ofdm` helpers | `src/drmrx/` | Torsten Schorr, Univ. of Kaiserslautern (from *diorama*, with A. Dittrich) | GPL v2 or later |
| `crc8_c.cpp` | `src/drmrx/` | from diorama-1.1.1, A. Dittrich and T. Schorr | GPL v2 or later |
| DRM transmitter (from the Dream DRM software) | `src/drmtx/common/` | Volker Fischer, Andrew Murphy, Andrea Russo and others, copyright 2001-2007 | GPL v2 or later |
| `rfft`/`cfft` | `src/drmrx/newfft.cpp` | Douglas Scott, MiXViews, Regents of the University of California, 1993-94 | permissive notice, reproduced below |
| Reed-Solomon codec | `src/utils/rs.cpp`, `rs.h` | Phil Karn, KA9Q, 1999 (based on Morelos-Zaragoza and Thirumoorthy) | GPL |
| Maia XML-RPC | `src/xmlrpc/` | Frerich Raabe (2003), Sebastian Wiedenroth (2007) | BSD 2-clause (in the headers) |
| `QFtp`, `QUrlInfo` | `src/utils/qftp.*`, `qurlinfo.*` | Digia / The Qt Company, from Qt 4 | LGPL v2.1 / GPL v3 |
| Papirus icon theme | `src/icons/papirus/` | Papirus Development Team | GPL v3 (`src/icons/papirus/LICENSE`) |
| Noise reduction, first network weights | `src/nr/weights.bin` | trained for this project (`tools/nr/`) on pictures made by this program's own transmitter and receiver from the author's own photographs, public-domain test images and generated graphics, and on pictures received off the air, with the outputs of the pretrained **SCUNet** model (next row) as the training targets (the clean picture where the receiver did not trust the signal) | GPL v3, like the rest of the program; SCUNet's Apache 2.0 notice is kept (below) |
| SCUNet (Swin-Conv-UNet) pretrained blind denoising model `scunet_color_real_psnr` | not shipped: its cleaned pictures taught the first noise reduction network (`tools/nr/distill_targets.py`) | Kai Zhang et al., "Practical Blind Image Denoising via Swin-Conv-UNet and Data Synthesis", <https://github.com/cszn/SCUNet>; copyright 2022 Kai Zhang | Apache 2.0 (`src/nr/SCUNET_LICENSE`, reproduced below) |
| SCUNet module (High Quality noise reduction, optional download) | not shipped in the program: downloaded by the person from the release of the QSSTV-Experimental-SCUNet repository (`tools/scunet/` is its source): `scunet_color_real_psnr` exported to ONNX, a helper program and ONNX Runtime 1.22 | SCUNet: Kai Zhang et al., Apache 2.0 (the notice goes with the module); ONNX Runtime: Microsoft, MIT (notice goes with the module); the helper: GPL v3 |
| Noise reduction, edge correction network weights | `src/nr/corr.bin` | trained for this project (`tools/nr/train_corr2.py`) on this program's own pictures only | GPL v3, like the rest of the program |
| Test patterns | `src/icons/testpatterns/` | see `CREDITS.md` there; PM5544 is CC BY 2.5 (ebnz), SMPTE bars public domain (Denelson83) | as listed |
| Template editor icons | `src/editor/icons/` | written for this project (simple outline shapes) | GPL v3, like the rest of the program |
| Montserrat Bold (test fixture only, not shipped in binaries) | `tests/template/fixtures/Montserrat-Bold.otf` | Julieta Ulanovsky and the Montserrat Project Authors | SIL Open Font License 1.1 (`tests/template/fixtures/Montserrat-OFL.txt`) |

### Ideas and compatibility

- The JB60 chroma work includes a Wiener deconvolution stage whose idea was cross-checked against
  [Robot36](https://github.com/xdsopl/robot36) by Ahmet Inan (xdsopl), 0BSD. QSSTV-Experimental's code is its
  own implementation.
- Transmit tone levels and the end-of-image footer are chosen to match the behaviour of MMSSTV
  (Makoto Mori, JE3HHT) so the two programs interoperate. No MMSSTV code is included.
- Sample-rate calibration uses WWV time ticks and NTP; the tick-waterfall display follows the idea used in MMSSTV.

### Online services

- The optional city and state lookup (`%g`; Configuration > GPS; off unless the user turns it on) sends the station
  position to the Nominatim reverse-geocoding service of OpenStreetMap, <https://nominatim.openstreetmap.org/>, with a
  User-Agent that names the program, one request at a time and no repeat request for a position within about a
  kilometre. The place names are data &copy; OpenStreetMap contributors under the Open Database License (ODbL),
  <https://www.openstreetmap.org/copyright>.

## Libraries used at build time or shipped in binary releases

Linux AppImage and Windows zip builds bundle these libraries unmodified. Each is under its own license; the
license texts ship with the library (Windows: next to the DLLs; AppImage: inside the image under
`usr/share/doc` where the distribution provides them) and are available at the project URLs below.

| Library | License | Source |
|---|---|---|
| Qt 6 (Core, Widgets, Network, Xml, SerialPort, Multimedia, Svg, Qt Image Formats; Positioning on Android) | LGPL v3 | <https://www.qt.io/> |
| Hamlib | LGPL v2.1 | <https://hamlib.github.io/> (Windows build vendored from commit in `third_party/hamlib-win64/VENDORED_COMMIT.txt`) |
| FFTW 3 | GPL v2 or later | <https://www.fftw.org/> |
| OpenJPEG | BSD 2-clause | <https://www.openjpeg.org/> |
| libsndfile, libogg, libvorbis, libFLAC | LGPL v2.1 / BSD | <https://libsndfile.github.io/libsndfile/>, <https://xiph.org/> |
| Qwt | Qwt License (LGPL with exceptions) | <https://qwt.sourceforge.io/> |
| KImageFormats (WebP/AVIF/HEIC plugins), Extra CMake Modules | LGPL v2.1+ / BSD | <https://invent.kde.org/frameworks/kimageformats> |
| libheif, libde265 | LGPL v3 | <https://github.com/strukturag/libheif>, <https://github.com/strukturag/libde265> |
| libavif, libaom | BSD 2-clause | <https://github.com/AOMediaCodec/libavif>, <https://aomedia.googlesource.com/aom/> |
| libwebp | BSD 3-clause | <https://chromium.googlesource.com/webm/libwebp> |
| Oboe (Android build only: the audio streams) | Apache 2.0 | <https://github.com/google/oboe> |
| usb-serial-for-android (Android build only: USB serial adapters for CAT and PTT; `packaging/android/libs/usb-serial-for-android-3.9.0.aar`, from JitPack, unmodified) | MIT | <https://github.com/mik3y/usb-serial-for-android> |
| FFmpeg libraries (Android build only: libavcodec, libavformat, libavutil, libswresample, libswscale, the sound and video back end of Qt Multimedia, built by The Qt Company) | LGPL v2.1 or later | <https://ffmpeg.org/> |
| AndroidX libraries (Android build only: used by Qt's Android activity and the file provider) | Apache 2.0 | <https://developer.android.com/jetpack/androidx> |

For the LGPL libraries, binary releases use dynamic linking, so you may replace them with your own build.
On Android and in the Windows build, Hamlib and the other native libraries are linked into the program itself; the source of the whole program is under
the GPL and `tools/build-android-deps.sh` (Android) and `tools/build-hamlib-win64.sh` (Windows) build them, so a modified library can be put in by rebuilding.
Corresponding source for the bundled versions is available from the URLs above; contact the maintainer if you
cannot obtain it.

## Notices reproduced from the source

### `src/drmrx/newfft.cpp` (MiXViews)

> Copyright (c) 1993, 1994 Regents of the University of California. Author: Douglas Scott.
> Permission to use, copy and modify this software and its documentation for research and/or educational
> purposes and without fee is hereby granted, provided that the above copyright notice appear in all copies and
> that both that copyright notice and this permission notice appear in supporting documentation. The author
> reserves the right to distribute this software and its documentation. The University of California and the
> author make no representations about the suitability of this software for any purpose, and in no event shall
> University of California be liable for any damage, loss of data, or profits resulting from its use. It is
> provided "as is" without express or implied warranty.

### Test patterns

PM5544: "Philips PM5544.svg" by ebnz, Wikimedia Commons, CC BY 2.5 (<https://creativecommons.org/licenses/by/2.5/>).
SMPTE color bars: "SMPTE Color Bars.svg" by Denelson83, Wikimedia Commons, public domain.

### SCUNet (Apache License 2.0)

The first noise reduction network (`src/nr/weights.bin`) was trained to reproduce the outputs of the pretrained SCUNet model by Kai Zhang
and co-authors (<https://github.com/cszn/SCUNet>). No SCUNet code or weights are included; its license follows, as published in that repository.

```
                                 Apache License
                           Version 2.0, January 2004
                        http://www.apache.org/licenses/

   TERMS AND CONDITIONS FOR USE, REPRODUCTION, AND DISTRIBUTION

   1. Definitions.

      "License" shall mean the terms and conditions for use, reproduction,
      and distribution as defined by Sections 1 through 9 of this document.

      "Licensor" shall mean the copyright owner or entity authorized by
      the copyright owner that is granting the License.

      "Legal Entity" shall mean the union of the acting entity and all
      other entities that control, are controlled by, or are under common
      control with that entity. For the purposes of this definition,
      "control" means (i) the power, direct or indirect, to cause the
      direction or management of such entity, whether by contract or
      otherwise, or (ii) ownership of fifty percent (50%) or more of the
      outstanding shares, or (iii) beneficial ownership of such entity.

      "You" (or "Your") shall mean an individual or Legal Entity
      exercising permissions granted by this License.

      "Source" form shall mean the preferred form for making modifications,
      including but not limited to software source code, documentation
      source, and configuration files.

      "Object" form shall mean any form resulting from mechanical
      transformation or translation of a Source form, including but
      not limited to compiled object code, generated documentation,
      and conversions to other media types.

      "Work" shall mean the work of authorship, whether in Source or
      Object form, made available under the License, as indicated by a
      copyright notice that is included in or attached to the work
      (an example is provided in the Appendix below).

      "Derivative Works" shall mean any work, whether in Source or Object
      form, that is based on (or derived from) the Work and for which the
      editorial revisions, annotations, elaborations, or other modifications
      represent, as a whole, an original work of authorship. For the purposes
      of this License, Derivative Works shall not include works that remain
      separable from, or merely link (or bind by name) to the interfaces of,
      the Work and Derivative Works thereof.

      "Contribution" shall mean any work of authorship, including
      the original version of the Work and any modifications or additions
      to that Work or Derivative Works thereof, that is intentionally
      submitted to Licensor for inclusion in the Work by the copyright owner
      or by an individual or Legal Entity authorized to submit on behalf of
      the copyright owner. For the purposes of this definition, "submitted"
      means any form of electronic, verbal, or written communication sent
      to the Licensor or its representatives, including but not limited to
      communication on electronic mailing lists, source code control systems,
      and issue tracking systems that are managed by, or on behalf of, the
      Licensor for the purpose of discussing and improving the Work, but
      excluding communication that is conspicuously marked or otherwise
      designated in writing by the copyright owner as "Not a Contribution."

      "Contributor" shall mean Licensor and any individual or Legal Entity
      on behalf of whom a Contribution has been received by Licensor and
      subsequently incorporated within the Work.

   2. Grant of Copyright License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      copyright license to reproduce, prepare Derivative Works of,
      publicly display, publicly perform, sublicense, and distribute the
      Work and such Derivative Works in Source or Object form.

   3. Grant of Patent License. Subject to the terms and conditions of
      this License, each Contributor hereby grants to You a perpetual,
      worldwide, non-exclusive, no-charge, royalty-free, irrevocable
      (except as stated in this section) patent license to make, have made,
      use, offer to sell, sell, import, and otherwise transfer the Work,
      where such license applies only to those patent claims licensable
      by such Contributor that are necessarily infringed by their
      Contribution(s) alone or by combination of their Contribution(s)
      with the Work to which such Contribution(s) was submitted. If You
      institute patent litigation against any entity (including a
      cross-claim or counterclaim in a lawsuit) alleging that the Work
      or a Contribution incorporated within the Work constitutes direct
      or contributory patent infringement, then any patent licenses
      granted to You under this License for that Work shall terminate
      as of the date such litigation is filed.

   4. Redistribution. You may reproduce and distribute copies of the
      Work or Derivative Works thereof in any medium, with or without
      modifications, and in Source or Object form, provided that You
      meet the following conditions:

      (a) You must give any other recipients of the Work or
          Derivative Works a copy of this License; and

      (b) You must cause any modified files to carry prominent notices
          stating that You changed the files; and

      (c) You must retain, in the Source form of any Derivative Works
          that You distribute, all copyright, patent, trademark, and
          attribution notices from the Source form of the Work,
          excluding those notices that do not pertain to any part of
          the Derivative Works; and

      (d) If the Work includes a "NOTICE" text file as part of its
          distribution, then any Derivative Works that You distribute must
          include a readable copy of the attribution notices contained
          within such NOTICE file, excluding those notices that do not
          pertain to any part of the Derivative Works, in at least one
          of the following places: within a NOTICE text file distributed
          as part of the Derivative Works; within the Source form or
          documentation, if provided along with the Derivative Works; or,
          within a display generated by the Derivative Works, if and
          wherever such third-party notices normally appear. The contents
          of the NOTICE file are for informational purposes only and
          do not modify the License. You may add Your own attribution
          notices within Derivative Works that You distribute, alongside
          or as an addendum to the NOTICE text from the Work, provided
          that such additional attribution notices cannot be construed
          as modifying the License.

      You may add Your own copyright statement to Your modifications and
      may provide additional or different license terms and conditions
      for use, reproduction, or distribution of Your modifications, or
      for any such Derivative Works as a whole, provided Your use,
      reproduction, and distribution of the Work otherwise complies with
      the conditions stated in this License.

   5. Submission of Contributions. Unless You explicitly state otherwise,
      any Contribution intentionally submitted for inclusion in the Work
      by You to the Licensor shall be under the terms and conditions of
      this License, without any additional terms or conditions.
      Notwithstanding the above, nothing herein shall supersede or modify
      the terms of any separate license agreement you may have executed
      with Licensor regarding such Contributions.

   6. Trademarks. This License does not grant permission to use the trade
      names, trademarks, service marks, or product names of the Licensor,
      except as required for reasonable and customary use in describing the
      origin of the Work and reproducing the content of the NOTICE file.

   7. Disclaimer of Warranty. Unless required by applicable law or
      agreed to in writing, Licensor provides the Work (and each
      Contributor provides its Contributions) on an "AS IS" BASIS,
      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or
      implied, including, without limitation, any warranties or conditions
      of TITLE, NON-INFRINGEMENT, MERCHANTABILITY, or FITNESS FOR A
      PARTICULAR PURPOSE. You are solely responsible for determining the
      appropriateness of using or redistributing the Work and assume any
      risks associated with Your exercise of permissions under this License.

   8. Limitation of Liability. In no event and under no legal theory,
      whether in tort (including negligence), contract, or otherwise,
      unless required by applicable law (such as deliberate and grossly
      negligent acts) or agreed to in writing, shall any Contributor be
      liable to You for damages, including any direct, indirect, special,
      incidental, or consequential damages of any character arising as a
      result of this License or out of the use or inability to use the
      Work (including but not limited to damages for loss of goodwill,
      work stoppage, computer failure or malfunction, or any and all
      other commercial damages or losses), even if such Contributor
      has been advised of the possibility of such damages.

   9. Accepting Warranty or Additional Liability. While redistributing
      the Work or Derivative Works thereof, You may choose to offer,
      and charge a fee for, acceptance of support, warranty, indemnity,
      or other liability obligations and/or rights consistent with this
      License. However, in accepting such obligations, You may act only
      on Your own behalf and on Your sole responsibility, not on behalf
      of any other Contributor, and only if You agree to indemnify,
      defend, and hold each Contributor harmless for any liability
      incurred by, or claims asserted against, such Contributor by reason
      of your accepting any such warranty or additional liability.

   END OF TERMS AND CONDITIONS

   APPENDIX: How to apply the Apache License to your work.

      To apply the Apache License to your work, attach the following
      boilerplate notice, with the fields enclosed by brackets "[]"
      replaced with your own identifying information. (Don't include
      the brackets!)  The text should be enclosed in the appropriate
      comment syntax for the file format. We also recommend that a
      file or class name and description of purpose be included on the
      same "printed page" as the copyright notice for easier
      identification within third-party archives.

   Copyright 2022 Kai Zhang (cskaizhang@gmail.com, https://cszn.github.io/). All rights reserved.

   Licensed under the Apache License, Version 2.0 (the "License");
   you may not use this file except in compliance with the License.
   You may obtain a copy of the License at

       http://www.apache.org/licenses/LICENSE-2.0

   Unless required by applicable law or agreed to in writing, software
   distributed under the License is distributed on an "AS IS" BASIS,
   WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
   See the License for the specific language governing permissions and
   limitations under the License.
```
