# Самотест скиллов: 4 симметричных слота, предохранитель курком, выпад, двойной удар (2 взмаха >= 0.7 м + 2 волны Niagara).
import re

import api

api.head(0, 0, 160)
api.wait(0.5)
api.exec_command("SaoCombat.Equip R")
api.wait(0.5)
api.exec_command("SaoSkillsStatus")
api.wait(0.5)
api.exec_command("SaoSkillsSelfTest")
slots_line = api.wait_for(r"\[SELFTEST\] слоты \((\d+)\):", 15.0)
line = api.wait_for(r"\[SELFTEST\] ===== ИТОГ: PASS (\d+), FAIL (\d+) =====", 60.0)
api.log("selftest: %s" % (line or "нет строки итога за 60 с"))
if slots_line:
    m_slots = re.search(r"слоты \((\d+)\):", slots_line)
    api.check("слотов ровно 4", m_slots is not None and int(m_slots.group(1)) == 4, slots_line)
else:
    api.check("слотов ровно 4", False, "нет строки `[SELFTEST] слоты (N):`")
if line:
    m_res = re.search(r"PASS (\d+), FAIL (\d+)", line)
    api.check("самотест скиллов без FAIL", m_res is not None and int(m_res.group(1)) > 0 and int(m_res.group(2)) == 0, line)
else:
    api.check("самотест скиллов дошёл до конца", False, "нет строки итога")
api.finish()
