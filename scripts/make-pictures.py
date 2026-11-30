# Makes transparent PNG pictures of the mod's HUD for the mod page (release/pictures/).
# Needs a build (build/Release/TestHost.exe + Survival.asi) and Python with Pillow + numpy.
# The test program draws each picture twice, on black and on white; the difference gives every pixel's
# true colour and transparency (soft edges and see-through bar backgrounds stay correct).
#   python scripts/make-pictures.py
import os, re, shutil, subprocess, sys, tempfile
import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, 'build', 'Release')
OUT = os.path.join(ROOT, 'release', 'pictures')
SIZE = '1920x1080'  # render size (the HUD scales with the window)
SCALE = 2.0         # HUD drawn this many times its normal size, for sharp pictures
# The size settings that SCALE multiplies (their normal values are read from src/config.cpp).
SIZED = {'HUD': ['BarWidth', 'BarHeight', 'Spacing', 'FontSize', 'IconSize', 'LabelWidth'],
         'ShopHUD': ['Width', 'TileHeight', 'Gap', 'IconSize', 'FontSize', 'InfoFontSize']}
SHOP_LEFT = 0.34    # shop pictures keep only what is right of this share of the width (the bars are left of it)

# Settings for every picture: meters don't move, no messages, shop tiles always shown.
COMMON = '''[General]
PauseWhenUnfocused=0
[Drain]
FoodHours=1000
DrinkHours=1000
EnergyHours=1000
[HUD]
ToastSeconds=0
LowPulseSpeed=0
{hud}
[ShopHUD]
PixelCheck=0
{shop}
'''


def scaled(section):
    src = open(os.path.join(ROOT, 'src', 'config.cpp'), encoding='utf-8').read()
    block = re.search(r'L"\[' + section + r'\]\\r\\n"(.*?)L"\[', src, re.S).group(1)
    out = []
    for key in SIZED[section]:
        v = float(re.search(r'L"' + key + r'=([0-9.]+)\\r\\n"', block).group(1))
        out.append(f'{key}={v * SCALE:.4f}')
    return '\n'.join(out)

# name -> extra settings
SCENES = {
    'full': '[Start]\nFood=100\nDrink=100\nEnergy=100\n',
    'tired': '[Start]\nFood=78\nDrink=62\nEnergy=10\n',
}


def render(scene, extra, bg, work):
    d = os.path.join(work, f'{scene}_{bg}')
    os.makedirs(os.path.join(d, 'SurvivalSaves'))
    shutil.copy(os.path.join(BUILD, 'Survival.asi'), d)
    # buying is unlocked once the game's partial removal was seen to work
    open(os.path.join(d, 'SurvivalSaves', 'partial-remove-ok'), 'w').close()
    with open(os.path.join(d, 'Survival.ini'), 'w', encoding='utf-16', newline='\r\n') as f:
        f.write(COMMON.format(hud=scaled('HUD'), shop=scaled('ShopHUD')) + extra)
    env = dict(os.environ, SURVIVAL_TEST_BG=bg, SURVIVAL_TEST_SIZE=SIZE)
    subprocess.run([os.path.join(BUILD, 'TestHost.exe'), d, '7', os.path.join(d, 'shot.bmp'), 'pictures'],
                   env=env, check=True, timeout=60, stdout=subprocess.DEVNULL)
    return d


def matte(black_bmp, white_bmp):
    k = np.asarray(Image.open(black_bmp).convert('RGB'), dtype=np.float32) / 255
    w = np.asarray(Image.open(white_bmp).convert('RGB'), dtype=np.float32) / 255
    a = np.clip(1.0 - (w - k).mean(axis=2), 0, 1)
    rgb = np.where(a[..., None] > 1e-3, k / np.maximum(a[..., None], 1e-3), 0)
    rgba = np.dstack([np.clip(rgb, 0, 1), a])
    return (rgba * 255 + 0.5).astype(np.uint8)


def crop(rgba, pad=6):
    ys, xs = np.nonzero(rgba[..., 3] > 3)
    y0, y1, x0, x1 = max(ys.min() - pad, 0), ys.max() + pad + 1, max(xs.min() - pad, 0), xs.max() + pad + 1
    return rgba[y0:y1, x0:x1]


def split_rows(rgba):
    # pieces stacked top to bottom with empty rows between them (the shop tiles)
    used = (rgba[..., 3] > 3).any(axis=1)
    parts, start = [], None
    for y, u in enumerate(used):
        if u and start is None:
            start = y
        elif not u and start is not None:
            parts.append(rgba[start:y]); start = None
    if start is not None:
        parts.append(rgba[start:])
    return [crop(p) for p in parts if p.shape[0] > 10]


def save(rgba, name):
    Image.fromarray(rgba, 'RGBA').save(os.path.join(OUT, name))
    print('  ', name, f'{rgba.shape[1]}x{rgba.shape[0]}')


def main():
    os.makedirs(OUT, exist_ok=True)
    work = tempfile.mkdtemp(prefix='survival-pictures-')
    try:
        shots = {}
        for scene, extra in SCENES.items():
            for bg in ('black', 'white'):
                shots[scene, bg] = render(scene, extra, bg, work)
        print('pictures in', OUT)
        for scene in SCENES:
            b, w = shots[scene, 'black'], shots[scene, 'white']
            save(crop(matte(os.path.join(b, 'shot_bars.bmp'), os.path.join(w, 'shot_bars.bmp'))), f'hud-{scene}.png')
        shop = matte(os.path.join(shots['full', 'black'], 'shot_shop.bmp'), os.path.join(shots['full', 'white'], 'shot_shop.bmp'))
        shop[:, :int(shop.shape[1] * SHOP_LEFT)] = 0
        save(crop(shop), 'shop-tiles.png')
        for i, tile in enumerate(split_rows(shop), 1):
            save(tile, f'shop-tile-{i}.png')
    finally:
        shutil.rmtree(work, ignore_errors=True)


if __name__ == '__main__':
    sys.exit(main())
