import api

api.wait(2.5)
api.head(0, 0, 0, pitch=-55, yaw=0)
api.wait(1.0)
api.shot("floor_after55")
api.head(0, 0, 0, pitch=-82, yaw=0)
api.wait(1.0)
api.shot("floor_after82")
api.head(0, 0, 0, pitch=0, yaw=0)
api.wait(0.8)
api.shot("floor_after_fwd")
api.check("shots taken", True, "3 shots")
api.finish()