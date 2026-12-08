"""Bake the town's metre-aligned roads, cropland and market paving to a terrain colour map."""
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw,ImageFilter
from layout import ROADS
size=2560
extent=150
rng=np.random.default_rng(8519)
def noise(res):
    small=Image.fromarray(rng.integers(0,256,(res,res),dtype=np.uint8))
    return np.asarray(small.resize((size,size),Image.Resampling.BICUBIC),dtype=np.float32)/255-.5
large=noise(19); medium=noise(104); fine=noise(650)
grain=rng.normal(0,3.0,(size,size)).astype('f')
grain+=17*medium+11*fine+21*large
pix=(np.arange(size,dtype='f')+.5)*(extent*2/size)-extent
x=pix[None,:];y=-pix[:,None]
rgb=np.empty((size,size,3),dtype='f')
for i,c in enumerate((91,105,66)):rgb[:,:,i]=c+grain+(large*19 if i==0 else -medium*6)
def pixel(point):
    a,b=point;return (round((a+extent)*size/(extent*2)),round((extent-b)*size/(extent*2)))
def polygon(points):
    im=Image.new('L',(size,size));ImageDraw.Draw(im).polygon([pixel(p) for p in points],fill=255);return im
def blend(mask,color):
    alpha=np.clip(mask,0,1)
    for i,c in enumerate(color):
        rgb[:,:,i]+=(c+grain*.64-rgb[:,:,i])*alpha
# Small irregular fields flank the eastern and western approaches.
for i,points in enumerate([[(77,-42),(84,-43),(85,-66),(73,-69)],[(94,-44),(112,-40),(117,-56),(97,-61)],
        [(-98,-27),(-75,-28),(-73,-43),(-96,-46)],[(33,11),(51,12),(56,27),(34,29)]]):
    mask=np.asarray(polygon(points).filter(ImageFilter.GaussianBlur(2)))/255
    rows=np.sin((x*(.96 if i%2 else .24)+y*(.24 if i%2 else .96))*5.2)*8
    blend(mask,[(109,96,55)[c]+rows for c in range(3)])
# Per-pixel distance to each centreline gives soft verges and worn wheel tracks.
for width,points in ROADS:
    dist=np.full((size,size),1e4,dtype='f')
    for (ax,ay),(bx,by) in zip(points,points[1:]):
        delta=(bx-ax,by-ay);t=np.clip(((x-ax)*delta[0]+(y-ay)*delta[1])/(delta[0]**2+delta[1]**2),0,1)
        np.minimum(dist,(x-ax-t*delta[0])**2+(y-ay-t*delta[1])**2,out=dist)
    np.sqrt(dist,out=dist)
    alpha=np.clip((width*.5+fine*.45+medium*.62-dist)/.52,0,1)
    tracks=np.exp(-((dist-width*.215)/.18)**2)*7
    blend(alpha,[c+tracks for c in (143,124,91)])
# Dressed cobbles in the gate court and at the market. The country lanes remain earth.
for points in [[(-31,-36),(3,-36),(6,-24),(-14,-24),(-26,-26)],
               [(-38,-2),(-7,-2),(-7,12),(-20,17),(-40,10)]]:
    mask=np.asarray(polygon(points).filter(ImageFilter.GaussianBlur(2)),dtype='f')/255
    row=np.floor(y/.38);u=((x/.75+row*.5)%1);v=(y/.38)%1
    mortar=np.minimum(np.minimum(u,1-u)*.75,np.minimum(v,1-v)*.38)<.041
    block=3*np.sin(np.floor(x/.75+row*.5)*19.31+row*7.03)-mortar*15
    blend(mask,[c+block for c in (139,132,111)])
Image.fromarray(np.uint8(np.clip(rgb,0,255))).save(Path(__file__).with_name('TownGroundColor.jpg'),quality=92,subsampling=0)
