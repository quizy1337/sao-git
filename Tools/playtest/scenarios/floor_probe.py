import api
import unreal


def log(msg):
    unreal.log("[floorprobe] " + str(msg))


def probe():
    pawn = api.player()
    world = pawn.get_world()
    start = api.camera_location()
    end = unreal.Vector(start.x, start.y, start.z - 2000.0)
    hit = unreal.HitResult()
    ok, hit = unreal.SystemLibrary.line_trace_single(
        world, start, end,
        unreal.TraceTypeQuery.TRACE_TYPE_QUERY1,
        True, False, [], unreal.DrawDebugTrace.NONE, hit, True)
    log("cam=(%.1f,%.1f,%.1f) hit=%s" % (start.x, start.y, start.z, ok))
    if ok:
        actor = hit.get_editor_property("actor")
        comp = hit.get_editor_property("component")
        loc = hit.get_editor_property("location")
        log("hit_actor=%s comp=%s at=(%.1f,%.1f,%.1f)" % (
            actor.get_actor_label() if actor else "None",
            comp.get_name() if comp else "None", loc.x, loc.y, loc.z))
        if comp:
            try:
                n = comp.get_num_materials()
            except Exception:
                n = 0
            for i in range(n):
                try:
                    log("  slot%d mat=%s" % (i, comp.get_material(i).get_path_name()))
                except Exception as exc:
                    log("  slot%d ERR %s" % (i, exc))
    return ok


api.wait(2.5)
api._call(probe)
api.head(0, 0, 0, pitch=0, yaw=0)
api.wait(0.8)
api.shot("floor_fwd")
api.head(0, 0, 0, pitch=55, yaw=0)
api.wait(0.8)
api.shot("floor_down55")
api.head(0, 0, 0, pitch=85, yaw=0)
api.wait(0.8)
api.shot("floor_down85")
api.finish()
