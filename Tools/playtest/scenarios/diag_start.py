# Диагностика: где игрок и камера сразу после старта (без движения головы).
import api

api.wait(1.0)
api.log("cam=%s" % (api.camera_location(),))
api.log("player=%s" % (api.player_location(),))
api.shot("diag_start")
api.wait(1.0)
api.log("cam2=%s" % (api.camera_location(),))
api.log("player2=%s" % (api.player_location(),))
api.finish()