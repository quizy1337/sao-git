# Проверка поворота на стик: правый X — поворот игрока (в проекте 90°/с).
# Читаем yaw пешки до и после, считаем реальный поворот.

import api

log = api.log

api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(1.0)

start_yaw = api.player_yaw()
log("старт: yaw %.1f°" % start_yaw)

# Правый стик вбок — поворот.
api.stick("R", x=1.0, y=0.0)
api.wait(1.0)
api.stick("R", x=0.0, y=0.0)
api.wait(0.4)

end_yaw = api.player_yaw()
log("финиш: yaw %.1f°" % end_yaw)

delta = end_yaw - start_yaw
while delta > 180.0:
    delta -= 360.0
while delta < -180.0:
    delta += 360.0
log("поворот: %.1f°" % delta)

api.check("стик повернул игрока", abs(delta) > 30.0, "%.1f°" % delta)
api.check("скорость близка к 90°/с", 45.0 <= abs(delta) <= 135.0, "%.1f°/с" % abs(delta))

api.finish()