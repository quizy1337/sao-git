import api

api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(1.0)
api.shot("sky_check_start")
api.exec_command("SaoTravel.To 15000 -600 0 0")
api.wait(1.0)
api.head(0, 0, 160, 0, yaw=0, roll=0)
api.wait(0.6)
api.shot("sky_check_avenue")
api.finish()