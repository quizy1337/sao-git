# Отладка HUD-бара: выставить 100/50/10% и снять три кадра.
import api
import unreal


def get_widget(pawn):
    for comp in pawn.get_components_by_class(unreal.WidgetComponent):
        widget = comp.get_user_widget_object()
        if widget and hasattr(widget, "set_health"):
            return widget
    return None


pawn = api.player()
api.wait(0.5)
widget = api._call(get_widget, pawn) if pawn else None
api.log("HUD widget=%s" % widget)
if widget is None:
    api.finish()

for pct in (100, 50, 10):
    api._call(lambda w, value: w.set_health(float(value), 100.0), widget, pct)
    api.wait(0.6)
    api.shot("hud_%03d" % pct)
    api.log("shot hud_%03d" % pct)

api._call(lambda w: w.set_health(100.0, 100.0), widget)
api.finish()