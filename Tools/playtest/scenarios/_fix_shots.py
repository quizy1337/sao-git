import api
POSES = (
    (7500, 8600, 130, -90, -2, "start", "fix_01_start"),
    (7500, 8600, 130, 180, 0, "start_back", "fix_02_start_back"),
    (-30253, -26879, 0, -25, -4, "market_cluster", "fix_03_market_cluster"),
    (-14550, -1150, 0, -43, -8, "bench", "fix_04_bench"),
    (15000, -600, 0, 0, -8, "avenue_ground", "fix_05_avenue_ground"),
)
for (x, y, z, yaw, pitch, label, shot) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 165, pitch, yaw=yaw, roll=0)
    api.wait(0.6)
    api.shot(shot)
    api.log("SHOT %s world=%s yaw=%.1f" % (label, api.player_location(), api.player_yaw()))
api.finish()
