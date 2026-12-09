# SCUNet module for QSSTV-Experimental (issue #236)

The **High Quality** choice of the Quality Enhance dialog denoises a picture with [SCUNet](https://github.com/cszn/SCUNet) (Kai Zhang et al.,
*Practical Blind Image Denoising via Swin-Conv-UNet and Data Synthesis*, Apache 2.0). SCUNet is far too big for the program (the model is 72 MB), so it is
a separate download: the program fetches the module from the **QSSTV-Experimental-SCUNet** repository (this folder is its source) when the person presses Download.

## What the module is

A small helper program and its model, in `<user data>/QSSTV-Experimental/modules/scunet/`:

| file | what |
|---|---|
| `qsstv-scunet[.exe]` | the helper: `qsstv-scunet in.ppm out.ppm [--threads N]`, `--version` prints the module version. Cuts the picture into overlapping 256 x 256 tiles (32 pixels of overlap, linear blend), runs the model on each with ONNX Runtime, writes a PPM of the same size, prints `PROGRESS done total` lines |
| `libonnxruntime.so.1` (`onnxruntime.dll`, `libonnxruntime.dylib`) | [ONNX Runtime](https://onnxruntime.ai) 1.22 (MIT) |
| `vcruntime140.dll`, `vcruntime140_1.dll`, `msvcp140.dll`, `msvcp140_1.dll` (Windows only) | the Visual C++ runtime that the helper and `onnxruntime.dll` import, from the Visual Studio redistributable (app-local deployment): a Windows without the Visual C++ Redistributable answered "VCRUNTIME140.dll was not found" |
| `scunet256.onnx` | `scunet_color_real_psnr` exported with `export_onnx.py` (a fixed 256 x 256 tile model; matches PyTorch to 1e-6) |
| `LICENSE-SCUNet.txt`, `LICENSE-onnxruntime.txt` | the licenses |
| `version.txt` | written last by the program's installer: its presence means the install is complete |

The program talks to the helper only through files and the process (QProcess), so a crash of the module cannot take the program down.
Speed (4 cores): about 3 s for a 320 x 256 picture, about 1 s per extra 256 x 256 tile.

## Files here

* `export_onnx.py` - the model (needs torch, deepinv, onnx)
* `qsstv-scunet.cpp` - the helper (needs the onnxruntime C++ headers and library)
* `build-linux.sh` - builds the module for this Linux machine into `dist/<platform>/`
* `make_manifest.py VERSION DIST_DIR` - writes `manifest.json` and lists the release assets
* `release.yml` - GitHub Actions workflow for the repository of the module: builds Linux x86_64 and arm64, Windows x64 and macOS (universal), smoke-tests each, and publishes the release (Actions > release > Run workflow)

## The release

`manifest.json` (the program reads `.../releases/latest/download/manifest.json`) lists, for every platform key (`linux-x86_64`, `linux-arm64`,
`windows-x86_64`, `macos-arm64`, `macos-x86_64`), the files with `name` (on the person's disk), `url` (the release asset, relative to the manifest),
`size`, `sha256` and `exec`. The program downloads them all into a temporary folder, checks size and SHA-256 of each, and only then moves the folder
into place: a failed or canceled download leaves nothing behind.

Environment variables for testing the program: `QSSTV_SCUNET_DIR` (install folder) and `QSSTV_SCUNET_MANIFEST` (address of the manifest).

## Licenses

SCUNet: Apache 2.0, copyright 2022 Kai Zhang. ONNX Runtime: MIT. The helper and these scripts: GPL v3, like QSSTV-Experimental.
