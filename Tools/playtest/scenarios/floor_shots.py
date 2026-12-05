import api
import unreal

api.wait(2.5)
unreal.log("[floorprobe] player=%s" % (api.player_location(),))
api.head(0, 0, 0, pitch=0, yaw=0)
api.wait(1.0)
api.shot("floor_fwd")
api.head(0, 0, 0, pitch=55, yaw=0)
api.wait(1.0)
api.shot("floor_down55")
api.head(0, 0, 0, pitch=85, yaw=0)
api.wait(1.0)
api.shot("floor_down85")
api.check("shots taken", True, "3 shots")
api.finish()