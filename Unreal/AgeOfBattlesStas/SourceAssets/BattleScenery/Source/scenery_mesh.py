"""Low-poly modelling primitives. Coordinates are in metres, Z up."""
import math
import random

import bpy
from mathutils import Vector

from surface_library import SURFACES, SWATCHES, surface_for

KEYS=list(SWATCHES)
TAU=2*math.pi

class Mesh:
    def __init__(self):
        self.verts=[]
        self.faces=[]
        self.colors=[]
        self.grain=[]

    def solid(self, points, faces, colors, grain=None):
        start=len(self.verts)
        self.verts.extend(tuple(v) for v in points)
        origin=Vector(points[0])
        offset=(origin.x*.317+origin.y*.73+origin.z*.51) % 1
        for i, face in enumerate(faces):
            self.grain.append((grain,offset))
            self.faces.append(tuple(start+k for k in face))
            self.colors.append(colors if isinstance(colors,str) else colors[i%len(colors)])

    def box(self, center, size, color, angle=0):
        x,y,z=center
        a,b,c=(v/2 for v in size)
        co,si=math.cos(angle),math.sin(angle)
        ring=[(-a,-b),(a,-b),(a,b),(-a,b)]
        pts=[(x+u*co-v*si,y+u*si+v*co,z+w) for w in (-c,c) for u,v in ring]
        longest=max(range(3),key=lambda i:size[i])
        grain=(Vector((co,si,0)),Vector((-si,co,0)),Vector((0,0,1)))[longest]
        self.solid(pts,[(3,2,1,0),(4,5,6,7),(0,1,5,4),(1,2,6,5),(2,3,7,6),(3,0,4,7)],color,grain)

    def post(self,start,end,r1,r2,color,n=6):
        a,b=Vector(start),Vector(end)
        axis=(b-a).normalized()
        u=axis.cross(Vector((0,0,1)) if abs(axis.z)<.88 else Vector((0,1,0))).normalized()
        v=axis.cross(u)
        pts=[p+rad*(u*math.cos(TAU*i/n)+v*math.sin(TAU*i/n)) for p,rad in ((a,r1),(b,r2)) for i in range(n)]
        faces=[tuple(reversed(range(n))),tuple(range(n,2*n))]
        faces.extend((i,(i+1)%n,n+(i+1)%n,n+i) for i in range(n))
        self.solid(pts,faces,color,axis)

    def blob(self,center,extent,seed,colors,n=7):
        """Irregular faceted ellipsoid with low skirt and offset shoulder."""
        rng=random.Random(seed)
        x,y,z=center
        a,b,c=extent
        pts=[(x,y,z-c)]
        faces=[]; shades=[]
        for layer,(dz,rad) in enumerate(((-.55,.80),(.05,1),(.62,.72))):
            for i in range(n):
                theta=TAU*(i+.22*(layer%2))/n
                rr=rad*rng.uniform(.85,1.08)
                pts.append((x+a*rr*math.cos(theta),y+b*rr*math.sin(theta),z+c*(dz+rng.uniform(-.11,.11))))
        pts.append((x+.10*a,y-.08*b,z+c))
        for i in range(n):
            j=(i+1)%n
            faces.append((0,1+j,1+i)); shades.append(colors[0])
            for layer in (0,1):
                p=1+layer*n
                faces.extend(((p+i,p+j,p+n+i),(p+j,p+n+j,p+n+i)))
                shades.extend((colors[min(layer,len(colors)-1)],rng.choice(colors)))
            faces.append((1+2*n+i,1+2*n+j,len(pts)-1)); shades.append(rng.choice(colors[-2:]))
        self.solid(pts,faces,shades)

    def strip(self, xs, profiles, bands):
        """Sweep Y/Z cross sections, ordered from negative to positive Y."""
        n=len(profiles[0]); pts=[]; faces=[]; shades=[]
        for x,profile in zip(xs,profiles):
            pts.extend((x,y,z) for y,z in profile)
        for col in range(len(xs)-1):
            for k,color in enumerate(bands):
                a=col*n+k
                faces.extend(((a,a+n,a+1),(a+n,a+n+1,a+1))); shades.extend((color,color))
        # Close only the exposed space above the common base so the ends render from either side.
        base=min(z for p in profiles for _,z in p)-.03
        for ix in (0,len(xs)-1):
            for k in range(n-1):
                p,q=pts[ix*n+k],pts[ix*n+k+1]
                start=len(pts)
                pts.extend([p,q,(q[0],q[1],base),(p[0],p[1],base)])
                face=(start,start+1,start+2,start+3)
                faces.append(tuple(reversed(face)) if ix else face); shades.append(bands[k])
        self.solid(pts,faces,shades)

    def object(self,name,materials):
        data=bpy.data.meshes.new(name)
        data.from_pydata(self.verts,[],self.faces)
        data.update()
        surface_uv=data.uv_layers.new(name='SurfaceUV')
        tint_uv=data.uv_layers.new(name='FieldPalette')
        surface_uv=data.uv_layers['SurfaceUV']
        slots={}
        for poly,swatch,(grain,offset) in zip(data.polygons,self.colors,self.grain):
            family=surface_for(name,swatch)
            if family not in slots:
                slots[family]=len(data.materials)
                data.materials.append(materials[family])
            poly.material_index=slots[family]
            normal=poly.normal
            if abs(normal.z)>.65:
                u,v=Vector((1,0,0)),Vector((0,1,0))
            else:
                u=Vector((0,0,1)).cross(normal).normalized()
                v=Vector((0,0,1))
            if grain is not None and family in ('Timber','Bark'):
                along=grain-normal*grain.dot(normal)
                if along.length>.12:
                    u=along.normalized()
                    v=normal.cross(u).normalized()
            else:
                offset=0
            repeat=SURFACES[family][2]
            i=KEYS.index(swatch)
            for loop in poly.loop_indices:
                pos=data.vertices[data.loops[loop].vertex_index].co
                surface_uv.data[loop].uv=(u.dot(pos)/repeat+offset,v.dot(pos)/repeat+offset*.57)
                tint_uv.data[loop].uv=((i%8+.5)/8,(i//8+.5)/8)
        data.uv_layers.active_index=0
        surface_uv.active_render=True
        obj=bpy.data.objects.new(name,data)
        bpy.context.collection.objects.link(obj)
        return obj
