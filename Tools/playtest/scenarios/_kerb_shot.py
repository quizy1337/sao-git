# Три кадра скамейного кластера у центрального проспекта (точка из плана:
# кластер RST_00005, план -143, 13.8 -> UE -14300, -920).
#
#   .\run_script.ps1 -Script scenarios\_kerb_shot.py -TimeoutSec 200

import api

api.exec_command("SaoTravel.To -14300 -920 0 -90")
api.wait(1.2)
api.head(0, 0, 160, -8, yaw=-90, roll=0)
api.wait(0.6)
api.shot("dress_12_cluster_wide")
api.log("SHOT cluster_wide world=%s yaw=%.1f" % (api.player_location(), api.player_yaw()))

api.exec_command("SaoTravel.To -14300 -1180 0 -90")
api.wait(1.0)
api.head(0, 0, 155, -14, yaw=-90, roll=0)
api.wait(0.6)
api.shot("dress_13_cluster_close")
api.log("SHOT cluster_close world=%s yaw=%.1f" % (api.player_location(), api.player_yaw()))

api.exec_command("SaoTravel.To -13700 -920 0 -145")
api.wait(1.0)
api.head(0, 0, 160, -6, yaw=-145, roll=0)
api.wait(0.6)
api.shot("dress_14_cluster_side")
api.log("SHOT cluster_side world=%s yaw=%.1f" % (api.player_location(), api.player_yaw()))

api.finish()