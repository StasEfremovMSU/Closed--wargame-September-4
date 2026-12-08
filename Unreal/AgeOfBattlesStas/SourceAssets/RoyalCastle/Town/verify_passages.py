"""Probe the gate openings and street widths in the running game world."""
import unreal as u
def sweep(world,a,b,expect_clear):
    def p(v):return u.Vector(v[0]*100,-v[1]*100,130)
    hit=u.SystemLibrary.capsule_trace_single(world,p(a),p(b),32,74,u.TraceTypeQuery.TRACE_TYPE_QUERY1,True,[],u.DrawDebugTrace.NONE,True)
    assert (hit is None)==expect_clear,(a,b,hit)
def check(world):
    for path in [[(-20,-60),(-20,-43),(-20,-32),(-21,-22),(-20,-12),(-20,4),(-23,9)],
                 [(78,-30),(48,-30),(25,-30),(8,-28),(-7,-28),(-20,-30)]]:
        for a,b in zip(path,path[1:]):sweep(world,a,b,True)
    # Control traces must hit the piers or the sweep would not prove the passage clearance.
    sweep(world,(-18,-55),(-18,-45),False);sweep(world,(70,-28),(60,-28),False)
