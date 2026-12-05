# Copyright quizy. Сценарий: AnnealBlade на столе, вес 2 кг, коллизия с миром (100%) и врагами (25%), вибрация хитбокса.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\sword_physics.py -TimeoutSec 240

import os
import re

import api
import _rig

STATUS_RE = re.compile(
    r"\[SaoWeapon\.Status\] mesh=(?P<mesh>\S+) massKg=(?P<mass>[\d.]+) "
    r"held=(?P<held>\d+) freePhysics=(?P<free>\d+) weight=(?P<weight>\d+) "
    r"lagCm=(?P<lag>[\d.]+) blockActor=(?P<blockActor>\S+) blockCm=(?P<blockCm>[\d.]+) "
    r"enemyActor=(?P<enemyActor>\S+) enemyDragCm=(?P<enemyDragCm>[\d.]+) "
    r"hitFeedback=(?P<hitFeedback>\d+) vibrating=(?P<vibrating>\d+) "
    r"loc=\((?P<lx>[-\d.]+) (?P<ly>[-\d.]+) (?P<lz>[-\d.]+)\) "
    r"rot=\((?P<rp>[-\d.]+) (?P<ry>[-\d.]+) (?P<rr>[-\d.]+)\) "
    r"base=\((?P<bx>[-\d.]+) (?P<by>[-\d.]+) (?P<bz>[-\d.]+)\) "
    r"tip=\((?P<tx>[-\d.]+) (?P<ty>[-\d.]+) (?P<tz>[-\d.]+)\)"
)


def get_weapon_status():
    api.exec_command("SaoWeapon.Status")
    line = api.wait_for(r"^\[\d{4}\.\d{2}\.\d{2}-[^\]]+\]\[\s*\d+\]LogSaoCombatConsole: Display: \[SaoWeapon\.Status\] mesh=", 3.0) or ""
    m = STATUS_RE.search(line)
    if not m:
        return None, line
    d = {
        "mesh": m.group("mesh"),
        "mass": float(m.group("mass")),
        "held": int(m.group("held")),
        "free": int(m.group("free")),
        "weight": int(m.group("weight")),
        "lag": float(m.group("lag")),
        "blockActor": m.group("blockActor"),
        "blockCm": float(m.group("blockCm")),
        "enemyActor": m.group("enemyActor"),
        "enemyDragCm": float(m.group("enemyDragCm")),
        "hitFeedback": int(m.group("hitFeedback")),
        "vibrating": int(m.group("vibrating")),
        "loc": (float(m.group("lx")), float(m.group("ly")), float(m.group("lz"))),
        "rot": (float(m.group("rp")), float(m.group("ry")), float(m.group("rr"))),
        "base": (float(m.group("bx")), float(m.group("by")), float(m.group("bz"))),
        "tip": (float(m.group("tx")), float(m.group("ty")), float(m.group("tz"))),
    }
    return d, line


def count_haptics_in_log():
    path = getattr(api, "_log_path", None)
    if not path or not os.path.isfile(path):
        return 0
    cnt = 0
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if "PlaytestRig: haptic side=right" in line:
                cnt += 1
    return cnt


def main():
    api.human(False)
    api.head(0, 0, 160, 0, 0, 0)
    # Ждём падения меча на стол (RestSwordDropCm=12).
    api.wait(1.6)

    # 1. AnnealBlade на столе: меш, масса 2 кг, лежит плашмя на столешнице (~87..92 см).
    st, raw = get_weapon_status()
    api.check("SaoWeapon.Status отвечает", st is not None, raw)
    if st is None:
        return

    api.check("на столе лежит SM_Sword_AnnealBlade", st["mesh"] == "SM_Sword_AnnealBlade", raw)
    api.check("масса меча 2.0 кг", abs(st["mass"] - 2.0) < 0.05, "mass=%.2f" % st["mass"])
    api.check("свободный меч с физикой", st["free"] == 1 and st["held"] == 0, raw)
    api.check("меч лежит на столешнице (Z 87..93 см)", 87.0 <= st["loc"][2] <= 93.0,
              "locZ=%.2f" % st["loc"][2])
    api.check("гарда и кончик лежат на столе (baseZ/tipZ 87..93 см)",
              87.0 <= st["base"][2] <= 93.0 and 87.0 <= st["tip"][2] <= 93.0,
              "baseZ=%.1f tipZ=%.1f" % (st["base"][2], st["tip"][2]))
    api.check("клинок горизонтален на столе (|baseZ - tipZ| < 5 см)",
              abs(st["base"][2] - st["tip"][2]) < 5.0,
              "baseZ=%.1f tipZ=%.1f" % (st["base"][2], st["tip"][2]))

    # Скриншот меча на столе: подходим ближе и смотрим вниз на стол.
    api.head(115, 0, 145, pitch=-35, yaw=0, roll=0)
    api.wait(0.35)
    api.shot("anneal_blade_table")
    api.wait(0.15)
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.2)

    # 2. Берём меч в руку и проверяем инерцию веса 2 кг.
    grabbed, detail = _rig.grab_sword("R")
    api.check("меч взят в правую руку", grabbed, detail)
    if not grabbed:
        return

    st_held, raw_held = get_weapon_status()
    api.check("вес в руке включён (weight=1, mass=2.0)",
              st_held is not None and st_held["held"] == 1 and st_held["weight"] == 1, raw_held)

    api.hand("R", 30, 45, 140, pitch=-10)
    api.wait(0.25)
    # Резкий рывок рукой: замеряем отставание клинка сразу после рывка.
    for step in range(4):
        api.hand("R", 30, 45 - (step + 1) * 18, 140, pitch=-10)
    st_lag, raw_lag = get_weapon_status()
    api.check("при рывке 2 кг меч отстаёт от руки (lagCm > 0.1)",
              st_lag is not None and st_lag["lag"] > 0.1, raw_lag)

    # 3. Коллизия с миром (100%): меч в руке НЕ проходит сквозь стол и лавочку.
    # 3a) Стол у спавна (7500, 7820, верх Z=87 см). Встаём вплотную (7500, 7740).
    api.exec_command("SaoTravel.To 7500 7740 9 90")
    api.wait(0.3)
    api.head(0, 0, 160, pitch=-35, yaw=0, roll=0)
    api.hand("R", 35, 0, 125, pitch=-45)
    api.wait(0.3)
    api.curve("R", (35, 0, 95), duration=0.35, pitch=-45)
    api.wait(0.1)
    st_table, raw_table = get_weapon_status()
    api.check("стол останавливает клинок в руке (blockCm > 5, tipZ >= 84)",
              st_table is not None and st_table["blockCm"] > 5.0 and st_table["tip"][2] >= 84.0,
              raw_table)
    api.shot("anneal_blade_table_block")
    api.wait(0.15)

    # Поднимаем руку обратно.
    api.hand("R", 30, 20, 140, pitch=-10)
    api.wait(0.25)

    # 3b) Реальная городская лавочка (Town1km, ближайшая к спавну в (7309, 9681)).
    # Стоим чуть ближе к сиденью (9608), чтобы с новым внутриладонным хватом клинок
    # ложился на планки сиденья, а не соскальзывал по переднему скосу (Y~9673).
    api.exec_command("SaoTravel.To 7309 9608 0 90")
    api.wait(0.35)
    api.head(0, 0, 160, pitch=-35, yaw=0, roll=0)
    api.hand("R", 35, 0, 115, pitch=-45)
    api.wait(0.3)
    api.curve("R", (35, 0, 65), duration=0.35, pitch=-45)
    api.wait(0.1)
    st_bench, raw_bench = get_weapon_status()
    api.check("городская лавочка блокирует клинок в руке (blockCm > 2, tipZ >= 35)",
              st_bench is not None and st_bench["blockCm"] > 2.0 and st_bench["tip"][2] >= 35.0,
              raw_bench)
    api.shot("anneal_blade_bench_block")
    api.wait(0.15)
    api.head(0, 0, 160, 0, 0, 0)

    # 4. Противник: вибрация при попадании хитбокса + 25% коллизия (проходит насквозь с сопротивлением).
    api.exec_command("SaoTravel.To 7500 7630 9 90")
    api.wait(0.3)
    api.hand("R", 25, 45, 120, pitch=-10)
    api.wait(0.3)
    api.exec_command("SaoTarget.Reset")
    api.exec_command("SaoTarget.Spawn 80")
    spawn = api.wait_for(r"SaoTarget: spawned (\S+)", 3.0)
    api.check("мишень заспавнена для проверки вибрации и 25% коллизии", spawn is not None, spawn or "")

    st_before, _ = get_weapon_status()
    fb_before = st_before["hitFeedback"] if st_before else 0
    haptics_before = count_haptics_in_log()

    # Медленно заводим клинок внутрь мишени (без быстрого взмаха): хитбокс должен завибрировать!
    api.curve("R", (25, 0, 120), duration=0.55, pitch=-10)
    st_inside, raw_inside = get_weapon_status()
    api.check("при попадании хитбокса на противника меч вибрирует (hitFeedback вырос, vibrating=1)",
              st_inside is not None and st_inside["hitFeedback"] > fb_before and st_inside["vibrating"] == 1,
              raw_inside)
    api.check("через противника есть 25% сопротивление (enemyDragCm > 0.5)",
              st_inside is not None and st_inside["enemyDragCm"] > 0.5,
              raw_inside)

    # Быстрый проруб насквозь: меч НЕ останавливается об противника и проходит на другую сторону.
    api.hand("R", 25, 45, 120, pitch=-10)
    api.wait(0.3)
    api.curve("R", (35, -45, 120), duration=0.30, pitch=-10)
    st_after, raw_after = get_weapon_status()
    # При yaw=90 взгляд в +Y, поэтому +Y руки (45) -> -Y руки (-45) идёт от X<7500 к X>7530.
    api.check("меч прошёл сквозь противника на другую сторону (не остановился)",
              st_after is not None and st_after["tip"][0] > 7530.0,
              raw_after)
    api.check("тактильная вибрация контроллера сработала",
              count_haptics_in_log() > haptics_before,
              "haptics before=%d after=%d" % (haptics_before, count_haptics_in_log()))


_rig.run(main)
