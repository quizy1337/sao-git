# Пример playtest-скрипта: пройти вперёд стиком и убедиться, что игрок реально
# сдвинулся в мире. Это проверка локомоции «как от игрока», без отладочных команд.

import api

log = api.log

start = api.player_location()
log("старт: позиция (%.1f, %.1f, %.1f)" % (start.x, start.y, start.z))

# Стик левого контроллера вперёд (Y) — как ходьба у живого игрока.
api.stick("L", x=0.0, y=1.0)
api.wait(1.5)
api.stick("L", x=0.0, y=0.0)
api.wait(0.5)

end = api.player_location()
moved = api.distance_cm(start, end)
log("финиш: позиция (%.1f, %.1f, %.1f), пройдено %.1f см" % (end.x, end.y, end.z, moved))

api.check("игрок сдвинулся вперёд", moved > 50.0, "%.1f см" % moved)

api.shot("walk_forward")
api.finish()