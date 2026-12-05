# Весь город сверху: скрыть всё, что прицеплено к игроку (меч, ножны, руки-акторы).
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_attached():
    pawn = unreal.PlaytestRigLibrary.get_player_pawn()
    if not pawn:
        return "no-pawn"
    hidden = 0
    actors = list(pawn.get_attached_actors())
    for actor in actors:
        for cls in (unreal.StaticMeshComponent, unreal.SkeletalMeshComponent,
                    unreal.PoseableMeshComponent):
            for comp in actor.get_components_by_class(cls):
                comp.set_visibility(False, True)
                hidden += 1
    return "attached=%d hidden=%d" % (len(actors), hidden)


result = api._call(hide_attached)
api.log("hide attached: %s" % result)
api.check("прицепленные меши скрыты", str(result).startswith("attached="), str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_final3")
api.finish()