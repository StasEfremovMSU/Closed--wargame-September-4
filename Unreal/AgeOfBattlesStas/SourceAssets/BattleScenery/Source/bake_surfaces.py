"""Bake seamless colour, tangent-normal (OpenGL) and AO/roughness/metal textures."""
from pathlib import Path
import numpy as np
from PIL import Image
from surface_library import ROOT, TILES, SWATCHES, SURFACES

SIZE = 512
axis = (np.arange(SIZE) + .5) / SIZE
x, y = np.meshgrid(axis, axis)
rng = np.random.default_rng(86401)

def noise(cols, rows=None):
    rows = rows or cols
    grid = rng.uniform(-1, 1, (rows, cols))
    gx, gy = x*cols, y*rows
    ix, iy = gx.astype(int), gy.astype(int)
    fx, fy = gx-ix, gy-iy
    fx, fy = fx*fx*(3-2*fx), fy*fy*(3-2*fy)
    upper = grid[iy,ix]*(1-fx) + grid[iy,(ix+1)%cols]*fx
    lower = grid[(iy+1)%rows,ix]*(1-fx) + grid[(iy+1)%rows,(ix+1)%cols]*fx
    return upper*(1-fy)+lower*fy

def courses(cols,rows,bevel,warp):
    row = np.floor(y*rows+warp).astype(int)
    u = x*cols + (row%2)*.5 + warp
    v = (y*rows+warp) % 1
    distance = np.minimum(np.minimum(u%1,1-u%1), np.minimum(v,1-v)*cols/rows)
    face = np.clip(distance/bevel,0,1)
    marks = rng.uniform(-1,1,(rows,cols))[row%rows,np.floor(u).astype(int)%cols]
    return face*face*(3-2*face), marks, v

def read_ref(name):
    return Image.open(ROOT/'Source'/'References'/name).convert('RGB')

def blended_wrap(values):
    # Overlap opposing margins while retaining the original dry grass in the centre.
    for dim in (0,1):
        a = np.swapaxes(values,0,dim).copy()
        n = len(a)//8
        w = np.linspace(.5,0,n)[:,None]
        lo, hi = a[:n].copy(), a[-n:][::-1].copy()
        a[:n], a[-n:] = lo*(1-w)+hi*w,(hi*(1-w)+lo*w)[::-1]
        values = np.swapaxes(a,0,dim)
    return values

def photo_detail():
    im = read_ref('T_Survey_DryGrassDetail.png').resize((SIZE,SIZE), Image.Resampling.LANCZOS)
    lum = np.asarray(im.convert('L'),dtype=float)
    return blended_wrap(np.clip((lum-lum.mean())/lum.std(),-3,3))

def rgb(code):
    return np.array(tuple(bytes.fromhex(code)),dtype=float)

def png(filename, values):
    Image.fromarray(np.uint8(np.clip(values,0,255)+.5)).save(TILES/filename)

def main():
    TILES.mkdir(parents=True,exist_ok=True)
    grass = photo_detail()
    palette = np.full((128,128,3),255,dtype='uint8')
    for i,(_,tint) in enumerate(SWATCHES.values()):
        row,col=7-i//8,i%8
        palette[row*16:(row+1)*16,col*16:(col+1)*16]=rgb(tint)
    Image.fromarray(palette).save(ROOT/'Models'/'T_FieldPalette.png')
    survey = read_ref('T_Survey_Poltava_Albedo.png')
    # A continuous patch of local meadow gives large variation without shrinking entire fields onto a prop.
    patch = survey.crop((585,370,841,626)).resize((256,256)).convert('L')
    macro = blended_wrap(np.asarray(patch,dtype=float))
    contrast=np.clip((macro-macro.mean())/39,-1.2,1.2)
    modulation=np.array([.78,.73,.60])+contrast[:,:,None]*np.array([.28,.19,.12])
    png('T_Field_Macro.png',np.clip(modulation,.25,1)*255)
    for name,(shadow,light,_,_) in SURFACES.items():
        broad,medium,fine,grain = noise(5),noise(19),noise(83),noise(251)
        t = .53+.17*broad+.14*medium+.11*fine
        height = .25*medium+.14*fine+.06*grain
        rough,metal,strength = .84,0,2.1
        cavity=np.zeros_like(x)
        if name == 'Turf':
            t = .49+.19*grass+.12*broad+.07*medium
            height=.19*grass+.1*fine
            rough=.9; strength=.85
        elif name in ('Earth','Sand'):
            pebbles=np.maximum(0,(noise(101)+.26*grain-.50)*2.1)
            t+=.14*pebbles+.09*grain
            height+=pebbles*.36
            cavity=np.maximum(-fine-.3,0)*.20
            if name=='Sand':
                waves=np.sin(2*np.pi*(y*12+.35*broad+.08*medium))
                t+=.065*waves; height+=.15*waves; strength=1.15
        elif name in ('Timber','Bark'):
            distort=.11*noise(4,8)+.045*noise(9,17)
            fibre=np.sin(2*np.pi*(y*72+4.8*distort+.16*np.sin(2*np.pi*x)))
            drift=noise(6,76)
            t=.59+.19*drift+.11*fibre+.16*noise(3,31)+.06*grain
            height=.22*drift+.12*fibre+.055*grain
            if name=='Timber':
                # Knots follow the plank axis. Distances wrap continuously across the tile.
                for cx,cy in ((.21,.17),(.73,.65),(.49,.85)):
                    dx=(x-cx+.5)%1-.5;dy=(y-cy+.5)%1-.5
                    radius=(dx**2/.13**2 + dy**2/.031**2)**.5
                    rings=np.exp(-radius**2*1.1)*np.cos(radius*20)
                    t+=rings*.29-np.exp(-radius**2*12)*.37
                    height+=rings*.11
                rough=.79; strength=1.15
            else:
                cracks=np.maximum(0,.35-drift-.34*fibre)
                t-=.24*cracks; height-=.25*cracks
        elif name in ('Brick','Masonry','Tile','Slate'):
            cols,rows={'Brick':(5,12),'Masonry':(4,8),'Tile':(9,8),'Slate':(6,9)}[name]
            warp=(.074 if name=='Masonry' else .021)*medium+.008*fine
            face,marks,v=courses(cols,rows,.08 if name=='Masonry' else .055,warp)
            t=.49+.16*marks+.12*broad+.11*medium+.07*fine
            height=.08*medium+.07*fine+.58*face
            if name in ('Brick','Masonry'):
                t = t*face+(.66+.09*grain)*(1-face)
                cavity=(1-face)*.18
            else:
                course=np.cos(2*np.pi*(x*cols+warp))
                t+=.085*course-.23*(1-face)+.12*(v-.5)
                height+=.35*(v-.5)+(.34 if name=='Tile' else .065)*course
                cavity=(1-face)*.23
            rough=.69 if name in ('Tile','Slate') else .87
        elif name=='Stone':
            seam=np.abs(np.sin(2*np.pi*(3*y+x+.35*broad+.18*medium)))
            vein=np.maximum(0,.18-seam)*3.1
            t+=vein*.22+.09*grain
            height+=.18*vein
        elif name=='Plaster':
            t=.59+.16*broad+.12*medium+.10*fine+.075*grain
            height=.12*fine+.055*grain
        elif name=='Canopy':
            clusters=np.maximum(0,noise(45)+.25*fine)
            t=.53+.19*broad+.18*medium+.19*clusters+.04*grain
            height=.18*clusters+.12*medium
            strength=1.2
        elif name=='Water':
            # Wind patches interrupt directional wavelets and keep grazing reflections broad.
            envelope=np.clip(.43+.48*broad+.30*medium,.05,.97)
            ripple=np.sin(2*np.pi*(y*8+x*2+.72*noise(4,5)+.22*medium))
            chop=np.sin(2*np.pi*(y*5-x*3+.69*noise(4,6)))
            t=.43+.19*broad+.10*medium+.10*ripple*envelope
            height=(.40*ripple+.22*chop)*envelope+.10*medium
            rough=.51; strength=1.15
        elif name=='Frost':
            t=.64+.14*broad+.09*medium+.06*fine
            height=.25*broad+.13*medium+.03*grain
            rough=.47
        elif name=='Iron':
            t=.54+.15*broad+.11*noise(6,113)+.12*fine
            rough=.43;metal=.9
        elif name=='Cloth':
            t=.61+.055*np.cos(2*np.pi*x*110)+.055*np.cos(2*np.pi*y*130)+.09*broad
            height=.18*t;strength=.7
        elif name=='Glass':
            t=.54+.09*broad+.04*medium
            height=.03*broad;rough=.19
        t=np.clip(t,0,1)
        prefix='T_Field_'+name
        png(prefix+'_C.png',rgb(shadow)+(rgb(light)-rgb(shadow))*t[:,:,None])
        dx=(np.roll(height,-1,1)-np.roll(height,1,1))*.5
        dy=(np.roll(height,-1,0)-np.roll(height,1,0))*.5
        normal=np.stack((-dx*strength,dy*strength,np.ones_like(x)),axis=2)
        normal/=np.linalg.norm(normal,axis=2,keepdims=True)
        png(prefix+'_N.png',(normal*.5+.5)*255)
        packed=np.stack((np.clip(1-cavity,0,1),np.clip(rough-.09*(t-.5)+.035*fine,.1,1),np.full_like(x,metal)),axis=2)
        png(prefix+'_ORM.png',packed*255)
    print(f'Baked {len(SURFACES)} tileable surface sets at {SIZE}px')
if __name__=='__main__':
    main()
