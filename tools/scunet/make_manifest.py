#!/usr/bin/env python3
"""Write manifest.json for a release of the SCUNet module (issue #236).

    python3 make_manifest.py VERSION DIST_DIR [EXISTING_MANIFEST]

DIST_DIR has one folder per platform key the app knows (linux-x86_64, linux-arm64, windows-x86_64, macos-arm64, macos-x86_64), each with the
files of the module (qsstv-scunet[.exe], the onnxruntime library, scunet256.onnx, LICENSE files). The release assets are flat, so every file is
uploaded as <platform>--<name> (the model, the same everywhere, as scunet256.onnx once); the manifest maps the name the file gets on the
user's disk to its asset, size and SHA-256. The app (src/nr/scunetmodule.cpp) checks them all before it installs anything.
"""
import hashlib, json, os, sys

version, dist = sys.argv[1], sys.argv[2]
EXEC = {'qsstv-scunet', 'qsstv-scunet.exe'}
platforms, assets = {}, {}
if len(sys.argv) > 3:      # add to a release that exists: keep its platforms, replace only those built now
    platforms = json.load(open(sys.argv[3]))['platforms']
for plat in sorted(os.listdir(dist)):
    d = os.path.join(dist, plat)
    if not os.path.isdir(d):
        continue
    files = []
    for name in sorted(os.listdir(d)):
        p = os.path.join(d, name)
        data = open(p, 'rb').read()
        asset = name if name == 'scunet256.onnx' else '%s--%s' % (plat, name)
        assets[asset] = p
        files.append({'name': name, 'url': asset, 'size': len(data), 'sha256': hashlib.sha256(data).hexdigest(), 'exec': name in EXEC})
    # one build for both Macs (a universal binary) answers to both platform keys, with the same files
    for key in (['macos-arm64', 'macos-x86_64'] if plat == 'macos-universal' else [plat]):
        platforms[key] = {'files': files}
json.dump({'version': version, 'platforms': platforms}, open(os.path.join(dist, 'manifest.json'), 'w'), indent=1)
print('manifest.json: %d platforms; upload as release assets:' % len(platforms))
for a, p in sorted(assets.items()):
    print('  %s  <-  %s' % (a, p))
