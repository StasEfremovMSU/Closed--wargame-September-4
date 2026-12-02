"""Individual modular field pieces. Each returns one mesh at its local pivot."""
from math import cos, sin, pi
import random

from scenery_mesh import Mesh, TAU

def bank(kind):
    m=Mesh()
    profile=[(-2.2,0),(-1.35,.72),(-.58,1.55),(.40,1.58),(1.2,.9),(2.2,0)]
    xs=[-3,-1.5,0,1.5,3]
    if kind=='Corner':
        # Square mitre: both end profiles match the standard segment exactly.
        sections=[[(-t,-3,z) for t,z in profile],[(-t,t,z) for t,z in profile],[(3,t,z) for t,z in profile]]
        pts=sum(sections,[]); faces=[]; colors=[]
        for j in (0,1):
            for i,c in enumerate(('soil','clay','sod','shadegrass','soil')):
                a=j*6+i
                faces.extend(((a,a+6,a+1),(a+6,a+7,a+1))); colors.extend((c,c))
        m.solid(pts,faces,colors)
    else:
        prof=[]
        for i,x in enumerate(xs):
            f=(1-i*.22) if kind=='End' else 1
            d=0 if i in (0,4) else .08*sin(i*1.6)
            prof.append([(y*(.55+.45*f),z*f+(d if z>.1 else 0)) for y,z in profile])
        m.strip(xs,prof,['soil','clay','sod','shadegrass','soil'])
        for i in range(3):
            x=-1.85+1.4*i; f=(1-(x+3)/6*.88) if kind=='End' else 1
            m.blob((x,-1.67*(.55+.45*f),.36*f),(.28,.11,.14),19+i,['soil','darksoil','clay'],5)
        if kind=='Straight':
            for j,(y,z) in enumerate(((-1.91,.29),(-1.70,.47),(-1.50,.65))):
                cut=-.55+.47*j
                for left,right in ((-2.96,cut-.025),(cut+.025,2.96)):
                    m.post((left,y,z),(right,y,z+.035),.11,.104,'wood' if j==1 else 'bark',7)
            for x in (-2.30,.55,2.43):
                m.post((x,-2.07,.08),(x+.025,-1.37,.94),.085,.075,'woodlight',6)
    return m

def shore(style):
    m=Mesh()
    if style=='DitchEnd':
        section=[(-2,0),(-1.35,.06),(-.56,-.52),(.36,-.62),(1.16,-.10),(1.8,0)]
        factor=(1,.76,.34,0)
        m.strip([-2,-.65,.8,2], [[(y,z*f) for y,z in section] for f in factor],
                ['sod','soil','darksoil','soil','sod'])
        return m
    profiles={
        'Ditch':[(-2,0),(-1.35,.06),(-.56,-.52),(.36,-.62),(1.16,-.10),(1.8,0)],
        'Ford':[(-2.7,-.14),(-1.5,-.05),(-.4,.05),(.8,.19),(1.9,.26),(2.7,.32)],
        'Bluff':[(-2.4,-.14),(-1.55,.10),(-1.05,1.27),(-.75,1.55),(.5,1.63),(2.1,1.64)],
        'Sandbar':[(-3,-.13),(-2,.04),(-.8,.26),(.5,.32),(1.7,.18),(3,-.10)],
        'Snowbank':[(-2.4,-.02),(-1.5,.04),(-.8,.34),(.25,.55),(1.3,.51),(2,.32)],
        'LowBank':[(-2,-.12),(-1.3,.02),(-.6,.3),(.25,.61),(1.2,.64),(2,.62)]}
    bands={'Ditch':['sod','soil','darksoil','soil','sod'],'Ford':['gravel','gravel','sand','chalk','sod'],
           'Bluff':['gravel','clay','soil','sod','meadow'],'Sandbar':['sand','sand','chalk','sand','gravel'],
           'Snowbank':['ice','snow','snow','snow','snow'],'LowBank':['gravel','soil','clay','sod','meadow']}
    p=profiles[style]
    m.strip([-3,-1.6,0,1.45,3],[[(y+(sin(i*2+k)*.16 if i in (1,2,3) else 0),z) for k,(y,z) in enumerate(p)] for i in range(5)],bands[style])
    if style in ('Ford','Sandbar','LowBank'):
        for i in range(6):
            rng=random.Random(i+34)
            m.blob((rng.uniform(-2.8,2.8),rng.uniform(-1.8,-1.4),.02),(.22,.15,.095),i,['gravel','rocklight'],5)
    return m

def bridge(part):
    m=Mesh()
    if part=='Support':
        for y in (-1.6,1.6):
            m.post((0,y,-1.55),(0,y,.82),.19,.17,'wood',7)
        m.box((0,0,.69),(.38,4,.28),'woodlight')
        m.post((0,-1.55,-.95),(0,1.54,.56),.10,.10,'bark',5)
        return m
    if part=='Approach':
        m.strip([-2,2],[[(-1.9,.03),(1.9,.03)],[(-1.9,1.0),(1.9,1.0)]],['wood'])
        for i in range(13):
            x=-1.84+i*.303
            m.box((x,0,.06+(x+2)*.2425),(.292,3.8,.075),('wood','woodlight','wood')[i%3])
        return m
    for y in (-1.48,1.48):
        m.box((0,y,.72),(4,.28,.45),'bark')
        for x in (-1.84,1.84):
            m.post((x,y*1.20,.74),(x,y*1.20,1.98),.085,.08,'wood',6)
        m.post((-1.94,y*1.20,1.85),(1.94,y*1.20,1.85),.07,.075,'woodlight',6)
    for i in range(17):
        m.box((-2+(i+.5)*4/17,0,.96),(4/17-.013,3.85+.05*cos(i),.13),('woodlight','wood','woodlight','ochre')[i%4])
    return m

def wall(part):
    m=Mesh()
    if part=='Corner':
        for center,size,c in [((0,-.875,1.1),(.48,2.25,2.2),'plaster'),
                              ((1.12,0,1.1),(1.76,.48,2.2),'plaster'),
                              ((0,-.85,2.2),(.63,2.31,.17),'redtile'),
                              ((1.155,0,2.2),(1.69,.63,.17),'redtile'),
                              ((0,-.865,.21),(.54,2.27,.42),'stone'),
                              ((1.135,0,.21),(1.73,.54,.42),'stone')]:
            m.box(center,size,c)
        return m
    if part=='Rail':
        for x in (-1.82,0,1.82):
            m.post((x,0,0),(x+.04,.02,1.62),.095,.075,'wood',5)
        for z in (.52,1.13):
            m.post((-2,-.06,z),(2,-.06,z+.05),.073,.07,'woodlight',6)
        return m
    if part=='Pier':
        m.box((0,0,1.18),(.66,.68,2.36),'plaster')
        m.box((0,0,2.39),(.8,.81,.19),'cutstone')
        m.box((0,0,.18),(.78,.78,.36),'stone')
        return m
    height=2.2
    if part=='Breach':
        contour=[(-2,0),(2,0),(2,.28),(1.46,.33),(1.46,.73),(.77,.78),(.63,1.20),(.13,1.25),(0,1.66),(-.52,1.7),(-.68,2.2),(-2,2.2)]
        pts=[(x,y,z) for y in (-.26,.26) for x,z in contour]; n=len(contour)
        m.solid(pts,[tuple(range(n)),tuple(reversed(range(n,2*n)))]+[(i,n+i,n+(i+1)%n,(i+1)%n) for i in range(n)],['plaster','plaster']+['stone']*n)
        for i in range(4):m.blob((1.45+i*.25,-.28+.28*sin(i),.12),(.25,.20,.14),i,['stone','rocklight'],5)
    else:
        m.box((0,0,height/2),(4,.48,height),'plaster')
        m.box((0,0,height),(4,.63,.17),'redtile')
        m.box((0,0,.21),(4,.54,.42),'stone')
        for i in range(6):
            m.box((-1.64+i*.59,-.249,.43+.14*(i%2)),(.39,.025,.10),'brick')
    return m

def gable(m,x,y,z,w,d,rise,col):
    # Ridge runs along X. Ends and roof planes use separate swatches.
    pts=[(x+i*w/2,y+j,z+k) for i in (-1,1) for j,k in ((-d/2,0),(d/2,0),(0,rise))]
    m.solid(pts,[(2,1,0),(3,4,5),(0,1,4,3),(1,2,5,4),(2,0,3,5)],['wood','wood','wood',col,col])

def building(kind):
    m=Mesh(); barn=kind=='Barn'; w,d,h=(8,4.7,2.95) if barn else (6.2,4.45,3.65)
    m.box((0,0,h/2),(w,d,h),'wood' if barn else 'plaster')
    m.box((0,0,.21),(w+.11,d+.1,.42),'rockdark')
    for side in (-1,1):
        y=side*(d/2+.033)
        m.box((0,y,.98),(2.6 if barn else .95,.085,1.96),'deep')
        m.box((0,y+side*.045,.93),(2.38 if barn else .77,.06,1.79),'doorwood')
        if barn:
            m.box((0,y+side*.09,1.0),(.07,.08,1.9),'woodlight')
            for sg in (-1,1):m.post((sg*1.07,y+side*.1,.18),(.08*sg,y+side*.1,1.75),.057,.057,'woodlight',4)
        else:
            for x in (-2.0,2.0):
                m.box((x,y,1.7),(1.0,.085,1.1),'deep')
                m.box((x,y+side*.045,1.71),(.75,.06,.87),'glass')
                m.box((x,y+side*.08,1.71),(.07,.05,.95),'trimwood')
                m.box((x,y+side*.06,1.11),(1.12,.16,.12),'cutstone')
    return m

def roof(style):
    m=Mesh(); w,d=8.46,5.15
    if style=='Hipped':
        pts=[(-w/2,-d/2,0),(w/2,-d/2,0),(w/2,d/2,0),(-w/2,d/2,0),(-w*.26,0,2.07),(w*.26,0,2.07)]
        m.solid(pts,[(3,2,1,0),(0,1,5,4),(1,2,5),(2,3,4,5),(3,0,4)],
                ['wood','slate','roofdark','slate','roofdark'])
        m.box((0,0,2.07),(w*.53,.15,.13),'rockdark')
    else:
        tile=style=='Tile'
        gable(m,0,0,0,w,d,1.72,'redtile' if tile else 'roofdark')
        m.box((0,0,1.73),(w+.04,.17,.13),'rooflight' if tile else 'slate')
        if tile:
            m.box((2.12,.35,1.81),(.53,.58,1.44),'brick')
            m.box((2.12,.35,2.52),(.65,.70,.14),'cutstone')
    return m

def gate():
    m=Mesh()
    for x in (-2.15,2.15):
        m.box((x,0,1.32),(.62,.67,2.64),'brick')
        m.box((x,0,2.68),(.78,.78,.16),'cutstone')
        # Open gate leaves extending along the sides keep the entrance visible.
        m.box((x,.97,.99),(.10,1.84,1.7),'wood')
        for z in (.45,1.54):m.box((x+.08,.97,z),(.14,1.85,.13),'woodlight')
    return m

def bush(m,x,y,z,scale,seed):
    rng=random.Random(seed)
    for i in range(4):
        m.blob((x+rng.uniform(-.45,.45)*scale,y+rng.uniform(-.32,.32)*scale,z+(.48+.13*i)*scale),
               ((.62+.04*i)*scale,.57*scale,.49*scale),seed*11+i,['leafdark','leaf','leaflight'],6)

def hedge(length,seed):
    m=Mesh(); count=round(length/1.35)
    for i in range(count):
        x=length*((i+.5)/count-.5); h=.95+.26*sin(i+seed)
        m.post((x,0,0),(x,.03,.77*h),.11,.07,'bark',5)
        bush(m,x,0,.15,h,seed+i)
    return m

def tree(m,x,y,s,seed):
    rng=random.Random(seed); hx=x+.19*s; hy=y-.13*s
    m.post((x,y,0),(hx,hy,3.65*s),.27*s,.14*s,'bark',7)
    for i in range(5):
        a=i*TAU/5+rng.uniform(-.3,.3); reach=(1.12 if i<4 else .35)*s
        xy=(hx+cos(a)*reach,hy+sin(a)*reach)
        m.post((hx,hy,(2.25+i*.12)*s),(xy[0],xy[1],(3.55+i*.24)*s),.105*s,.055*s,'bark',5)
        m.blob((xy[0],xy[1],(3.85+i*.25)*s),(1.49*s,1.42*s,(1.25+.07*i)*s),seed*13+i,['leafdark','leaf','leaflight'],7)

def grove(kind):
    m=Mesh()
    layouts={'Dense':[(-3,-.4,.92),(-1.65,1.35,1.17),(.65,-.45,1.06),(2.9,.85,.96)],
             'Sparse':[(-2.5,.65,.76),(1.9,-.45,1.12)],'Opening':[(-3.3,.35,.84),(3.3,1.15,.85)]}
    for i,(x,y,s) in enumerate(layouts[kind]):
        tree(m,x,y,s,27+i*3)
        bush(m,x-1,y-.75,0,.8,53+i)
    return m

def cliff(kind):
    m=Mesh()
    if kind=='Scree':
        rng=random.Random(67)
        for i in range(16):
            s=rng.uniform(.16,.59)
            m.blob((rng.uniform(-2.2,2.2),rng.uniform(-1.65,1.65),.37*s),(1.4*s,s,.7*s),i,['rockdark','stone','rocklight'],5)
        return m
    n=8; turn=kind=='Corner'; pts=[]
    ring=[(-3.2,-1.4),(-1.1,-1.8),(1.5,-1.75),(3.2,-1),(3.25,.85),(1.8,1.65),(-.9,1.68),(-3.15,.95)]
    for level,(shrink,z) in enumerate(((1,0),(.99,1.3),(.87,1.68),(.89,3.45),(.74,4.28))):
        for i,(x,y) in enumerate(ring):
            pts.append(((x*shrink+(.62*y if turn else 0)),y*shrink+(x*.27 if turn else 0),z+(0 if level==0 else .16*sin(1.7*i+level*.4))+(max(0,x)*.26 if turn and level>1 else 0)))
    faces=[tuple(reversed(range(n)))]; shades=['rockdark']
    for j,c in enumerate(('rockdark','stone','rocklight','stone')):
        for i in range(n):
            a=j*n+i;b=j*n+(i+1)%n
            faces.extend(((a,b,a+n),(b,b+n,a+n)));shades.extend((c,('stone' if i%3==0 else c)))
    faces.append(tuple(range(4*n,5*n))); shades.append('rocklight')
    m.solid(pts,faces,shades);return m

def reeds():
    m=Mesh();rng=random.Random(94)
    for i in range(36):
        x,y=rng.uniform(-.98,.98),rng.uniform(-.67,.67); h=rng.uniform(.43,1.28); bend=rng.uniform(-.26,.26)
        m.solid([(x-.04,y,0),(x+.045,y,0),(x+.055+bend*.55,y+.06,h*.62),(x+bend,y+.14,h)],
                [(0,1,2),(0,2,3),(2,1,0),(3,2,0)],rng.choice(['reed','sod','lightgrass']))
        if i%5==0:m.post((x,y,0),(x+bend*.4,y,h*1.04),.025,.018,'reed',5)
    return m

def ridge(saddle):
    m=Mesh();xs=[-15,-10,-5,0,5,10,15]
    heights=[.4,2.9,4.1,2.7,3.5,2.2,.4] if saddle else [.25,2.1,3.2,3.9,3.65,2.5,.3]
    profiles=[[(y,z*h) for y,z in ((-7,0),(-4.3,.24),(-1,.85),(1,.99),(3.6,.70),(7,0))] for h in heights]
    m.strip(xs,profiles,['meadow','shadegrass','meadow','sod','shadegrass'])
    return m

def landmark(kind):
    m=Mesh()
    if kind=='Windmill':
        m.post((0,0,0),(0,0,1.25),1.75,1.45,'stone',8)
        m.box((0,0,3.05),(3.25,2.82,3.8),'wood')
        for x in (-1.4,1.4):m.box((x,-1.43,3.05),(.17,.13,3.7),'bark')
        gable(m,0,0,4.94,3.58,3.22,1.30,'roofdark')
        for i in range(4):
            a=pi*.17+i*pi/2
            def vane(rad,side,y):return (rad*cos(a)-side*sin(a),y,3.92+rad*sin(a)+side*cos(a))
            m.post(vane(0,0,-1.85),vane(4.05,0,-1.85),.105,.075,'woodlight',6)
            m.solid([vane(r,w,-1.87) for r,w in ((1.38,.03),(4.03,.03),(4.03,.63),(1.38,.32))],
                    [(0,1,2,3),(3,2,1,0)],'linen')
            for r in (1.55,2.1,2.65,3.2,3.75):m.post(vane(r,0,-1.91),vane(r,.45,-1.91),.035,.035,'bark',5)
        m.post((0,-1.98,3.92),(0,-1.45,3.92),.22,.25,'iron',8)
    elif kind=='Church':
        m.box((1.15,0,1.52),(5.5,3.45,3.04),'plaster');gable(m,1.15,0,3.02,5.86,3.84,1.67,'slate')
        m.box((-2.52,0,2.78),(2.05,2.20,5.56),'stone')
        m.post((-2.52,0,5.53),(-2.52,0,8.35),1.69,.035,'roofdark',4)
        for x in (-.2,1.3,2.8):m.box((x,-1.738,1.77),(.48,.08,1.24),'deep')
    else:
        m.post((0,0,0),(0,0,5.9),1.86,1.62,'stone',8)
        m.post((0,0,5.80),(0,0,6.12),1.79,1.83,'rocklight',8)
        m.post((0,0,6.10),(0,0,8.58),2.02,.08,'slate',8)
        for a in range(4):
            q=a*pi/2
            m.box((1.53*cos(q),1.53*sin(q),4.63),(.14,.46,1.06),'deep',q)
    return m

def field_details():
    models = {}

    # Each branch forks from the same stool. Vary reach and leaf masses to leave
    # gaps under the canopy and distinguish the silhouettes at officer height.
    for name, count, radius, height, seed in (
        ('HazelShrub', 7, .69, 1.26, 73),
        ('DryThorn', 8, .83, .67, 87),
        ('BankWillow', 6, .54, 1.04, 94),
    ):
        m = Mesh()
        rng = random.Random(seed)
        for i in range(count):
            angle = TAU * i / count + rng.uniform(-.24, .24)
            reach = radius * rng.uniform(.37, 1.12)
            dx, dy = cos(angle), sin(angle)
            top = height * rng.uniform(.56, 1.04)
            elbow = (.42 * reach * dx, .42 * reach * dy, .33 * top)
            tip = (reach * dx, reach * dy, .79 * top)
            m.post((.08 * dx, .08 * dy, -.035), elbow, .036, .026, 'bark', 5)
            m.post(elbow, tip, .027, .011, 'bark', 5)
            if name == 'DryThorn':
                m.post(tip, (tip[0] + .14 * dx, tip[1] + .14 * dy, top + .09),
                       .013, .004, 'bark', 4)
                extent, shades = (.29, .23, .17), ['leafdark', 'pine', 'leaflight']
            elif name == 'BankWillow':
                extent, shades = (.25, .21, .35), ['pine', 'leaf', 'leaflight']
            else:
                extent, shades = (.43, .37, .36), ['leafdark', 'leaf', 'leaflight']
            m.blob(tip, extent, seed + i, shades, 6)
            # Short lateral shoots break up the rim and fill the lower crown.
            side = (tip[0] - .27*dy, tip[1] + .27*dx, top*.54)
            m.post(elbow, side, .020, .008, 'bark', 4)
            m.blob(side, tuple(.60*v for v in extent), seed*3+i, shades, 5)
            if name == 'BankWillow':
                for j in range(3):
                    spread = (j-1)*.12
                    x = tip[0] + .15*dx - spread*dy
                    y = tip[1] + .15*dy + spread*dx
                    z = tip[2]
                    # Closed, folded lance leaves render from either side.
                    m.solid([(x, y, z), (x+.13*dx-.033*dy, y+.13*dy+.033*dx, z-.11),
                             (x+.16*dx, y+.16*dy, z-.09),
                             (x+.13*dx+.033*dy, y+.13*dy-.033*dx, z-.11),
                             (x+.23*dx, y+.23*dy, z-.33)],
                            [(0,2,1),(0,3,2),(1,2,4),(2,3,4),(0,1,4,3)],
                            ['pine','leaflight','pine','leaf','leafdark'])
        models[name] = m

    # Metre-scale footprints with partly buried bases. The shale has planar
    # ledges, while stream pebbles and glacial fieldstones have rounded shoulders.
    for name, stones, shades in (
        ('FieldFlints', [(0, 0, .29, .23, .20), (.38, .08, .15, .12, .09),
                         (-.24, .22, .12, .09, .07)], ['rockdark', 'stone', 'rocklight']),
        ('ShaleChips', [(0, 0, .36, .21, .12), (.45, .11, .23, .14, .08),
                        (-.18, -.23, .21, .09, .06)], ['roofdark', 'slate']),
        ('RiverPebbles', [(0, .04, .20, .14, .08), (.27, -.12, .13, .11, .06),
                          (-.26, -.05, .16, .12, .08), (.45, .09, .09, .07, .04),
                          (-.09, -.22, .10, .08, .05)], ['rockdark', 'gravel', 'stone']),
    ):
        m = Mesh()
        for i, (x, y, a, b, h) in enumerate(stones):
            if name == 'ShaleChips':
                ring = [(-.9, -.42), (-.18, -.93), (.87, -.61), (1., .30),
                        (.27, .88), (-.76, .64)]
                points = [(x + a * u * scale, y + b * v * scale,
                           z + (u * h * .19 if z > 0 else 0))
                          for scale, z in ((.89, -.025), (1., .38*h), (.81, h))
                          for u, v in ring]
                faces = [(5, 4, 3, 2, 1, 0)]
                for base in (0, 6):
                    for j in range(6):
                        k = (j + 1) % 6
                        faces.append((base+j, base+k, base+k+6, base+j+6))
                faces.append(tuple(range(12, 18)))
                m.solid(points, faces, [shades[0]] * 7 + [shades[1]] * 7)
            else:
                m.blob((x, y, .36*h), (a, b, .72*h), 133+i, shades, 7)
        models[name] = m
    boulder = Mesh()
    boulder.blob((0, 0, .54), (1.01, .85, .82), 217, ['rockdark', 'stone', 'rocklight'], 8)
    models['FieldBoulder'] = boulder
    return models


def collection():
    return {
        'RedoubtStraight':bank('Straight'),'RedoubtCorner':bank('Corner'),'RedoubtEnd':bank('End'),'Ditch':shore('Ditch'),'DitchEnd':shore('DitchEnd'),
        'BridgeSpan':bridge('Span'),'BridgeSupport':bridge('Support'),'BridgeApproach':bridge('Approach'),
        'Ford':shore('Ford'),'RiverBluff':shore('Bluff'),'ParkWall':wall('Wall'),'WallBreach':wall('Breach'),
        'WallCorner':wall('Corner'),'GatePier':wall('Pier'),'TimberRail':wall('Rail'),'Farmhouse':building('House'),'Barn':building('Barn'),
        'RoofTile':roof('Tile'),'RoofSlate':roof('Slate'),'RoofHipped':roof('Hipped'),
        'CourtyardGate':gate(),'HedgeLong':hedge(6,15),'HedgeShort':hedge(2.4,61),
        'WoodEdgeDense':grove('Dense'),'WoodEdgeSparse':grove('Sparse'),'WoodEdgeOpening':grove('Opening'),
        'CliffLedge':cliff('Ledge'),'CliffCorner':cliff('Corner'),'Scree':cliff('Scree'),
        'Riverbank':shore('LowBank'),'Sandbar':shore('Sandbar'),'Sedge':reeds(),'Snowbank':shore('Snowbank'),
        'Ridge':ridge(False),'Saddle':ridge(True),'Windmill':landmark('Windmill'),
        'Church':landmark('Church'),'Watchtower':landmark('Tower')}
