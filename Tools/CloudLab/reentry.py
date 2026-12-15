# Draws the reentry glow (Shaders/Public/Reentry.ush) round a craft outside Unreal, in seconds:
#
#   python -I Tools/CloudLab/reentry.py <sheet> craft:angle[:name=value,...] ...
#
# craft: one of CRAFTS; angle: between its nose and the way it moves (deg; 180: tail first, 90: broadside).
# Values: yaw and pitch of the camera, time (s), steps, day (1: before a bright sky), strength (1 full; about 1.7 from
# low orbit, 2.8 from the Moon), moon (0 or 1: its colours), bright, width, height.
# The sheet goes to Intermediate/CloudLab/<sheet>.jpg. Needs cloudlab.exe (any cloudlab.py run builds it).
import os
import shutil
import subprocess
import sys

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
OUT = os.path.join(ROOT, 'Intermediate', 'CloudLab')
WORK = os.path.join(OUT, 'reentry')
EXE = os.path.join(WORK, 'reentry_map.exe')

CRAFTS = {  # parts: place (m), profile (z, radius)
    'capsule': [
        ((0.0, 0.0, 0.0), [(0.0, 0.35), (0.35, 0.3), (0.5, 0.1)]),
        ((0.0, 0.0, -1.1), [(-1.0, 1.85), (-0.85, 1.85), (0.9, 0.75), (1.1, 0.35), (1.2, 0.0)]),
        ((0.0, 0.0, -2.3), [(-0.2, 1.85), (0.2, 1.85)]),
    ],
    'stage': [
        ((0.0, 0.0, 0.0), [(-5.0, 1.85), (5.0, 1.85)]),
        ((0.0, 0.0, -6.5), [(-1.5, 1.55), (-0.2, 0.75), (0.6, 0.45), (1.0, 0.9), (1.5, 1.2)]),
    ],
    'rocket': [
        ((0.0, 0.0, 0.0), [(-1.0, 1.85), (-0.85, 1.85), (0.9, 0.75), (1.1, 0.35), (1.2, 0.0)]),
        ((0.0, 0.0, -1.2), [(-0.2, 1.85), (0.2, 1.85)]),
        ((0.0, 0.0, -1.65), [(-0.25, 1.85), (0.25, 1.85)]),
        ((0.0, 0.0, -6.9), [(-5.0, 1.85), (5.0, 1.85)]),
        ((0.0, 0.0, -13.4), [(-1.5, 1.55), (-0.2, 0.75), (0.6, 0.45), (1.0, 0.9), (1.5, 1.2)]),
        ((0.0, 0.0, -15.15), [(-0.25, 1.85), (0.25, 1.85)]),
        ((0.0, 0.0, -33.4), [(-18.0, 1.85), (18.0, 1.85)]),
        ((0.0, 0.0, -53.0), [(-1.6, 1.68), (-0.4, 1.7), (0.2, 1.85), (1.6, 1.85)]),
    ],
    'boosters': [
        ((0.0, 0.0, 0.0), [(-1.0, 1.85), (-0.85, 1.85), (0.9, 0.75), (1.1, 0.35), (1.2, 0.0)]),
        ((0.0, 0.0, -1.2), [(-0.2, 1.85), (0.2, 1.85)]),
        ((0.0, 0.0, -1.65), [(-0.25, 1.85), (0.25, 1.85)]),
        ((0.0, 0.0, -6.9), [(-5.0, 1.85), (5.0, 1.85)]),
        ((0.0, 0.0, -13.4), [(-1.5, 1.55), (-0.2, 0.75), (0.6, 0.45), (1.0, 0.9), (1.5, 1.2)]),
        ((0.0, 0.0, -15.15), [(-0.25, 1.85), (0.25, 1.85)]),
        ((0.0, 0.0, -33.4), [(-18.0, 1.85), (18.0, 1.85)]),
        ((0.0, 0.0, -53.0), [(-1.6, 1.68), (-0.4, 1.7), (0.2, 1.85), (1.6, 1.85)]),
        ((2.6, 0.0, -33.4), [(-6.0, 0.5), (-5.6, 0.6), (5.4, 0.6), (6.0, 0.15)]),
        ((-2.6, 0.0, -33.4), [(-6.0, 0.5), (-5.6, 0.6), (5.4, 0.6), (6.0, 0.15)]),
    ],
}

DEFAULTS = dict(width=800, height=500, frames=16, u0=90, u1=10, u2=20, u3=0, extinction=1.0, ms=0.0, msocc=1.6, msecc=8, exposure=1.0,
                samples=0, emptystep=0, distmax=0)
NAMES = dict(yaw='u0', time='u1', steps='u2', day='u3', strength='extinction', moon='ms', bright='msocc', pitch='msecc', shift='samples',
             far='emptystep', show='distmax')


def build():
    sources = [os.path.join(HERE, 'reentry_map.cpp'), os.path.join(ROOT, 'Source', 'VesselCore', 'Private', 'Vessel', 'FlowMap.cpp')]
    if os.path.exists(EXE) and os.path.getmtime(EXE) > max(map(os.path.getmtime, sources)):
        return
    where = os.path.join(os.environ['ProgramFiles(x86)'], 'Microsoft Visual Studio', 'Installer', 'vswhere.exe')
    vs = subprocess.run([where, '-latest', '-products', '*', '-property', 'installationPath'], capture_output=True, text=True, check=True).stdout.strip()
    core = os.path.join(ROOT, 'Source', 'VesselCore')
    others = ' '.join('"%s"' % os.path.join(core, 'Private', 'Vessel', name) for name in ('PartDefinition.cpp', 'VesselModel.cpp', 'Craft.cpp', 'Resources.cpp'))
    script = os.path.join(WORK, 'build.bat')
    with open(script, 'w') as f:
        f.write('@call "%s" >nul\ncl /nologo /std:c++20 /EHsc /O2 /utf-8 /I"%s" /I"%s" /Fe"%s" "%s" %s\n' % (
            os.path.join(vs, 'VC', 'Auxiliary', 'Build', 'vcvars64.bat'), os.path.join(ROOT, 'Source', 'AstroCore', 'Public'),
            os.path.join(core, 'Public'), EXE, sources[0], others))
    done = subprocess.run(['cmd', '/c', script], cwd=WORK, capture_output=True, text=True)
    if done.returncode:
        sys.exit(done.stdout + done.stderr)


def draw(spec):
    craft, angle, extra = (spec.split(':') + [''])[:3]
    with open(os.path.join(WORK, 'craft.txt'), 'w') as f:
        for place, profile in CRAFTS[craft]:
            f.write('%g %g %g %d\n' % (*place, len(profile)) + ''.join('%g %g\n' % point for point in profile))
    made = subprocess.run([EXE, os.path.join(WORK, 'craft.txt'), angle, os.path.join(WORK, 'detail.raw')], capture_output=True, text=True, check=True)
    options = dict(DEFAULTS)
    for pair in filter(None, extra.split(',')):
        name, value = pair.split('=')
        options[NAMES.get(name, name)] = value
    picture = os.path.join(WORK, 'out.bmp')
    done = subprocess.run([os.path.join(OUT, 'cloudlab.exe'), os.path.join(ROOT, 'Shaders', 'Public', 'Reentry.ush'), os.path.join(HERE, 'reentry.hlsl'),
                           WORK, os.path.join(ROOT, 'Data'), 'out=' + picture] + ['%s=%s' % pair for pair in options.items()], capture_output=True, text=True)
    print(spec, '|', made.stdout.strip(), '|', done.stdout.strip()[:80])
    if done.returncode:
        sys.exit(done.stderr[:2000])
    return Image.open(picture).convert('RGB')


def main():
    os.makedirs(WORK, exist_ok=True)
    build()
    shape = os.path.join(WORK, 'shape.raw')
    if not os.path.exists(shape):
        shutil.copy(os.path.join(OUT, 'shape.raw'), shape)
    pictures = [draw(spec) for spec in sys.argv[2:]]
    columns = min(2, len(pictures))
    width, height = pictures[0].size
    sheet = Image.new('RGB', (columns * width, (len(pictures) + columns - 1) // columns * height))
    for i, picture in enumerate(pictures):
        sheet.paste(picture, (i % columns * width, i // columns * height))
    sheet.save(os.path.join(OUT, sys.argv[1] + '.jpg'), quality=90)


if __name__ == '__main__':
    main()
