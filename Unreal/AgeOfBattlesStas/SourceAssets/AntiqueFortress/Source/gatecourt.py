"""Four placeable architectural modules. Blender coordinates in metres; the courtyard is +Y."""
from siege_props import prism

def pier(m,x,y,w,d,h):
    m.block(x,y,0,w,d,.19,'Limestone')
    m.block(x,y,.19,w-.06,d-.06,h-.73,'Ashlar')
    m.block(x,y,h-.54,w-.06,d-.06,.24,'Ashlar',-.10)
    m.block(x,y,h-.30,w+.14,d+.14,.12,'Limestone')
    m.block(x,y,h-.18,w+.08,d+.08,.08,'Ochre')
    m.block(x,y,h-.10,w+.14,d+.14,.10,'Paving')
    # Low parapet with merlons along its outer edge.
    for side in (-1,1):
        m.block(x,y+side*(d/2-.08),h,w+.14,.28,.44,'Ashlar')
        m.block(x+side*(w/2-.08),y,h,.28,d-.42,.44,'Ashlar')
    for axis,span,offset in ((0,w,d),(1,d,w)):
        count=max(3,round(span/.84))
        for i in range(count):
            if axis==1 and i in (0,count-1):
                continue
            along=(i/(count-1)-.5)*(span-.25)
            for side in (-1,1):
                px,py=(x+along,y+side*(offset/2-.08)) if axis==0 else (x+side*(offset/2-.08),y+along)
                bw,bd=(.41,.28) if axis==0 else (.28,.41)
                m.block(px,py,h+.44,bw,bd,.42,'Ashlar')
                m.block(px,py,h+.86,bw+.02,bd+.02,.07,'Limestone',.012)


def lintel(m,x,y):
    # Square-headed gateway with a flush stone header above dark timber.
    m.block(x,y,3.54,2.77,.68,.24,'Cedar')
    m.block(x,y,3.78,2.77,.74,.36,'Limestone')
    m.block(x,y,4.14,2.77,.68,.10,'Ochre')
    m.block(x,y,4.24,2.77,.77,.13,'Limestone')
    for side in (-1,1):
        for i in range(8):
            m.block(x+side*1.29,y,.435*i,.24,.68,.42,'Limestone')


def open_leaves(m,x,y):
    for side in (-1,1):
        px=x+side*1.06
        for i in range(7):
            m.block(px,y+(i+.5)*.165,.07,.095,.157,3.34,'Cedar')
        for z in (.42,1.53,2.88):
            m.block(px-side*.061,y+.56,z,.045,1.12,.09,'Iron')
        for z in (.48,2.80):
            prism(m,(px,y,z),(px,y,z+.18),.085,'Iron',8)


def shoulder_parapet(m,x,y,length,along_x):
    def block(offset,z,span,depth,h,material):
        px,py=(x+offset,y) if along_x else (x,y+offset)
        w,d=(span,depth) if along_x else (depth,span)
        m.block(px,py,z,w,d,h,material)
    block(0,4.80,length,.28,.44,'Ashlar')
    count=max(1,round(length/.81))
    for i in range(count):
        offset=((i+.5)/count-.5)*length
        block(offset,5.24,.41,.28,.42,'Ashlar')
        block(offset,5.66,.43,.30,.07,'Limestone')


def bent_gate(m):
    # Four staggered masses frame an open central court. Lower shoulders meet the wall walk.
    for x,y,w,h in ((-5.625,-5,3.75,7.36),(1.25,-5,5,7.36),
                    (-1.25,5,5,6.65),(5.625,5,3.75,6.65)):
        pier(m,x,y,w,5,h)
    for x,y,w,d in ((5.625,-5,3.75,5),(-5.625,5,3.75,5),(-6.5,0,2,5),(6.5,0,2,5)):
        m.block(x,y,0,w,d,4.70,'Ashlar')
        m.block(x,y,4.70,w,d,.10,'Paving')
    # Crenellate the exposed shoulders. Leave the two wall-walk sockets open at y=0.
    for side in (-1,1):
        shoulder_parapet(m,side*5.625,-side*7.36,3.75,True)
        shoulder_parapet(m,side*7.36,-side*4.06,6.32,False)
        shoulder_parapet(m,side*7.36,side*1.70,1.60,False)
    lintel(m,-2.5,-6.78)
    lintel(m,2.5,5.75)
    open_leaves(m,2.5,5.76)
    # Paving makes the direction change legible at tabletop distance.
    for x,y,w,d in ((-2.5,-5,2.5,5),(0,0,10.96,5),(2.5,5,2.5,5)):
        m.block(x,y,0,w,d,.06,'Paving')
    return m


def stairs(m,wood):
    width=1.84
    # The upper landing starts at the pivot so it can snap flush to the wall's inner edge.
    if wood:
        for i in range(5):
            m.block(0,.1+.20*i,4.67,width,.199,.13,'Cedar')
        for side in (-1,1):
            x=side*.77
            m.block(x,.50,4.49,.18,1,.18,'Cedar')
            prism(m,(x,.88,4.57),(x,9.79,.02),.135,'Cedar',4)
            for y in (.16,1.0,3.2,5.6,8.0):
                top=4.60-max(0,y-1)*.52
                m.block(x,y,0,.19,.19,top,'Cedar')
            for y,h in ((.42,4.14),(3.25,2.78),(5.66,1.55)):
                prism(m,(x,y+.8,h-.98),(x,y,h),.085,'Cedar',4)
        for i in range(30):
            h=(30-i)*.16
            m.block(0,1.15+.30*i,h-.12,width,.30,.12,'Cedar')
        # A low visual handrail on one side leaves the wall seam completely open.
        for y in (0.25,1,3.1,5.2,7.3,9.4):
            h=4.8-max(0,y-1)*.533333
            m.block(.82,y,h-.12,.105,.105,.99,'Cedar')
        prism(m,(.82,.20,5.64),(.82,1,5.64),.065,'Cedar',6)
        prism(m,(.82,1,5.64),(.82,9.40,1.16),.065,'Cedar',6)
    else:
        # A single side silhouette supports the entire run without seams between blocks.
        profile=[(0,0),(10,0)]
        for i in reversed(range(30)):
            h=(30-i)*.16-.07
            right=1+.30*(i+1)
            profile.extend(((right,h),(right-.30,h)))
        profile[-1]=(0,profile[-1][1])
        # Extrude along local X by rotating the X/Z profile onto the Y/Z plane.
        start=len(m.vertices)
        m.extrusion(profile,-width/2+.055,width/2-.055,'Ashlar')
        m.vertices[start:]=[(-y,x,z) for x,y,z in m.vertices[start:]]
        m.block(0,.5,4.73,width,1,.07,'Paving')
        for i in range(30):
            h=(30-i)*.16
            m.block(0,1.15+.30*i,h-.07,width,.30,.07,'Limestone')
    return m
