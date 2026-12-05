# Проверка «человечности» плагина: тремор рук и головы — часть XR-слоя,
# поэтому поза из движка дрожит сама, без участия скрипта.
#
# Меряем разброс позиции кисти за 20 замеров: с тремором он должен быть
# заметен (миллиметры), без тремора — практически ноль.

import api

log = api.log


def spread(side, samples=20):
    xs, ys, zs = [], [], []
    for _ in range(samples):
        loc = api.hand_location(side)
        xs.append(loc.x)
        ys.append(loc.y)
        zs.append(loc.z)
        api.wait(0.03)

    def std(values):
        mean = sum(values) / len(values)
        return (sum((v - mean) ** 2 for v in values) / len(values)) ** 0.5

    return std(xs), std(ys), std(zs)


api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(1.0)

log("--- тремор включён (по умолчанию) ---")
api.exec_command("Playtest.Human 1")
api.wait(0.5)
sx, sy, sz = spread("R")
log("разброс кисти: %.3f / %.3f / %.3f см" % (sx, sy, sz))
total_on = sx + sy + sz
api.check("кисть дрожит (тремор плагина)", total_on > 0.02, "сумма СКО %.3f см" % total_on)

log("--- тремор выключен ---")
api.exec_command("Playtest.Human 0")
api.wait(0.5)
sx0, sy0, sz0 = spread("R")
log("разброс кисти: %.3f / %.3f / %.3f см" % (sx0, sy0, sz0))
total_off = sx0 + sy0 + sz0
api.check("без тремора поза стабильна", total_off < total_on, "%.3f < %.3f" % (total_off, total_on))

api.exec_command("Playtest.Human 1")
api.finish()