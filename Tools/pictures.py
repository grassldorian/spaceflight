"""The menu's pictures: Saved/Shots/pic_<name>.png -> Data/UI/Pictures/<name>.jpg.

Take the shots first: PLANETSIM_SHOT_RES=1920x1080, then Tools/shots.ps1 pic_orbit pic_moon ...
Usage: python Tools/pictures.py [name ...]   (needs Pillow)
"""
import os
import sys

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOTS = os.path.join(ROOT, 'Saved', 'Shots')
PICTURES = os.path.join(ROOT, 'Data', 'UI', 'Pictures')

names = sys.argv[1:] or [f[4:-4] for f in os.listdir(SHOTS) if f.startswith('pic_') and f.endswith('.png')]
os.makedirs(PICTURES, exist_ok=True)
for name in names:
    picture = Image.open(os.path.join(SHOTS, 'pic_%s.png' % name)).convert('RGB')
    if picture.size != (1920, 1080):
        sys.exit('%s is %d x %d, not 1920 x 1080' % ((name,) + picture.size))
    path = os.path.join(PICTURES, name + '.jpg')
    picture.save(path, quality=88, optimize=True)  # nothing but the pixels: no date, no machine
    print('%s: %d KB' % (name, os.path.getsize(path) // 1024))
