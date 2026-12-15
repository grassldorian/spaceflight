"""Pictures of planetgen's output: python -I preview.py <folder> <out.png> [map|colour|lights|rain|temp] [lat lon km]"""
import os, sys
import numpy as np
from PIL import Image
FACES = [((1,0,0),(0,1,0),(0,0,1)),((-1,0,0),(0,-1,0),(0,0,1)),((0,1,0),(-1,0,0),(0,0,1)),((0,-1,0),(1,0,0),(0,0,1)),((0,0,1),(0,1,0),(-1,0,0)),((0,0,-1),(0,1,0),(1,0,0))]
R = 1274.2
def load(folder, name):
    a = np.memmap(os.path.join(folder, name + '.f32'), dtype='<f4', mode='r')
    m = int(round((a.size / 6) ** 0.5))
    return a.reshape(6, m, m)
def sample(a, d):
    m = a.shape[1]
    ax = np.abs(d)
    k = np.argmax(ax, axis=-1)
    s = np.take_along_axis(d, k[..., None], -1)[..., 0] < 0
    face = k * 2 + s
    F = np.array(FACES, float)
    n, u, v = F[face, 0], F[face, 1], F[face, 2]
    along = (d * n).sum(-1)
    pu = np.arctan((d * u).sum(-1) / along) / (np.pi / 4)
    pv = np.arctan((d * v).sum(-1) / along) / (np.pi / 4)
    x = np.clip((pu + 1) * 0.5 * m - 0.5, 0, m - 1.001); y = np.clip((pv + 1) * 0.5 * m - 0.5, 0, m - 1.001)
    i = x.astype(int); j = y.astype(int); fx = x - i; fy = y - j
    return (a[face, j, i] * (1 - fx) + a[face, j, i + 1] * fx) * (1 - fy) + (a[face, j + 1, i] * (1 - fx) + a[face, j + 1, i + 1] * fx) * fy
def bytes_at(folder, name, channels, d):
    a = np.memmap(os.path.join(folder, name), dtype=np.uint8, mode='r')
    m = int(round((a.size / 6 / channels) ** 0.5))
    a = a.reshape(6, m, m, channels)
    return np.stack([sample(a[..., c], d) for c in range(channels)], -1)
def ramp(x, stops):
    xs = [s[0] for s in stops]
    return np.stack([np.interp(x, xs, [s[1][c] for s in stops]) for c in range(3)], -1)
def main():
    folder, out = sys.argv[1], sys.argv[2]
    kind = sys.argv[3] if len(sys.argv) > 3 else 'map'
    h, lake, flow = load(folder, 'height'), load(folder, 'lake'), load(folder, 'flow')
    if len(sys.argv) > 6:
        lat0, lon0, km = (float(a) for a in sys.argv[4:7])
        W, H = 1600, 1000
        la, lo = np.radians(lat0), np.radians(lon0)
        c = np.array([np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)])
        e = np.array([-np.sin(lo), np.cos(lo), 0.0]); n = np.cross(c, e)
        x = (np.arange(W) + 0.5 - W / 2) * km / W; y = (H / 2 - np.arange(H) - 0.5) * km / W
        xx, yy = np.meshgrid(x, y)
        d = c + (e * xx[..., None] + n * yy[..., None]) / R
        d /= np.linalg.norm(d, axis=-1, keepdims=True)
        stepx = np.full((H, W), km / W); stepy = stepx
    else:
        W, H = 2000, 1000
        lon = np.radians((np.arange(W) + 0.5) / W * 360 - 180); lat = np.radians(90 - (np.arange(H) + 0.5) / H * 180)
        lo, la = np.meshgrid(lon, lat)
        d = np.stack([np.cos(la) * np.cos(lo), np.cos(la) * np.sin(lo), np.sin(la)], -1)
        stepx = np.maximum(np.cos(la), 0.05) * 2 * np.pi * R / W; stepy = np.full((H, W), np.pi * R / H)
    z = sample(h, d); lk = sample(lake, d); fl = sample(flow, d)
    if kind in ('rain', 'temp'):
        a = load(folder, 'rain' if kind == 'rain' else 'temperature')
        val = sample(a, d)
        if kind == 'rain':
            img = ramp(val, [(0,(230,200,120)),(250,(225,205,140)),(500,(190,200,120)),(1000,(90,170,90)),(2000,(40,110,150)),(4000,(30,40,120))])
            print('rain on land: mean', val[z > 0].mean(), 'percentiles', np.percentile(val[z > 0], [5, 25, 50, 75, 95]))
        else:
            img = ramp(val, [(-40,(250,250,255)),(-10,(150,180,230)),(5,(120,200,160)),(18,(230,220,110)),(28,(210,90,50))])
        img = np.where((z <= 0)[..., None], img * 0.75, img)
    elif kind in ('colour', 'lights'):
        img = bytes_at(folder, 'colour.rgb8', 3, d)
        top = np.maximum(np.maximum(z, lk), 0)
        gx = np.gradient(top, axis=1) / (stepx * 1000); gy = np.gradient(top, axis=0) / (stepy * 1000)
        ex = 3.0 if len(sys.argv) <= 6 else 1.6
        light = (gx * ex * 0.55 + gy * ex * 0.55 + 0.63) / np.sqrt((gx * ex) ** 2 + (gy * ex) ** 2 + 1)
        img = 255 * (img / 255) ** 0.8 * np.clip(light / 0.63, 0.3, 1.6)[..., None]
        if kind == 'lights':
            img = img * 0.25 + bytes_at(folder, 'lights.u8', 1, d) * np.array([1.0, 0.8, 0.5])
    else:
        sea = ramp(z, [(-9000,(4,10,30)),(-5000,(10,25,60)),(-3500,(16,42,90)),(-1500,(28,66,120)),(-200,(50,100,150)),(0,(100,160,190))])
        land = ramp(z, [(0,(95,140,80)),(200,(130,160,95)),(600,(185,180,120)),(1500,(170,130,85)),(3000,(140,110,95)),(4500,(200,195,190)),(6500,(255,255,255))])
        gx = np.gradient(np.maximum(z, -200), axis=1) / (stepx * 1000); gy = np.gradient(np.maximum(z, -200), axis=0) / (stepy * 1000)
        ex = 6 if len(sys.argv) <= 6 else 2.5
        nx, ny = -gx * ex, gy * ex
        light = (nx * -0.55 + ny * 0.55 + 0.63) / np.sqrt(nx * nx + ny * ny + 1)
        light = np.clip(light / 0.63, 0.25, 1.7)
        img = np.where((z > 0)[..., None], land * light[..., None], sea)
        img = np.where((lk > -5000)[..., None], np.array([70, 130, 190.0]), img)
        if len(sys.argv) > 6:
            river = np.clip((np.log10(np.maximum(fl, 1)) - 2.0) / 1.5, 0, 1) * (z > 0) * (lk < -5000)
            img = img * (1 - 0.8 * river[..., None]) + np.array([60, 120, 190.0]) * 0.8 * river[..., None]
        w = np.cos(np.radians(90 - (np.arange(H) + 0.5) / H * 180))[:, None] * np.ones((1, W)) if len(sys.argv) <= 6 else np.ones((H, W))
        print('land %.1f%%, mean height %.0f, highest %.0f, percentiles' % (100 * (w * (z > 0)).sum() / w.sum(), z[z > 0].mean(), z.max()), np.percentile(z[z > 0], [10, 50, 90, 99]).round())
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(out)
main()
