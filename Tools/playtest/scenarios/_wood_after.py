# До/после тинта дерева в UE: те же позы, что в level_dress.py.
#   .\run_script.ps1 -Script scenarios\_wood_after.py -TimeoutSec 240

import api

POSES = (
    (0, 33000, 0, 180, "market", "after_01_market"),
    (15000, -600, 0, 0, "avenue", "after_02_avenue"),
    (-13900, -1000, 0, -160, "kerb", "after_03_kerb"),
    (-14550, -1150, 0, -43, "bench_close", "after_04_bench_close"),
)

for (x, y, z, yaw, label, shot) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 160, -6, yaw=yaw, roll=0)
    api.wait(0.6)
    api.shot(shot)
    api.log("SHOT %s world=%s yaw=%.1f" % (label, api.player_location(), api.player_yaw()))

api.finish()