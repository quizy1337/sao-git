# Весь город сверху: скрыть видимые кисти (PoseableMesh) в game thread.
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_hands():
    pawn = unreal.PlaytestRigLibrary.get_player_pawn()
    if not pawn:
        return "no-pawn"
    hidden = 0
    for comp in pawn.get_components_by_class(unreal.PoseableMeshComponent):
        comp.set_visibility(False, True)
        hidden += 1
    return "hidden=%d" % hidden


result = api._call(hide_hands)
api.log("hide hands: %s" % result)
api.check("кисти скрыты", str(result).startswith("hidden=") and result != "hidden=0", str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_final")
api.finish()