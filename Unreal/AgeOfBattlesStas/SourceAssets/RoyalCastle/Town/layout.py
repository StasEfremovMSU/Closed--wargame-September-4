"""Castle Town. All authored coordinates are metres, Z-up, with north along +Y."""
from math import atan2, cos, degrees, radians, sin
from random import Random

OUTER = [(-65,-50), (65,-50), (65,-5), (15,-5), (15,55), (-65,55)]
INNER = [(-45,-5), (0,-5), (0,30), (-45,30)]
TOWN_GATES = {(-20,-50), (65,-30)}
KEEP_GATE = (-20,-5)
SQUARES = {(-45,-50),(5,-50),(40,-50),(40,-5),(15,20),(-10,55),(-40,55),(-65,30),(-65,0),(-65,-30)}
BARTIZANS = {(-35,-5),(-10,-5),(0,15),(-20,30),(-45,10)}
# Roads include the continuation beyond each gate and the inner courtyard.
ROADS = [
    (4.8,[(-36,-128),(-31,-102),(-17,-76),(-20,-59),(-20,-43),(-20,-32),(-21,-22),(-20,-12),(-20,4),(-23,11)]),
    (4.8,[(-54,-30),(-38,-31),(-21,-30),(-7,-28),(8,-28),(25,-30),(48,-30),(75,-30),(96,-28),(121,-14),(150,-8)]),
    (3.0,[(-51,-39),(-54,-31),(-54,-10),(-55,9),(-54,24),(-52,39),(-37,41),(-17,41),(5,40),(8,31),(8,11),(8,-3),(8,-16),(8,-28)]),
    (2.6,[(-54,-13),(-42,-13),(-32,-12),(-20,-12),(-6,-14),(8,-16),(24,-17),(40,-19),(52,-20)]),
    (2.1,[(-45,41),(-43,44),(-36,46)]),
    (2.2,[(25,-30),(28,-36),(36,-40),(50,-40)]),
    (2.0,[(90,-29),(88,-41),(88,-51),(94,-62)]),
]
# Roofs belong to their house. The church and mill include their own roofs.
LOTS = [
    ('house',-48,-39,8),('house',-36,-39,-9),('barn',-6,-41,3),
    ('house',8,-40,-8),('house',21,-40,8),('barn',47,-44,0),
    ('house',-48,-21,5),('church',-36,-19,8),('house',-8,-19,-6),
    ('house',18,-23,8),('house',32,-23,-5),('house',47,-23,4),
    ('house',-60,-3,90),('house',-59,12,83),('barn',-59,29,92),
    ('house',-38,47,3),('house',-24,48,-5),('house',-9,48,4),
    ('house',7,47,0),('house',4,24,90),('house',4,2,85),
    ('house',36,-35,-5),('mill',91,-54,8),
]

def ring(vertices, high):
    gates = {KEEP_GATE} if high else TOWN_GATES
    for i,(x,y) in enumerate(vertices):
        prev=vertices[i-1]
        nx,ny=vertices[(i+1)%len(vertices)]
        dx,dy=(nx>x)-(nx<x),(ny>y)-(ny<y)
        px,py=(prev[0]>x)-(prev[0]<x),(prev[1]>y)-(prev[1]<y)
        directions={(dx,dy),(px,py)}
        for corner in range(0,360,90):
            c,s=round(cos(radians(corner))),round(sin(radians(corner)))
            if {(-c,-s),(-s,c)}==directions:break
        else: raise ValueError(directions)
        yield ('TowerRoundHigh' if high else 'TowerRound',x,y,0,corner)
        if high and i in (0,2,3): yield ('RoofTurret',x,y,12.4,0)
        yaw=degrees(atan2(dy,dx))
        steps=(abs(nx-x)+abs(ny-y))//5
        for j in range(1,steps):
            cx,cy=x+5*j*dx,y+5*j*dy
            pos=(cx,cy)
            if pos in gates: model='FortGatehouse'
            elif not high and pos in SQUARES:model='FortTowerStraight'
            else:model='FortWallHigh' if high else 'FortWall'
            yield model,cx,cy,0,yaw
            if high and pos in BARTIZANS:
                yield 'WallBartizan',cx+.8*dy,cy-.8*dx,7.2,yaw

def height(x,y):
    # The town and its approaches remain level. Soft hills rise beyond the walls.
    t=max(0,min(1,max((abs(x)-78)/72,(abs(y)-64)/65)))
    far=min(1,max(0,(max(abs(x),abs(y))-126)/220))
    return (t*t*(3.8+3.0*sin(x*.044+y*.018)+2.5*cos(y*.065-x*.011))
            +far*(28+21*sin(.009*x+.002*y)+16*cos(.012*y-.004*x)))

def plantings():
    rng=Random(8519)
    for x,y in [(-58,45),(-30,36),(5,34),(-42,-25),(39,-12),(53,-36),(-47,-45),(-56,-9),(-36,23),(-7,22)]:
        yield 'WoodEdgeSparse',x,y,rng.randrange(360),rng.uniform(.62,.85)
    for x,y in [(26,-12),(34,-12),(43,-12),(51,-12),(55,-18),(-10,6),(-10,17)]:
        yield 'HazelShrub',x,y,rng.randrange(360),rng.uniform(1,1.55)
    for cx,cy,n in [(-86,35,13),(-81,-72,9),(-37,80,15),(35,75,18),
                     (68,31,9),(103,8,12),(110,-75,8),(-105,-7,10),(22,-84,6),(-128,87,9),(64,119,15),(-12,140,12),(131,57,9),(-122,-58,10)]:
        for i in range(n):
            x,y=cx+rng.uniform(-12,12),cy+rng.uniform(-9,9)
            yield ('WoodEdgeDense' if i%3 else 'WoodEdgeSparse'),x,y,rng.randrange(360),rng.uniform(.68,1.15)
