"""Диагностика узкого места (runner2): ставит CVar'ы В ИГРЕ, затем исполняет штатный тур.

Почему файл, а не `-ExecCmds=r.ShadowQuality=0`: `FConsoleManager::ProcessUserConsoleInput`
(Core/Private/HAL/ConsoleManager.cpp:3079-3119) берёт ПЕРВЫЙ токен как имя объекта и форму
`Name=Value` не разбирает — `FindConsoleObject("r.ShadowQuality=0")` возвращает null, команда
молча теряется; а пробел в `-ExecCmds` режется по первому пробелу (Docs/playtest.md:49).

Переменные:
  SAO_DIAG_CVAR   — одна команда, например "r.MSAACount 2"
  SAO_DIAG_CVAR2  — вторая команда (для пар вроде r.VRS.Enable + xr.VRS.FoveationLevel)
  SAO_DIAG_CVARS  — список через ';' (перекрывает первые две): "a 1;b 2;c 3"

Дальше — штатный `city_drawcall_measure`: точка из `SAO_MEASURE_POINTS`, его же гейты,
его же CSV в Saved/Profiling. Ничего своего в замер не добавляется.
"""
import os

import api

cmds = []
multi = os.environ.get("SAO_DIAG_CVARS", "").strip()
if multi:
    cmds = [part.strip() for part in multi.split(";") if part.strip()]
else:
    for key in ("SAO_DIAG_CVAR", "SAO_DIAG_CVAR2"):
        value = os.environ.get(key, "").strip()
        if value:
            cmds.append(value)

for cmd in cmds:
    api.exec_command(cmd)
    api.wait(1.0)
    api.log("[diag] cvar команда: %s" % cmd)
if not cmds:
    api.log("[diag] CVar не задан — прогон без изменений")

# Сценарий исполняется на импорте (`_rig.run(main)` в конце файла).
import city_drawcall_measure  # noqa: E402,F401