import api
POSES = (
    (7500, 8600, 130, -90, -2, "fix_01_start"),
    (7500, 8600, 130, 180, 0, "fix_02_start_back"),
)
for (x, y, z, yaw, pitch, name) in POSES:
    api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
    api.wait(1.2)
    api.head(0, 0, 165, pitch, yaw=yaw)
    api.wait(0.6)
    api.shot("pbake_%s" % name)
    api.log("SHOT pbake_%s" % name)
api.finish()
