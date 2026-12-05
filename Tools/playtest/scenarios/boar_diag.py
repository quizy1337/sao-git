# Диагностика кабана: скорость погони, статус, респавн.
import re

import api

api.head(0, 0, 160)
api.wait(0.5)

api.exec_command("SaoBoar.Spawn 900")
line = api.wait_for("SaoBoar: spawned", 3.0) or ""
name = re.search(r"spawned (\S+)", line)
name = name.group(1) if name else ""
api.log("boar=%s" % name)

api.wait(1.0)
api.exec_command("SaoBoar.Status")
first = api.wait_for("%s hp=" % name, 2.0) or ""
api.wait(2.0)
api.exec_command("SaoBoar.Status")
second = api.wait_for("%s hp=" % name, 2.0) or ""
api.log("first: %s" % first)
api.log("second: %s" % second)

api.exec_command("SaoBoar.Freeze %s 1" % name)
api.wait_for("SaoBoar.Freeze] name=", 2.0)
api.exec_command("SaoBoar.Dead %s" % name)
api.wait_for("убит", 3.0)
api.wait(10.0)
api.exec_command("SaoBoar.Status")
after = api.wait_for("%s hp=" % name, 2.0) or ""
api.log("after respawn: %s" % after)

api.finish()