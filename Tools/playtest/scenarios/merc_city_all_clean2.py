# Весь город сверху + руки скрыты через штатный SetHandsVisible в game thread.
import api
import unreal

api.wait(1.5)
api.exec_command("SaoTravel.To 7500 8000 0 -90")
api.wait(1.2)


def hide_hands():
    pawn = unreal.PlaytestRigLibrary.get_player_pawn()
    if not pawn:
        return "no-pawn"
    comp = pawn.get_component_by_class(unreal.SaoVRHandsComponent)
    if not comp:
        return "no-hands-component"
    comp.set_hands_visible(False)
    return "ok"


result = api._call(hide_hands)
api.log("hide hands: %s" % result)
api.check("руки скрыты", result == "ok", str(result))

api.head(0, 0, 60000, -89, -90, 0)
api.wait(1.5)
api.shot("merc_city_all_600m_clean2")
api.finish()