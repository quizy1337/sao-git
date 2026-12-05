import api

api.wait(2.5)
api.head(0, 0, 0, pitch=-78, yaw=0)
api.wait(1.0)
api.shot("floor_before")
api.finish()
