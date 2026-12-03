"""Bake four seamless, metre-scaled surfaces to colour, normal and packed ORM maps."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageFilter

ROOT = Path(__file__).resolve().parents[1] / 'Textures'
ROOT.mkdir(exist_ok=True)
N = 1024
y, x = np.indices((N, N))
rng = np.random.default_rng(413)


def noise(scale):
    # Duplicate the first row and column before resampling, then crop one period.
    coarse = rng.integers(0, 256, (scale, scale), dtype=np.uint8)
    tiled = np.tile(coarse, (3, 3))
    im = Image.fromarray(tiled).resize((3*N, 3*N), Image.Resampling.BICUBIC)
    return (np.asarray(im)[N:2*N, N:2*N].astype(float) - 128) / 128


def write(name, rgb, height, roughness, metallic=0, ao=1):
    def save(suffix, a):
        Image.fromarray(np.uint8(np.clip(a, 0, 255))).save(ROOT / f'T_{name}_{suffix}.png')
    save('Color', rgb)
    gx = np.roll(height, -1, 1) - np.roll(height, 1, 1)
    gy = np.roll(height, -1, 0) - np.roll(height, 1, 0)
    normal = np.stack((-gx, gy, np.ones_like(gx)), -1)
    normal /= np.linalg.norm(normal, axis=-1, keepdims=True)
    save('Normal', (normal*.5+.5)*255)
    save('ORM', np.stack(np.broadcast_arrays(ao+0*x, roughness, metallic+0*x), -1)*255)


fine, mid, stain = noise(192), noise(36), noise(7)
grain = rng.normal(0, 1, x.shape)
for name, base, masonry in [('Ashlar',(148,137,109),True), ('Limestone',(192,177,143),False),
                             ('Paving',(165,154,127),True)]:
    modulation = 6*stain + 4*mid + 3*fine + 1.8*grain
    joint = np.ones_like(stain)
    if masonry:
        pitch = 256 if name=='Paving' else 128
        # The boundaries repeat in both directions. Each course has irregular bond lengths.
        for r in range(N//pitch):
            cuts = np.arange(4)*256 + rng.integers(-61,62,4) + (r%2)*125
            dx = (x[r*pitch:(r+1)*pitch] - cuts[0]) % N
            cuts = np.sort((cuts-cuts[0])%N)
            idx = np.searchsorted(cuts, dx, side='right')-1
            right = np.r_[cuts[1:],N][idx]-dx
            yy = y[r*pitch:(r+1)*pitch]%pitch
            dist = np.minimum.reduce([dx-cuts[idx],right,yy,pitch-yy])
            part = np.s_[r*pitch:(r+1)*pitch,:]
            joint[part] = np.clip((dist+2*fine[part]-1)/5,0,1)
            modulation[part] += rng.uniform(-17,16,4)[idx]
    tone = np.array(base) + modulation[...,None]
    tone -= np.maximum(mid+.6*stain-.55,0)[...,None]*np.array([17,11,3])
    rgb = tone*joint[...,None] + (np.array([85,82,70])+fine[...,None]*8)*(1-joint[...,None])
    write(name,rgb,2.7*joint + .18*fine+.13*mid+.035*grain,.78+.07*fine,ao=.7+.3*joint)

grainfield = np.sin(2*np.pi*(x*47/N+.28*noise(7)+.11*mid))
tone = 9*grainfield+9*stain+4*fine+1.6*grain
write('Cedar',np.array([100,68,42])+tone[...,None], .36*grainfield+.12*fine,.64+.1*mid)
tone = 7*stain+4*fine+3*mid
oxide = np.maximum(0, mid+.4*stain-.28)
write('Iron',np.array([68,73,69])+tone[...,None]+oxide[...,None]*[52,17,-4],
      .17*fine+.12*oxide,.51+.18*oxide+.06*fine,.78-.42*oxide)
# Russet hide with mottling, pores and a broken grain visible on the larger panels.
tone=14*stain+6*mid+4*fine+1.5*grain
write('Hide',np.array([135,66,41])+tone[...,None],.21*fine+.075*grain,.76+.08*mid)
pelt=np.clip((stain+.42*mid+.12*fine-.04)*6,0,1)
fur=np.array([86,58,43])+pelt[...,None]*np.array([88,77,59])+tone[...,None]*.59
write('Pelt',fur,.20*fine+.085*grain,.88+.05*mid)
