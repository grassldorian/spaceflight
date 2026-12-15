# Flicker and cost of the new clouds against the game's present ones (both through gridlab.exe).
#
#   python Tools/CloudLab/grid/measure.py [view ...]
#
# Single frames, without any smoothing over time, at the same resolution. Only pixels with cloud in them count.
#   still   how much a pixel changes from frame to frame with nothing moving (spread over 16 frames, of 255)
#   moving  the camera flies and turns: how much a pixel jumps back and forth (half its second difference),
#           not how much the picture moves
import sys

import numpy as np

import gridlab

CLEAR = dict(low=0, depth=0, mid=0, high=0)
MOVE = dict(movef=1.5, yaw=0.03)  # a frame: 90 m/s and 1.8 degrees a second at 60 a second
SMALL = dict(width=480, height=270, pixel=0.0042)


def measure(view, old):
    still, _ = gridlab.render(view, dict(SMALL, frames=16), old)
    sky, _ = gridlab.render(view, dict(SMALL, **CLEAR), old)
    moving, _ = gridlab.render(view, dict(SMALL, frames=16, **MOVE), old)
    _, line = gridlab.render(view, dict(frames=1, repeat=15, warmup=6), old)
    grey = lambda a: a.astype(np.float32).mean(-1)
    still, sky, moving = grey(still), grey(sky)[0], grey(moving)
    cloud = np.abs(still.mean(0) - sky) > 4
    spread = still.std(0)[cloud]
    jump = (np.abs(moving[:-2] - 2 * moving[1:-1] + moving[2:]) / 2).mean(0)[cloud]
    cost = float(line.split('march ')[1].split(' ms')[0])
    return cloud.mean() * 100, spread.mean(), np.percentile(spread, 99), jump.mean(), np.percentile(jump, 99), cost, line


if __name__ == '__main__':
    print('                   cloud   still mean  p99    moving mean  p99    rays at 960x540')
    for view in sys.argv[1:] or ['storm', 'cumulus', 'horizon', 'overcast', 'above', 'climb']:
        for old in (True, False):
            c, a, b, d, e, ms, line = measure(view, old)
            print(f'{view:9s} {"today" if old else "new":6s} {c:5.0f} %   {a:7.2f} {b:7.1f}   {d:8.2f} {e:8.1f}   {ms:8.1f} ms', flush=True)
