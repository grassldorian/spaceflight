# A short film of the new clouds next to the game's present ones, flying and turning slowly.
#
#   python Tools/CloudLab/grid/film.py [view ...]
#
# Left new, right today's: raw frames, without the smoothing over time that the game adds to today's clouds.
# Writes Intermediate/CloudLab/grid/film_<view>.mp4. Needs ffmpeg (FFMPEG=path, or on the PATH).
import os
import shutil
import subprocess
import sys

import numpy as np

import gridlab

FPS = 30
SIZE = dict(width=640, height=540)
MOVE = dict(movef=6.0, yaw=0.12)  # a frame: 180 m/s and 3.6 degrees a second
FRAMES = 180


def film(view):
    ffmpeg = os.environ.get('FFMPEG') or shutil.which('ffmpeg')
    if not ffmpeg:
        sys.exit('ffmpeg not found: set FFMPEG to its path')
    new, old = (gridlab.render(view, dict(SIZE, frames=FRAMES, **MOVE), o)[0] for o in (False, True))
    both = np.concatenate([new, old], 2)
    both[:, :, SIZE['width'] - 1:SIZE['width'] + 1] = 255
    path = os.path.join(gridlab.OUT, f'film_{view}.mp4')
    subprocess.run([ffmpeg, '-y', '-loglevel', 'error', '-f', 'rawvideo', '-pix_fmt', 'rgb24', '-s', f'{both.shape[2]}x{both.shape[1]}',
                    '-r', str(FPS), '-i', '-', '-c:v', 'libx264', '-crf', '20', '-pix_fmt', 'yuv420p', path], input=both.tobytes(), check=True)
    print(path, flush=True)


if __name__ == '__main__':
    for view in sys.argv[1:] or ['cumulus']:
        film(view)
