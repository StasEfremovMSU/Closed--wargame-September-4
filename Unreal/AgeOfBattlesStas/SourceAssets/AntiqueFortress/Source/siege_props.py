"""Silhouette meshes for the fortress scenery set."""
import math
from mathutils import Vector


def prism(m,start,end,radius,material='Cedar',sides=8):
    a,b=Vector(start),Vector(end)
    axis=(b-a).normalized()
    ref=Vector((0,0,1)) if abs(axis.z)<.8 else Vector((0,1,0))
    u=axis.cross(ref).normalized()
    v=axis.cross(u)
    ring=[radius*(math.cos(i*math.tau/sides)*u+math.sin(i*math.tau/sides)*v) for i in range(sides)]
    pts=[tuple(p+q) for p in (a,b) for q in ring]
    faces=[tuple(reversed(range(sides))),tuple(range(sides,2*sides))]
    faces.extend((i,(i+1)%sides,(i+1)%sides+sides,i+sides) for i in range(sides))
    m.solid(pts,faces,material)


def wheels(m,x,y,r):
    for sx in (-1,1):
        for sy in (-1,1):
            cx,cy=sx*x,sy*y
            for offset,thickness,rad,mat in ((0,.22,r,'Iron'),(.03,.24,r*.88,'Cedar'),(.13,.14,r*.32,'Iron')):
                mid=cx+sx*offset
                prism(m,(mid-thickness/2,cy,r),(mid+thickness/2,cy,r),rad,mat,14)
            for i in range(6):
                a=i*math.tau/6
                xx=cx+sx*.17
                prism(m,(xx,cy,r),(xx,cy+r*.75*math.sin(a),r+r*.75*math.cos(a)),r*.07,'Iron',5)


def panel(m,outline,shift,material):
    n=len(outline)
    p=[Vector(v) for v in outline]
    normal=(p[1]-p[0]).cross(p[2]-p[0])
    if normal.dot(Vector(shift))<0:
        p.reverse()
    m.solid([tuple(v) for v in p]+[tuple(v+Vector(shift)) for v in p],
            [tuple(reversed(range(n))),tuple(range(n,n*2))]+
            [(i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n)],material)


def siege_tower(m):
    wheels(m,1.30,1.10,.44)
    m.block(0,0,.60,2.50,3.04,.26,'Cedar')
    for s in (-1,1):
        for t in (-1,1):
            prism(m,(s*1.14,t*1.36,.74),(s*.91,t*1.04,7.15),.13,'Cedar',6)
        for z in (1,3.19,5.75):
            m.block(s*1.025,0,z,.18,2.55,.18,'Iron')
        # Open side bays below a short palisade, with a boarded front half.
        for i in range(6):
            y=i*.21
            m.block(s*1.05,y,.89,.12,.195,4.90,'Cedar')
        for lo,hi in ((.91,3.19),(3.36,5.75)):
            prism(m,(s*1.08,-1.27,lo),(s*1.03,1.19,hi),.10)
        for i in range(10):
            y=(i-4.5)*.24
            z=5.90
            m.block(s*.97,y,z,.14,.227,1.07+.10*math.cos(i*1.6),'Cedar')
    for z in (3.16,5.76):
        for i in range(10):
            m.block((i-4.5)*.215,0,z,.206,2.42,.16,'Cedar')
    # Irregular overlapping hide silhouettes on the front and along the leading side.
    for row in range(4):
        for col in range(3):
            x=(col-1)*.72
            z=1.02+row*1.14
            y=1.37+.039*row+.015*((row+col)%2)
            profile=[(-.39,.02),(-.21,-.13),(.03,.01),(.24,-.09),(.39,.07),(.37,1.19),(-.35,1.20)]
            shade=('Pelt','Hide','Hide','Ochre','Hide')[(row*2+col)%5]
            panel(m,[(x+dx,y,z+dz) for dx,dz in profile],(0,.045,0),shade)
            for dx in (-.23,.22):
                prism(m,(x+dx-.034,y+.053,z+.16),(x+dx+.040,y+.053,z+.20),.013,'Cedar',5)
    for s in (-1,1):
        for i in range(5):
            y=.15+i*.21
            panel(m,[(s*1.13,y-.13,2.0+.12*(i%2)),(s*1.13,y+.13,2.05),(s*1.13,y+.13,3.15),(s*1.13,y-.13,3.15)],
                  (s*.035,0,0),'Hide')
    for i in range(8):
        m.block(0,1.31+i*.214,5.77,1.52,.205,.17,'Cedar')
    for s in (-1,1):
        prism(m,(s*.82,1.04,6.83),(s*.77,2.79,5.94),.03,'Iron',5)
        prism(m,(s*.50,-1.38,.83),(s*.50,-.66,5.86),.074)
    for i in range(15):
        t=i/14
        prism(m,(-.5,-1.38+.72*t,.92+4.82*t),(.5,-1.38+.72*t,.92+4.82*t),.055)
    return m


def ram(m):
    wheels(m,.94,1.36,.37)
    m.block(0,0,.55,1.83,3.65,.21,'Cedar')
    for side in (-1,1):
        for i in range(14):
            m.block(side*.84,(i-6.5)*.254,.75,.13,.243,1.32,'Cedar')
        for y in (-1.72,0,1.72):
            m.block(side*.91,y,.68,.10,.13,1.43,'Iron')
        for i in range(9):
            y=-1.98+i*.44
            eave=1.04+.055*math.cos(i*2.7)
            panel(m,[(0,y,2.75),(side*eave,y,2.05),(side*(eave+.04),y+.21,2.0),
                     (side*eave,y+.46,2.06),(0,y+.46,2.75)],(0,0,.065),
                  ('Hide','Ochre','Hide','Hide','Pelt','Hide','Ochre','Hide','Hide')[i])
    for y in (-1.79,1.79):
        for s in (-1,1):
            prism(m,(s*.89,y,2.03),(0,y,2.66),.09)
            m.block(s*.68,y,.74,.35,.15,1.30,'Cedar')
    prism(m,(0,-2.16,1.20),(0,2.52,1.20),.235,'Cedar',10)
    # A sculpted ram's head and curled horns read at tabletop distance.
    for y,r in ((1.96,.25),(2.20,.26)):
        prism(m,(0,y,1.20),(0,y+.10,1.20),r,'Iron',10)
    shape=[(-.24,1.14),(-.23,1.42),(-.10,1.53),(.11,1.52),(.25,1.39),(.25,1.13),(.12,1.06),(-.12,1.06)]
    m.extrusion(list(reversed(shape)),2.42,2.79,'Iron')
    m.block(0,2.84,1.08,.32,.28,.22,'Iron',.045)
    for s in (-1,1):
        last=None
        for i in range(11):
            a=i*.49
            r=.22-.012*i
            v=(s*(.22+.012*i),2.58+r*math.cos(a),1.41+r*math.sin(a))
            if last:
                prism(m,last,v,.080-.004*i,'Cedar',6)
            last=v
    return m


def ladder(m):
    for s in (-1,1):
        prism(m,(s*.38,0,.012),(s*.38,1.64,6.12),.071,'Cedar',8)
    for i in range(17):
        t=(i+1)/18
        y,z=1.64*t, .04+6.08*t
        prism(m,(-.39,y,z),(.39,y,z),.053,'Cedar',8)
        if i%4==0:
            for s in (-1,1):
                prism(m,(s*.38,y-.012,z-.044),(s*.38,y+.012,z+.044),.082,'Hide',8)
    return m
