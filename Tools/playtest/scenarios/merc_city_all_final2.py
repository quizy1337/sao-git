# Весь город сверху: скрыть все скелетные/позовые меши игрока (руки-источники и копии).
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_player_meshes():
    pawn = unreal.PlaytestRigLibrary.get_player_pawn()
    if not pawn:
        return "no-pawn"
    hidden = []
    for cls_name, cls in (("skeletal", unreal.SkeletalMeshComponent),
                          ("poseable", unreal.PoseableMeshComponent),
                          ("static", unreal.StaticMeshComponent)):
        for comp in pawn.get_components_by_class(cls):
            comp.set_visibility(False, True)
            hidden.append(cls_name)
    return "hidden=%d (%s)" % (len(hidden), ",".join(hidden))


result = api._call(hide_player_meshes)
api.log("hide meshes: %s" % result)
api.check("меши игрока скрыты", str(result).startswith("hidden=") and result != "hidden=0 ()", str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_final2")
api.finish()