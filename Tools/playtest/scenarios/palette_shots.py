# Кадры и SaoPerf для A/B палитры. Карта задаётся снаружи (-Map), подмены нет.
# Env: SAO_PALETTE_PREFIX=pb|pa
import os

import api

PREFIX = os.environ.get("SAO_PALETTE_PREFIX", "x")

POSES = (
    (7500, 8600, 130, -90, -2, "fix_01_start"),
    (7500, 8600, 130, 180, 0, "fix_02_start_back"),
    (-30253, -26879, 0, -25, -4, "fix_03_market_cluster"),
    (-14550, -1150, 0, -43, -8, "fix_04_bench"),
    (15000, -600, 0, 0, -8, "fix_05_avenue_ground"),
    (-12000, -24000, 2400, 35, -18, "pilot_air_dense_sw"),
    (12000, -14000, 2400, 215, -15, "pilot_air_dense_e"),
    (7500, 15500, 2400, 270, -22, "pilot_air_plaza"),
    (-2500, -14500, 130, 0, -3, "pilot_street"),
)
PERF = ((7500, 8600, 130, -90, -2, "plaza"),
        (0, -13000, 130, 0, -2, "dense"))

for (x, y, z, yaw, pitch, name) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    # в воздухе ждём мало: пешка падает, иначе кадр зависит от физики
    api.wait(0.35 if z > 500 else 1.2)
    api.head(0, 0, 165, pitch, yaw=yaw)
    api.wait(0.35)
    api.shot("%s_%s" % (PREFIX, name))
    api.log("SHOT %s_%s" % (PREFIX, name))

for (x, y, z, yaw, pitch, tag) in PERF:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 165, pitch, yaw=yaw)
    api.wait(0.5)
    api.exec_command("SaoPerf.Start %s_%s" % (PREFIX, tag))
    api.wait(12.0)
    api.exec_command("SaoPerf.Stop")
    line = api.wait_for("SAOPERF_RESULT", 40.0)
    api.log("PERF %s_%s: %s" % (PREFIX, tag, line or "нет SAOPERF_RESULT"))

api.check("прогон завершён", True)
api.finish()