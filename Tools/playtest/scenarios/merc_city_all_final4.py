# Весь город сверху: скрыть все примитивы в радиусе 3 м от камеры (ближний план).
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_near():
    world = unreal.PlaytestRigLibrary.get_game_world()
    cam = unreal.PlaytestRigLibrary.get_camera_location()
    if not world:
        return "no-world"
    actors = unreal.GameplayStatics.get_all_actors_of_class(world, unreal.Actor)
    hidden = 0
    names = []
    for actor in actors:
        if unreal.PlaytestRigLibrary.distance_cm(actor.get_actor_location(), cam) > 300.0:
            continue
        for comp in actor.get_components_by_class(unreal.PrimitiveComponent):
            comp.set_visibility(False, True)
            hidden += 1
        names.append(actor.get_name())
    return "hidden=%d actors=%s" % (hidden, "|".join(names[:8]))


result = api._call(hide_near)
api.log("hide near: %s" % result)
api.check("ближние меши скрыты", str(result).startswith("hidden="), str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_final4")
api.finish()