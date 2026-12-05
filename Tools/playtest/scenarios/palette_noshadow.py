import api
api.exec_command("r.ShadowQuality 0")
api.wait(1.5)
x, y, z, yaw, pitch = 7500, 8600, 130, -90, -2
api.exec_command("SaoTravel.To %d %d %d %d" % (x, y, z, yaw))
api.wait(1.2)
api.head(0, 0, 165, pitch, yaw=yaw)
api.wait(0.6)
api.shot("noshadow_palette_fix_01")
api.log("SHOT noshadow_palette_fix_01")
api.finish()
