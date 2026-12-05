# Новые мечи из ассетов: у каждого свой базовый урон.
#
# Проверяем: список из [SaoVR.Weapons] читается, меч реально меняется,
# базовый урон попадает в оружие и в разбор урона.
#
# Запуск:
#   .\run_script.ps1 -Script scenarios\weapons_list.py -TimeoutSec 180

import re

import api

log = api.log
api.head(0, 0, 160)
api.wait(0.4)

api.exec_command("SaoWeapons.List")
listing = api.wait_for("SaoWeapons.List] count=", 4.0) or ""
count = re.search(r"count=(\d+)", listing)
api.check("новые мечи перечислены (>= 7)", count is not None and int(count.group(1)) >= 7, listing)

api.exec_command("SaoCombat.Equip R")
api.wait(1.0)

for name, damage in (("Elucidator", "34.0"), ("BlackIron", "42.0"), ("Stiletto", "12.0")):
    api.exec_command("SaoWeapons.Equip %s" % name)
    line = api.wait_for("SaoWeapons.Equip] name=%s" % name, 4.0) or ""
    api.check("меч %s надет, урон %s" % (name, damage), ("damage=%s" % damage) in line, line)

    api.exec_command("SaoCombat.Status")
    status = api.wait_for("SaoCombat.Status] weapon=", 3.0) or ""
    api.check("урон %s в оружии" % name, ("baseDamage=%s" % damage) in status, status)

api.finish()