"""Verify covered tower galleries and their garrison in a running CastleTown world."""
from collections import defaultdict
from itertools import combinations
from math import ceil, cos, radians, sin

import unreal as u

from verify_passages import check as check_gates


TOWER_DECKS = {"TowerRound": (6, 480), "TowerRoundHigh": (4, 720)}
SOCKETS = tuple(f"Soldier{i:02}" for i in range(1, 5))
SOLDIER_RADIUS = 32
SOLDIER_HALF_HEIGHT = 90
FOOT_GAP = 3
DECK_RADIUS = 208
ROOF_TRACE_HEIGHT = 1300
ROOF_TURRETS = {(-4500, 500, 1240), (0, -3000, 1240), (-4500, -3000, 1240)}
GARRISON_TOWERS = {("TowerRound", 6500, 5000), ("TowerRoundHigh", 0, -3000)}


def trace_surface(world, point, start_above, end_below):
    return u.SystemLibrary.line_trace_single(
        world, point + u.Vector(0, 0, start_above),
        point - u.Vector(0, 0, end_below), u.TraceTypeQuery.TRACE_TYPE_QUERY1,
        False, [], u.DrawDebugTrace.NONE, True,
    )


def sweep(world, start, end):
    return u.SystemLibrary.capsule_trace_single_by_profile(
        world, start, end, SOLDIER_RADIUS, SOLDIER_HALF_HEIGHT,
        "Pawn", False, [], u.DrawDebugTrace.NONE, True,
    )


def center_at(foot):
    return foot + u.Vector(0, 0, SOLDIER_HALF_HEIGHT + FOOT_GAP)


def hit_component(hit):
    return hit.to_tuple()[10]  # HitComponent in Unreal's BreakHitResult order.


def roof_coverage_problem(world, component, foot):
    # Trace down onto the outer roof surface at the center and around the
    # edge of the standing footprint. A neighboring asset cannot supply cover.
    offsets = [(0, 0)] + [
        (SOLDIER_RADIUS * cos(radians(angle)), SOLDIER_RADIUS * sin(radians(angle)))
        for angle in range(0, 360, 45)
    ]
    standing_height = 2 * SOLDIER_HALF_HEIGHT + FOOT_GAP
    for x, y in offsets:
        head = foot + u.Vector(x, y, standing_height)
        roof = trace_surface(world, head, ROOF_TRACE_HEIGHT - standing_height, 0)
        if roof is None or hit_component(roof) != component:
            return f"lacks an overhead roof on its own tower at footprint offset ({x:.0f}, {y:.0f})"
    return None


def walk_problem(world, path, start_mesh=None, end_mesh=None):
    """Sweep a standing soldier and sample the supporting surface throughout."""
    for index, (start, end) in enumerate(zip(path, path[1:])):
        hit = sweep(world, center_at(start), center_at(end))
        if hit is not None:
            actor = hit_component(hit).get_owner().get_name()
            return f"segment {index} blocked by {actor}"
        delta = end - start
        samples = ceil(delta.length() / 12)
        for step in range(samples + 1):
            point = start + delta * (step / max(1, samples))
            support = trace_surface(world, point, 5, 5)
            if support is None:
                return f"segment {index} unsupported at ({point.x:.1f}, {point.y:.1f}, {point.z:.1f})"
            if index == 0 and step == 0 and start_mesh:
                component = hit_component(support)
                mesh = component.static_mesh if isinstance(component, u.StaticMeshComponent) else None
                if mesh is None or mesh.get_name() != start_mesh:
                    return f"route starts off the {start_mesh} battlement"
            if index == len(path) - 2 and step == samples and end_mesh:
                if hit_component(support) != end_mesh:
                    return "route finishes off the tower floor"
    return None


def check_routes(world, component, name, deck_height, label, positions, failures):
    transform = component.get_world_transform()

    def waypoint(x, y):
        return u.MathLibrary.transform_location(transform, u.Vector(x, y, deck_height))

    # Mesh-local -X and -Y are the two adjoining 5 m wall modules.
    wall = "FortWallHigh" if name == "TowerRoundHigh" else "FortWall"
    for axis, point in (("-X", (-500, 0)), ("-Y", (0, -500))):
        inner = tuple(v * DECK_RADIUS / 500 for v in point)
        problem = walk_problem(world, [waypoint(*point), waypoint(*inner)], wall, component)
        if problem:
            failures.append(f"{label} {axis} approach: {problem}")

    # Confirm a continuous route around the gallery from either wall.
    ring = [
        waypoint(DECK_RADIUS * cos(radians(angle)), DECK_RADIUS * sin(radians(angle)))
        for angle in (step * 22.5 for step in range(17))
    ]
    problem = walk_problem(world, ring, end_mesh=component)
    if problem:
        failures.append(f"{label} deck circuit: {problem}")
    for socket, point in positions.items():
        nearest = min(ring, key=lambda node: (node - point).length())
        problem = walk_problem(world, [nearest, point], end_mesh=component)
        if problem:
            failures.append(f"{label} route to {socket}: {problem}")

    # The outward diagonal faces open air and requires an actual guard.
    inner, outer = waypoint(140, 140), waypoint(270, 270)
    guard = sweep(world, center_at(inner), center_at(outer))
    if guard is None or hit_component(guard) != component:
        failures.append(f"{label} unguarded outer edge")


def check_garrison(world, failures):
    remaining = {(tower, x, y, socket) for tower, x, y in GARRISON_TOWERS for socket in SOCKETS}
    actors = u.GameplayStatics.get_all_actors_of_class(world, u.SkeletalMeshActor)
    bows = defaultdict(list)
    for actor in actors:
        if actor.actor_has_tag("CastleTownGarrisonBow"):
            bow = actor.skeletal_mesh_component
            bows[bow.get_attach_parent()].append(bow)
    for actor in actors:
        if not actor.actor_has_tag("CastleTownGarrison"):
            continue
        component = actor.skeletal_mesh_component
        parent = component.get_attach_parent()
        socket = str(component.get_attach_socket_name())
        if not isinstance(parent, u.StaticMeshComponent) or not parent.static_mesh:
            failures.append(f"{actor.get_name()} is detached from its tower")
            continue
        p = parent.get_world_location()
        key = (parent.static_mesh.get_name(), round(p.x), round(p.y), socket)
        if key not in remaining or not parent.does_socket_exist(socket):
            failures.append(f"{actor.get_name()} has an invalid or occupied tower socket {key}")
            continue
        remaining.remove(key)
        foot = parent.get_socket_location(socket)
        if (component.get_world_location() - foot).length() > 5:
            failures.append(f"{key} garrison origin is offset from the socket")
        facing = u.MathLibrary.normalized_delta_rotator(
            component.get_world_rotation(), parent.get_socket_rotation(socket)
        )
        # The stock archer faces mesh-local +Y, and the socket faces +X.
        if abs(facing.yaw + 90) > 2 or abs(facing.pitch) > 2 or abs(facing.roll) > 2:
            failures.append(f"{key} garrison does not face the socket direction")
        mesh = component.skeletal_mesh_asset
        if not mesh or mesh.get_name() != "Mercenary_Archer":
            failures.append(f"{key} garrison is missing the archer mesh")
            continue
        scale = actor.get_actor_scale3d()
        height = 2 * mesh.get_bounds().box_extent.z * scale.z
        if not 163 <= height <= 167 or abs(scale.x - scale.z) > 0.01 or abs(scale.y - scale.z) > 0.01:
            failures.append(f"{key} garrison has incorrect body scale")
        data = component.animation_data
        if not isinstance(data.anim_to_play, u.AnimSequence) or data.anim_to_play.get_name() != "A_CastleTownArcherIdle":
            failures.append(f"{key} garrison is missing its idle animation")
        # Verify the evaluated pose to catch a fallback to the mesh's T-pose.
        hand = component.get_socket_location("hand_L")
        spine = component.get_socket_location("spine")
        if not 45 <= hand.z - foot.z <= 85 or (hand - spine).length() > 48:
            failures.append(f"{key} garrison is outside its standing idle pose")
        for side in ("L", "R"):
            heel = component.get_socket_location(f"heel_02_{side}")
            if not -3 <= heel.z - foot.z <= 5:
                failures.append(f"{key} archer heel {side} does not meet the deck")
        weapons = bows.pop(component, [])
        if len(weapons) != 1:
            failures.append(f"{key} has {len(weapons)} attached bows, expected one")
        elif (weapons[0].get_world_location() - hand).length() > 5:
            failures.append(f"{key} bow is offset from the archer's hand")
    for key in sorted(remaining):
        failures.append(f"{key} garrison socket is empty")
    if bows:
        failures.append("Garrison contains bows without an assigned archer")


def check(world):
    towers = {name: [] for name in TOWER_DECKS}
    roof_turrets = set()
    for actor in u.GameplayStatics.get_all_actors_of_class(world, u.StaticMeshActor):
        component = actor.static_mesh_component
        mesh = component.static_mesh
        if mesh is None:
            continue
        if mesh.get_name() in towers:
            towers[mesh.get_name()].append(component)
        if mesh.get_name() == "RoofTurret":
            point = component.get_world_location()
            roof_turrets.add((round(point.x), round(point.y), round(point.z)))

    check_gates(world)
    failures = []
    if roof_turrets != ROOF_TURRETS:
        failures.append(f"RoofTurret mounting locations changed: {roof_turrets}")
    for name, (count, deck_height) in TOWER_DECKS.items():
        if len(towers[name]) != count:
            failures.append(f"{name}: {len(towers[name])} towers, expected {count}")
        for component in towers[name]:
            point = component.get_world_location()
            label = f"{name} at ({point.x:.0f}, {point.y:.0f})"
            positions = {}
            for socket in SOCKETS:
                if not component.does_socket_exist(socket):
                    failures.append(f"{label} lacks {socket}")
                    continue
                point = component.get_socket_location(socket)
                positions[socket] = point
                support = trace_surface(world, point, 2, 4)
                if support is None or hit_component(support) != component:
                    failures.append(f"{label} {socket} lacks support at foot height")
                center = center_at(point)
                if sweep(world, center, center + u.Vector(0, 0, 1)) is not None:
                    failures.append(f"{label} {socket} lacks standing clearance")
                problem = roof_coverage_problem(world, component, point)
                if problem:
                    failures.append(f"{label} {socket} {problem}")
            for (first, a), (second, b) in combinations(positions.items(), 2):
                if (a.x - b.x) ** 2 + (a.y - b.y) ** 2 < (2 * SOLDIER_RADIUS) ** 2:
                    failures.append(f"{label} {first}/{second} overlap")
            check_routes(world, component, name, deck_height, label, positions, failures)

    check_garrison(world, failures)
    if failures:
        raise AssertionError("\n".join(failures))
    u.log("CASTLE_TOWER_PLATFORMS_OK: 10 galleries, 40 covered soldier sockets, 20 wall joins, 8 archers")
