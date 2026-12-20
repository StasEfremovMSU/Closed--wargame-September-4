"""Timber gate bridge kit. Geometry and assembly datums are in metres."""
import math

from mathutils import Vector


BOX_FACES = ((3, 2, 1, 0), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5),
             (2, 3, 7, 6), (3, 0, 4, 7))
CORNERS = ((-1, -1), (1, -1), (1, 1), (-1, 1))


def stock(part, start, end, width, thickness, across):
    """Make a timber with a rectangular section perpendicular to its grain."""
    a, b = Vector(start), Vector(end)
    along = (b-a).normalized()
    u = Vector(across)
    v = along.cross(u).normalized()
    points = [tuple(p + u*(i*width/2) + v*(j*thickness/2))
              for p in (a, b) for i, j in CORNERS]
    part.solid(points, BOX_FACES, 'Cedar', grain=(u, v, along))


def pitched_stock(part, left, right, y, width, height, bottom, slope, across_deck=False):
    """Keep cut faces plumb on both modules, including where the grade changes."""
    points = [(x, y + sy*width/2, bottom + slope*x + dz)
              for dz in (0, height) for x, sy in ((left, -1), (right, -1), (right, 1), (left, 1))]
    grain_x = Vector((1, 0, slope)).normalized()
    grain_y = Vector((0, 1, 0))
    grain_z = grain_x.cross(grain_y)
    grain = (grain_x, -grain_z, grain_y) if across_deck else (grain_y, grain_z, grain_x)
    part.solid(points, BOX_FACES, 'Cedar', grain=grain)


def iron_pin(part, center, axis, radius, length):
    """A low octagonal head, proud of its strap or the face of a timber."""
    center, along = Vector(center), Vector(axis)
    u = along.orthogonal().normalized()
    v = along.cross(u)
    count = 8
    points = [tuple(center + along*run + radius*size*(u*math.cos(i*math.tau/count)
                     + v*math.sin(i*math.tau/count)))
              for run, size in ((0, 1), (length, .77)) for i in range(count)]
    ends = [tuple(reversed(range(count))), tuple(range(count, 2*count))]
    sides = [(i, (i+1)%count, (i+1)%count+count, i+count) for i in range(count)]
    part.solid(points, ends+sides, 'Iron')


def deck(part, half, rise=0):
    slope = rise/(2*half)
    datum = slope*half
    # Match the 278-cm transverse grain and 15-cm boards on the drawbridge leaf.
    # Irregular pitches and sub-centimetre seams keep the boards distinct.
    pitches = (.270, .282, .256, .273, .279, .268, .275)
    count = 19 if half == 2.5 else 10
    widths = [pitches[i%len(pitches)] for i in range(count)]
    size = 2*half/sum(widths)
    x = -half
    for i, width in enumerate(widths):
        end = half if i == count-1 else x+width*size
        left = x + (.0035 if i else 0)
        right = end - (.0035 if i < count-1 else 0)
        depth = (.148, .155, .151, .158)[i%4]
        pitched_stock(part, left, right, 0, 2.78, depth, datum-depth, slope, True)
        x = end
    for y, width in ((-1.01, .23), (0, .28), (1.01, .23)):
        pitched_stock(part, -half, half, y, width, .365, datum-.51, slope)
    # The low rails are narrow wheel guards. Stop them short of both landings.
    posts = (-1.91, -.82, .43, 1.60, 2.24) if not rise else (-.94, -.20, .52)
    for x in posts:
        z = datum + slope*x
        pitched_stock(part, x-.075, x+.075, 0, 3.10, .145, datum-.32, slope, True)
        for side in (-1, 1):
            y = side*1.467
            pitched_stock(part, x-.074, x+.074, y, .143, .49, datum-.285, slope, True)
            part.block(x, side*1.545, z-.175, .073, .021, .37, 'Iron')
            for h in (-.105, .13):
                iron_pin(part, (x, side*1.555, z+h), (0, side, 0), .024, .012)
    for side in (-1, 1):
        pitched_stock(part, posts[0]-.16, posts[-1]+.14, side*1.467, .107, .125, datum+.205, slope)
    # Counterstraps carry the stringers behind the exposed cut, underneath the walkway.
    for x in (-half+.19, half-.19):
        z = datum + slope*x
        part.block(x, 0, z-.152, .091, 2.67, .023, 'Iron')
        for side in (-1, 1):
            iron_pin(part, (x, side*1.26, z-.151), (0, 0, -1), .024, .014)
    return part


def trestle(part):
    # A full transverse cap lands beneath the three deck stringers at Z=-.51.
    stock(part, (0, -1.60, -.655), (0, 1.60, -.655), .38, .29, across=(1, 0, 0))
    for side in (-1, 1):
        foot_y = 1.66 if side < 0 else 1.72
        stock(part, (0, side*foot_y, -4.10), (0, side*1.08, -.63), .305, .31,
              across=(1, 0, 0))
        stock(part, (side*.073, side*1.23, -1.57), (side*.073, side*.53, -.68), .135, .17,
              across=(1, 0, 0))
        # Lapped X-braces on opposite faces of the uprights.
        brace_x = side*.205
        stock(part, (brace_x, side*1.55, -3.64), (brace_x, -side*1.15, -.96), .145, .19,
              across=(1, 0, 0))
        part.block(side*.188, side*1.085, -.982, .037, .147, .452, 'Iron')
        for z in (-.896, -.764, -.626):
            iron_pin(part, (side*.209, side*1.085, z), (side, 0, 0), .035, .018)
        for y, z in ((side*1.55, -3.54), (-side*1.15, -1.055)):
            iron_pin(part, (side*.278, y, z), (side, 0, 0), .043, .025)
    stock(part, (0, -1.81, -3.49), (0, 1.87, -3.49), .30, .235, across=(1, 0, 0))
    return part
