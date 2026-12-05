# Диагностика v3: реальный кончик указательного пальца видимой кисти.
# НЕ сценарий проверки — временный инструмент.

import api
import _rig

log = api.log


def main():
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(1.0)
    log("BoneSpaces для мира: %r" % (_rig.bone_world_space(),))

    api.hand("L", 30, -10, 150, pitch=-20)
    api.wait(0.6)
    comp = _rig.hand_pose_component("L")
    log("компонент левой кисти: %s" % (comp.get_name() if comp else "НЕТ"))

    tip = _rig.fingertip_world("L")
    hand = api.hand_location("L")
    log("fingertip(L) = %s" % (tip,))
    log("hand(L)      = (%.1f %.1f %.1f)" % (hand.x, hand.y, hand.z))
    api.check("кончик пальца читается", tip is not None, "None")
    if tip is None:
        return
    log("tip-hand = (%.1f %.1f %.1f)" % (tip.x - hand.x, tip.y - hand.y, tip.z - hand.z))
    api.check("кончик не в нуле", abs(tip.x) + abs(tip.y) + abs(tip.z) > 1.0, "%s" % (tip,))
    api.check("кончик в пределах 30 см от кисти", api.distance_cm(tip, hand) < 30.0,
              "%.1f см" % api.distance_cm(tip, hand))

    # Живость: сдвинули кисть на 10 см вправо — кончик должен сдвинуться так же.
    api.hand("L", 30, 0, 150, pitch=-20)
    api.wait(0.5)
    tip2 = _rig.fingertip_world("L")
    api.check("кончик читается после сдвига кисти", tip2 is not None, "None")
    if tip2 is not None:
        delta = tip2.y - tip.y
        log("сдвиг кончика по Y = %.1f см (кисть 10 см)" % delta)
        api.check("кончик двигается вместе с кистью (8..12 см за 10 см)", 8.0 <= abs(delta) <= 12.0,
                  "%.1f см" % delta)

    # Правая кисть тоже.
    api.hand("R", 30, 10, 150, pitch=-20)
    api.wait(0.5)
    tip_r = _rig.fingertip_world("R")
    hand_r = api.hand_location("R")
    api.check("правая кисть: кончик читается", tip_r is not None, "None")
    if tip_r is not None:
        log("fingertip(R) = %s (от кисти %.1f см)" % (tip_r, api.distance_cm(tip_r, hand_r)))


main()
api.log("[diag] done")
api.finish()