# Диагностика: где камера, виден ли HUD-компонент, какой материал.
import api
import unreal

api.head(0, 0, 160, 0, 0, 0)
api.wait(1.0)
api.shot("diag_view")
api.log("cam=%s" % (api.camera_location(),))


def hud_info(pawn):
    out = []
    for comp in pawn.get_components_by_class(unreal.WidgetComponent):
        try:
            mat = comp.get_material(0)
        except Exception as exc:
            mat = "err %s" % exc
        out.append("visible=%s mat=%s rel=%s" % (comp.is_visible(), mat, comp.get_relative_location()))
    return out


api.log("hud: %s" % (api._call(hud_info, api.player()),))
api.finish()