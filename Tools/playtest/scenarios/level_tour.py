# Тур по локации: скриншоты от лица игрока для визуального критика.
#
# Точки приёмки дал агент переработки города (план -> UE: x*100, -y*100):
#   1) старт и площадь; 2) проспект +X вдоль керба; 3) керб вплотную;
#   4) квартал в глубине; 5) рынок. yaw 0 = +X.
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\level_tour.py -TimeoutSec 300

import api

log = api.log
log("level tour: площадь, проспект, керб, двор, рынок")

POINTS = [
    ("start", 7500, 8000, 130, -90),
    ("avenue_x", 15000, -600, 0, 0),
    ("kerb_close", 15200, -1600, 0, 134),
    ("courtyard", 6000, 6000, 0, 45),
    ("market", 0, 33000, 0, 180),
]

api.head(0, 0, 160)
api.wait(0.8)

for name, x, y, z, yaw in POINTS:
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f" % (x, y, z, yaw))
    api.wait(1.0)
    api.head(0, 0, 160, 0, yaw=yaw, roll=0)
    api.wait(0.8)
    api.shot("tour_%s" % name)
    loc = api.player_location()
    log("%s: игрок в (%.0f, %.0f, %.0f), yaw %.0f" % (name, loc.x, loc.y, loc.z, yaw))

# На старте — круг из четырёх направлений: так видно, пусто ли вокруг.
api.exec_command("SaoTravel.To 7500 8000 130 -90")
api.wait(1.0)
for index, yaw in enumerate((-90, 0, 90, 180)):
    api.head(0, 0, 160, 0, yaw=yaw, roll=0)
    api.wait(0.6)
    api.shot("tour_start_yaw%d" % yaw)

api.finish()