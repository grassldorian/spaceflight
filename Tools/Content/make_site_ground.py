# Bakes the ground round the launch site (roads, crawlerway, aprons, mowed grass) from the
# "ground" section of Data/Sites/cape.json:
#
#   python Tools/Content/make_site_ground.py        (needs numpy and OpenCV)
#
# Writes Data/Raw/derived/Site/T_SiteGround.png: how far inside each surface a place is, in
# metres (0.5 is the edge, 0 and 1 are REACH metres out and in), so that edges stay sharp however
# coarse the map is. R asphalt, G gravel, B concrete, A mowed grass. Up is north.
# Also T_SiteLamps.png, the light of the street lamps on the ground, and Data/Sites/cape_plants.json,
# where palmetto, palms, scrub oak and pines grow ([east, north, yaw, scale] by model).

import json
import math
import os

import cv2
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..'))
SIZE = 2048
REACH = 8.0
SURFACES = ('mowed', 'concrete', 'gravel', 'asphalt')  # as cv2 writes them: blue, green, red, alpha is put in order below


def main():
    with open(os.path.join(ROOT, 'Data', 'Sites', 'cape.json'), encoding='utf-8') as f:
        ground = json.load(f)['ground']
    (cx, cy), size = ground['centre'], ground['size']
    step = size / SIZE
    x = cx - 0.5 * size + (np.arange(SIZE) + 0.5) * step
    y = cy + 0.5 * size - (np.arange(SIZE) + 0.5) * step
    gx, gy = np.meshgrid(x, y)

    def line(points, width):
        best = np.full_like(gx, 1e9)
        for (ax, ay), (bx, by) in zip(points, points[1:]):
            dx, dy = bx - ax, by - ay
            t = np.clip(((gx - ax) * dx + (gy - ay) * dy) / max(dx * dx + dy * dy, 1e-9), 0.0, 1.0)
            best = np.minimum(best, np.hypot(gx - ax - t * dx, gy - ay - t * dy))
        return 0.5 * width - best

    def polygon(points):
        mask = np.zeros((4 * SIZE, 4 * SIZE), np.uint8)
        pixels = [((px - cx + 0.5 * size) / step * 4.0, (cy + 0.5 * size - py) / step * 4.0) for px, py in points]
        cv2.fillPoly(mask, [np.round(pixels).astype(np.int32)], 255)
        distance = cv2.distanceTransform(mask, cv2.DIST_L2, 5) - cv2.distanceTransform(255 - mask, cv2.DIST_L2, 5)
        return cv2.resize(distance, (SIZE, SIZE), interpolation=cv2.INTER_AREA) * step / 4.0

    layers = {}
    for surface in SURFACES:
        inside = np.full_like(gx, -1e9)
        for item in ground.get(surface, []):
            if 'line' in item:
                shape = line(item['line'], item['width'])
            elif 'arc' in item:
                ax, ay, radius, start, end = item['arc']
                turns = np.radians(np.linspace(start, end, max(int(abs(end - start) / 4.0), 2) + 1))
                shape = line([(ax + radius * math.cos(a), ay + radius * math.sin(a)) for a in turns], item['width'])
            else:
                shape = polygon(item['area'])
            inside = np.maximum(inside, shape)
        layers[surface] = np.clip(0.5 + 0.5 * inside / REACH, 0.0, 1.0)
    image = np.dstack([layers['concrete'], layers['gravel'], layers['asphalt'], layers['mowed']])
    folder = os.path.join(ROOT, 'Data', 'Raw', 'derived', 'Site')
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, 'T_SiteGround.png')
    cv2.imwrite(path, np.round(image * 255.0).astype(np.uint8))
    # Pools of light under the street lamps, and round what is lit ("lamps": east, north, radius, strength).
    with open(os.path.join(ROOT, 'Data', 'Sites', 'cape.json'), encoding='utf-8') as f:
        layout = json.load(f)
    pools = [tuple(p) for p in ground.get('lamps', [])]
    for row in layout['rows']:
        if row['model'] == 'StreetLamp':
            (ax, ay), (bx, by) = row['from'], row['to']
            length = math.hypot(bx - ax, by - ay)
            yaw = math.radians(row['yaw'])
            for k in range(int(length / row['spacing'] + 1e-6)):
                t = k * row['spacing'] / length
                pools.append((ax + (bx - ax) * t + 2.0 * math.cos(yaw), ay + (by - ay) * t + 2.0 * math.sin(yaw), 11.0, 1.0))
    light = np.zeros_like(gx)
    for px, py, radius, strength in pools:
        reach = int(6.0 * radius / step) + 2
        i, j = int((px - x[0]) / step), int((y[0] - py) / step)
        part = np.s_[max(j - reach, 0):j + reach + 1, max(i - reach, 0):i + reach + 1]
        away = np.hypot(gx[part] - px, gy[part] - py) / radius
        light[part] += strength * (1.0 + away * away) ** -1.5 * np.clip(6.0 - away, 0.0, 1.0)
    cv2.imwrite(os.path.join(folder, 'T_SiteLamps.png'), np.round(255.0 * np.sqrt(np.clip(0.5 * light, 0.0, 1.0))).astype(np.uint8))

    # Plants: in thickets, off the lawns and the roads, and fewer far from where anybody comes.
    random = np.random.default_rng(2033)
    used = np.max([layers[s] for s in SURFACES], axis=0) > 0.02
    off = cv2.distanceTransform((~used).astype(np.uint8), cv2.DIST_L2, 5) * step
    flat = (np.hypot(gx, gy) < 880.0) | (np.hypot(gx + 1900.0, gy - 400.0) < 2270.0)  # the terrain's flat sites

    def thickets(size):
        noise = cv2.GaussianBlur(random.normal(size=(SIZE, SIZE)), (0, 0), size / step)
        return noise / noise.std()

    plants = {}
    wood = thickets(45.0)
    for model, spacing, patch, least, reach, margin, sizes in (('Palmetto', 7.0, 22.0, 1.1, 330.0, 4.0, (0.7, 1.5)), ('ScrubOak', 12.0, 28.0, 1.3, 420.0, 5.0, (0.6, 1.5)),
                                                               ('CabbagePalm', 17.0, 40.0, 1.4, 480.0, 8.0, (0.6, 1.2)), ('SlashPine', 16.0, 60.0, 1.5, 650.0, 12.0, (0.7, 1.3))):
        density = 0.5 * wood + 0.87 * thickets(patch)
        count = int(ground['size'] / spacing)
        a, b = np.meshgrid(np.arange(count), np.arange(count))
        px = (a + random.uniform(0.0, 1.0, a.shape)) * spacing / step
        py = (b + random.uniform(0.0, 1.0, a.shape)) * spacing / step
        i, j = np.clip(px.astype(int), 0, SIZE - 1), np.clip(py.astype(int), 0, SIZE - 1)
        keep = flat[j, i] & (off[j, i] > margin) & (density[j, i] > least + 1.2 * np.clip(off[j, i] / reach - 0.4, 0.0, 3.0))
        plants[model] = [[round(x[0] + u * step, 1), round(y[0] - v * step, 1), int(t), round(s, 2)]
                         for u, v, t, s in zip(px[keep], py[keep], random.uniform(0.0, 360.0, keep.sum()), random.uniform(*sizes, keep.sum()))]
    print({model: len(places) for model, places in plants.items()})
    with open(os.path.join(ROOT, 'Data', 'Sites', 'cape_plants.json'), 'w', encoding='utf-8', newline='\n') as f:
        json.dump(plants, f, separators=(',', ':'))
        f.write('\n')

    view = np.full((SIZE, SIZE, 3), (45, 85, 60), np.uint8)
    for surface, colour in (('mowed', (60, 120, 85)), ('concrete', (175, 180, 180)), ('gravel', (130, 150, 165)), ('asphalt', (60, 60, 60))):
        view[layers[surface] > 0.5] = colour
    for model, colour in (('Palmetto', (70, 150, 110)), ('ScrubOak', (30, 70, 40)), ('CabbagePalm', (60, 200, 200)), ('SlashPine', (20, 40, 20))):
        for px, py, _, _ in plants[model]:
            view[min(int((y[0] - py) / step), SIZE - 1), min(int((px - x[0]) / step), SIZE - 1)] = colour
    view = np.maximum(view, (light[..., None] * (60, 120, 160)).clip(0, 255).astype(np.uint8))
    os.makedirs(os.path.join(ROOT, 'Intermediate', 'Site'), exist_ok=True)
    cv2.imwrite(os.path.join(ROOT, 'Intermediate', 'Site', '_ground.png'), view)
    print('wrote %s: %.2f m a texel' % (path, step))


main()
