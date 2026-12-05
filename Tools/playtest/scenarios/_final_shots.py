# Финальные кадры: старт с реальной точки спавна + ключевые точки.
# ВАЖНО: у api.head порядок аргументов (x, y, z, pitch, yaw, roll) — 4-й это pitch!
import api

# 1) старт: не телепортируемся, смотрим как игрок при спавне + два поворота головы
api.head(0, 0, 160, -2, 0, 0)
api.wait(1.0)
api.shot("final_start_actual")
api.head(0, 0, 160, -2, 80, 0)
api.wait(0.6)
api.shot("final_start_left")
api.head(0, 0, 160, -2, -80, 0)
api.wait(0.6)
api.shot("final_start_right")

POSES = [
    (15000, -600, 0, 0, -8, "final_avenue"),
    (-30253, -26879, 0, -25, -4, "final_market"),
    (-14550, -1150, 0, -43, -8, "final_bench"),
    (22500, -7500, 0, 41, 0, "final_yard"),
    (16200, 15000, 0, 180, 0, "final_fountain"),
]

for x, y, gz, yaw, pitch, name in POSES:
    api.exec_command("SaoTravel.To %.0f %.0f %.0f %.0f" % (x, y, gz, yaw))
    api.wait(1.0)
    api.head(0, 0, 160, pitch, 0, 0)
    api.wait(0.8)
    api.shot(name)

api.finish()