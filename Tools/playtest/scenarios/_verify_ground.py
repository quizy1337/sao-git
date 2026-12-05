# Проверка новой мостовой + исправленные камеры (рынок вдоль прилавков,
# фонтан снаружи чаши, груша в кадре).
#   .\run_script.ps1 -Script scenarios\_verify_ground.py -TimeoutSec 240

import api

POSES = (
    (15000, -600, 0, 0, -8, "ground_avenue", "chk_01_avenue_ground"),
    (0, 33000, 0, 90, -4, "market_along", "chk_02_market_along"),
    (16200, 15000, 0, 180, -2, "fountain_out", "chk_03_fountain_out"),
    (7500, 8300, 0, -90, -6, "target", "chk_04_target"),
)

for (x, y, z, yaw, pitch, label, shot) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 160, pitch, yaw=yaw, roll=0)
    api.wait(0.6)
    api.shot(shot)
    api.log("SHOT %s world=%s yaw=%.1f" % (label, api.player_location(), api.player_yaw()))

api.exec_command("SaoTarget.Status")
api.wait(0.4)
api.finish()