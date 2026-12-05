import api

api.wait(2.5)
api.head(0, 0, 300, pitch=-89, yaw=0)
api.wait(1.0)
api.shot("floor_top300")
api.head(0, 0, 800, pitch=-89, yaw=0)
api.wait(1.0)
api.shot("floor_top800")
api.head(0, 0, 2000, pitch=-89, yaw=0)
api.wait(1.0)
api.shot("floor_top2000")
api.check("shots taken", True, "3 shots")
api.finish()