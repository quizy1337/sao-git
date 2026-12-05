import re
import api
import _rig

SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")
SPOT = (8100.0, 6800.0, 80.0)


def main():
    api.exec_command("SaoTravel.To %.0f %.0f %.0f 0" % SPOT)
    api.wait(1.2)
    api.exec_command("SaoBoar.Spawn 450")
    line = api.wait_for(SPAWN_RE.pattern, 1.2)
    api.exec_command("SaoBoar.Freeze 1")
    api.check("кабан заспавнен на солнце", line is not None)
    api.wait(0.7)
    api.head(0.0, 0.0, 0.0, pitch=-11.0, yaw=0.0)
    api.wait(0.5)
    api.shot("boar_sun_full")
    api.head(0.0, 0.0, 0.0, pitch=-6.0, yaw=0.0)
    api.wait(0.4)
    api.shot("boar_sun_full2")
    api.head(0.0, 0.0, 0.0, pitch=0.0, yaw=0.0)


_rig.run(main)
