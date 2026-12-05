import api
api.exec_command("SaoTravel.To 7500 8600 130 -90")
api.wait(1.2)
api.head(0, 0, 165, -2, yaw=-90)
api.wait(0.8)
api.shot("dbg_pal")
api.finish()
