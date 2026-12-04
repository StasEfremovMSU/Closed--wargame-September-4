"""Four placeable architectural modules. Blender coordinates in metres; the courtyard is +Y."""
from siege_props import prism

def pier(m,x,y,w,d,h):
    m.block(x,y,0,w,d,.19,'Limestone')
    m.block(x,y,.19,w-.06,d-.06,h-.73,'Ashlar')
    m.block(x,y,h-.54,w-.06,d-.06,.24,'Ashlar',-.10)
    m.block(x,y,h-.30,w+.14,d+.14,.12,'Limestone')
    m.block(x,y,h-.18,w+.08,d+.08,.08,'Ochre')
    m.block(x,y,h-.10,w+.14,d+.14,.10,'Paving')

def battlement(m,x,y,h,length,axis):
    # All runs use the same stone sizes, including the short spans over the gates.
    count=max(1,round(length/.84))
    pitch=length/count
    horizontal=axis=='x'
    def section(along,z,span,depth,rise,material,taper=0):
        m.block(x+(along if horizontal else 0),y+(0 if horizontal else along),z,
                span if horizontal else depth,depth if horizontal else span,rise,material,taper)
    section(0,h,length,.28,.44,'Ashlar')
    for i in range(count):
        along=(i+.5-count/2)*pitch
        section(along,h+.44,.41,.28,.42,'Ashlar')
        section(along,h+.86,.43,.30,.07,'Limestone',.012)


def joined_crown(m):
    # Carry the front and rear roof walks across the two clear openings.
    for x,y,h,side in ((-2.5,-5,7.36,-1),(2.5,5,6.65,1)):
        edge=y+side*2.42
        m.block(x,y,h-.42,2.5,5,.32,'Ashlar')
        m.block(x,y,h-.10,2.5,5,.10,'Paving')
        inner_beam=-6.78 if side<0 else 5.75
        m.block(x,(edge+inner_beam)/2,4.37,2.5,abs(edge-inner_beam)+.28,.16,'Limestone')
        m.block(x,edge-side*.15,4.37,2.5,.51,h-4.67,'Ashlar')
        m.block(x,edge,h-.30,2.5,.28,.12,'Limestone')
        m.block(x,edge,h-.18,2.5,.25,.08,'Ochre')
        battlement(m,x,edge,h,2.5,'x')
        for sign,w in ((-1,3.75 if side==-1 else 5),(1,5 if side==-1 else 3.75)):
            cx=x+sign*(1.25+w/2)
            battlement(m,cx,edge,h,w,'x')
            battlement(m,cx+sign*(w/2-.08),y-side*.10,h,4.80,'y')
    # Roof the turning court. Side supports sit on the masonry, clear of the doorway below.
    for sign in (-1,1):
        m.block(sign*5.61,0,4.8,.22,5,1.56,'Ashlar')
    m.block(0,0,6.36,11.44,5,.19,'Limestone')
    m.block(0,0,6.55,11.44,5,.10,'Paving')
    for sign in (-1,1):
        battlement(m,sign*5.58,0,6.65,5,'y')
    # Close the ends of the set-backs where the roof outline changes width.
    for x,y,h,length in ((-6.61,-2.61,7.36,1.78),(4.735,-2.39,6.65,1.97),
                         (-4.735,2.39,6.65,1.97),(6.61,2.61,6.65,1.78)):
        battlement(m,x,y,h,length,'x')
    for i in range(4):
        h=6.65+(i+1)*.1775
        m.block(-2.5,-1.45-.30*i,6.65,2.0,.30,h-6.65,'Limestone')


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


def bent_gate(m):
    # Four staggered masses frame the covered turning court. Lower shoulders meet the wall walk.
    for x,y,w,h in ((-5.625,-5,3.75,7.36),(1.25,-5,5,7.36),
                    (-1.25,5,5,6.65),(5.625,5,3.75,6.65)):
        pier(m,x,y,w,5,h)
    for x,y,w,d in ((5.625,-5,3.75,5),(-5.625,5,3.75,5),(-6.5,0,2,5),(6.5,0,2,5)):
        m.block(x,y,0,w,d,4.70,'Ashlar')
        m.block(x,y,4.70,w,d,.10,'Paving')
    joined_crown(m)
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
