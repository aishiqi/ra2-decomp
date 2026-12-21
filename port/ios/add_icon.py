# SPDX-License-Identifier: MIT
# Gives the iOS app the game's own icon: the largest, deepest image in the player's RA2MD.ico,
# centred on black, compiled by actool into the bundle with its Info.plist entries.
import os
import plistlib
import shutil
import struct
import subprocess
import sys


def best_png(ico_path):
    data = open(ico_path, 'rb').read()
    count = struct.unpack_from('<HHH', data, 0)[2]
    best = None
    for i in range(count):
        w, h, _, _, _, bpp, size, offset = struct.unpack_from('<BBBBHHII', data, 6 + 16 * i)
        w = w or 256
        if data[offset:offset + 4] != b'\x89PNG':
            continue
        key = (w, bpp)
        if best is None or key > best[0]:
            best = (key, data[offset:offset + size])
    if best is None:
        sys.exit('no PNG image in ' + ico_path)
    return best[1]


def square_icon(png, out_path, work):
    raw = os.path.join(work, 'icon_source.png')
    open(raw, 'wb').write(png)
    try:
        from PIL import Image
        art = Image.open(raw).convert('RGBA')
        canvas = Image.new('RGBA', (1024, 1024), (0, 0, 0, 255))
        side = 860
        art = art.resize((side, side), Image.LANCZOS)
        canvas.alpha_composite(art, ((1024 - side) // 2, (1024 - side) // 2))
        canvas.convert('RGB').save(out_path)
    except ImportError:
        subprocess.check_call(['sips', '-z', '1024', '1024', raw, '--out', out_path], stdout=subprocess.DEVNULL)


def main():
    ico, app, sysroot, target, work = sys.argv[1:6]
    # Inside an Xcode build the bundle is wherever Xcode is building it, an archive's included.
    if os.environ.get('TARGET_BUILD_DIR') and os.environ.get('WRAPPER_NAME'):
        app = os.path.join(os.environ['TARGET_BUILD_DIR'], os.environ['WRAPPER_NAME'])
    platform = 'iphonesimulator' if 'simulator' in sysroot.lower() else 'iphoneos'
    os.makedirs(work, exist_ok=True)
    catalog = os.path.join(work, 'Icon.xcassets')
    iconset = os.path.join(catalog, 'AppIcon.appiconset')
    if os.path.isdir(catalog):
        shutil.rmtree(catalog)
    os.makedirs(iconset)
    with open(os.path.join(catalog, 'Contents.json'), 'w') as f:
        f.write('{"info":{"author":"xcode","version":1}}')
    square_icon(best_png(ico), os.path.join(iconset, 'icon_1024.png'), work)
    with open(os.path.join(iconset, 'Contents.json'), 'w') as f:
        f.write('{"images":[{"filename":"icon_1024.png","idiom":"universal","platform":"ios","size":"1024x1024"}],'
                '"info":{"author":"xcode","version":1}}')
    partial = os.path.join(work, 'icon_info.plist')
    subprocess.check_call(['xcrun', 'actool', '--compile', app, '--platform', platform,
                           '--minimum-deployment-target', target, '--app-icon', 'AppIcon',
                           '--target-device', 'iphone', '--target-device', 'ipad',
                           '--output-partial-info-plist', partial, '--output-format', 'human-readable-text',
                           '--notices', '--warnings', catalog], stdout=subprocess.DEVNULL)
    info_path = os.path.join(app, 'Info.plist')
    with open(info_path, 'rb') as f:
        info = plistlib.load(f)
    with open(partial, 'rb') as f:
        info.update(plistlib.load(f))
    with open(info_path, 'wb') as f:
        plistlib.dump(info, f, fmt=plistlib.FMT_BINARY)


if __name__ == '__main__':
    main()
