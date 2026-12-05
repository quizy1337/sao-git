import api
POSES = (
    (0, 31200, 0, 90, -4, "market_row", "fin_01_market_row"),
    (0, 31200, 0, 270, -4, "market_row2", "fin_02_market_row2"),
    (15000, -600, 0, 0, -8, "avenue", "fin_03_avenue"),
    (15000, -600, 0, 180, -10, "avenue_back", "fin_04_avenue_back"),
    (22500, -7500, 0, 41, -6, "yard", "fin_05_yard"),
    (7500, 8300, 0, -90, -6, "target", "fin_06_target"),
)
for (x, y, z, yaw, pitch, label, shot) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 165, pitch, yaw=yaw, roll=0)
    api.wait(0.6)
    api.shot(shot)
    api.log("SHOT %s world=%s yaw=%.1f" % (label, api.player_location(), api.player_yaw()))
api.finish()
