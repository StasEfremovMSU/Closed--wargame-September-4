"""Blender-space placements in metres. Quarter turns count from +X toward +Y."""
DIRECTIONS=((1,0),(0,1),(-1,0),(0,-1))
TOWER_FACES={'':(), 'End':(0,), 'Corner':(0,1), 'Straight':(0,2),
             'Tee':(0,1,2), 'Cross':(0,1,2,3)}
WALKS={'FortWallPlain':(48,48),'FortWall':(48,48),'FortWallDouble':(48,48),'FortWallHigh':(72,72),
       'FortWallStair':(48,72),'FortWalkBridge':(48,48),'FortWalkBridgeHigh':(72,72)}
COURT=(
    ('FortTower',-10,0,0),('FortWall',-5,0,0),('FortWallDouble',5,0,0),
    ('FortTower',10,0,0),('FortWalkBridge',10,5,90),('FortTower',10,10,0),
    ('FortWall',5,10,180),('FortWallStair',0,10,180),('FortWallHigh',-5,10,180),
    ('FortTowerHigh',-10,10,0),('FortWallStair',-10,5,90))
PROPS=(('FortSiegeTower',-5,-3.18,0),('FortRam',4,-9,160),('FortLadder',6.8,-4.12,0))


# Names and positions shared by the review scene and Blender render.
ASSEMBLY=(('FortGateBent',0,0,0),('FortWallPlain',-10,0,0),('FortWallPlain',10,0,0),
          ('FortTowerEnd',-15,0,0),('FortTowerEnd',15,0,180),
          ('FortStairStone',-10,.8,0),('FortStairWood',10,.8,0))


def fit_towers(modules):
    """Match real walk ends at tower landing height. Positions use five-metre grid centres."""
    sockets={}
    for name,x,y,yaw in modules:
        if name not in WALKS:
            continue
        dx,dy=DIRECTIONS[(yaw//90)%4]
        for sign,height in zip((-1,1),WALKS[name]):
            target=(x+5*sign*dx,y+5*sign*dy,height)
            sockets.setdefault(target,set()).add(DIRECTIONS.index((-sign*dx,-sign*dy)))
    for name,x,y,yaw in modules:
        if name in ('FortTower','FortTowerHigh'):
            needed=sockets.get((x,y,72 if name=='FortTowerHigh' else 48),set())
            for suffix,faces in TOWER_FACES.items():
                turn=next((i for i in range(4) if {(f+i)%4 for f in faces}==needed),None)
                if turn is not None:
                    yield name+suffix,x,y,turn*90
                    break
        else:
            yield name,x,y,yaw
