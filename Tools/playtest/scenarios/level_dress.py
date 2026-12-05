# ФИНАЛЬНЫЙ тур: 15 кадров для критика (круг 4).
# Позы: земля-павер, двор без хлама, рынок вдоль прилавков, фонтан снаружи
# чаши, мишень с грушей, керб со скамьёй на высоте глаз.
#   .\run_script.ps1 -Script scenarios\level_dress.py -TimeoutSec 320

import api

log = api.log
EYE = 165


def mark(label, shot):
    api.shot(shot)
    loc = api.player_location()
    try:
        x, y, z = loc.x, loc.y, loc.z
    except AttributeError:
        x, y, z = loc[0], loc[1], loc[2]
    log("SHOT %s world=(%.0f, %.0f, %.0f) yaw=%.1f"
        % (label, x, y, z, api.player_yaw()))


def go(x, y, z, yaw, label, shot, pitch=0, eye=EYE, ahead=0):
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(ahead, 0, eye, pitch, yaw=yaw, roll=0)
    api.wait(0.6)
    mark(label, shot)


log("final tour: 15 shots")

# --- старт: 4 ракурса с края плиты + кольцо + диагональ
go(7500, 8600, 130, -90, "start", "dress_01_start", -2)
for index, yaw in enumerate((90, 180, 270)):
    api.head(0, 0, EYE, 0, yaw=yaw, roll=0)
    api.wait(0.5)
    mark("start_yaw%d" % yaw, "dress_02_start_yaw%d" % yaw)
go(7500, 8600, 130, -90, "start_ring", "dress_03_start_ring", -12, ahead=300)
go(6880, 8320, 130, -120, "start_diag", "dress_04_start_diag", -2)

# --- рынок: вдоль рядов прилавков (тангенс к кольцу) + второй ракурс
go(0, 33000, 0, 90, "market_along", "dress_05_market_along", -4)
go(0, 33000, 0, 250, "market_side", "dress_06_market_side", -2)

# --- проспект: мостовая и median, два угла обзора
go(15000, -600, 0, 0, "avenue", "dress_07_avenue_ground", -8)
go(15000, -600, 0, 20, "avenue_low", "dress_08_avenue_low", -14)

# --- керб: общий вид и скамья вплотную с высоты глаз
go(-13900, -1000, 0, -160, "kerb", "dress_09_kerb", -6)
go(-14550, -1150, 0, -43, "bench_close", "dress_10_bench_close", -8,
   eye=160)

# --- двор без хлама
go(22500, -7500, 0, 41, "yard", "dress_11_yard", -6)

# --- фонтан снаружи чаши
go(16200, 15000, 0, 180, "fountain", "dress_12_fountain", -2)

# --- мишень (груша в кадре)
go(7500, 8300, 0, -90, "target", "dress_13_target", -6)
api.exec_command("SaoTarget.Status")
api.wait(0.4)

# --- ещё один кадр проспекта в обратную сторону (проверка швов мостовой)
go(15000, -600, 0, 180, "avenue_back", "dress_14_avenue_back", -10)

# --- площадь с фонтаном с другой стороны
go(13800, 16200, 0, -45, "fountain_side", "dress_15_fountain_side", -3)

api.finish()