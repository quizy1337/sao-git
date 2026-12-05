# Copyright quizy. Сценарий: кабан (спавн, агрессия, урон по зонам, смерть, респавн).
#
# Что доказывает:
#   * `SaoBoar.Spawn` реально создаёт ASaoBoarCharacter;
#   * агрессия: кабан сам сокращает дистанцию до игрока (FSM Chase, бег 380 см/с);
#   * удар мечом по кабану даёт `BLADE HIT ... zone=...` и HP падает;
#     зоны считаются по капсуле r=55/hh=70 (ноги <0.4, тело 0.4..0.85, голова >0.85);
#   * смерть -> строка `... убит (...). Осколки: N, респавн через T с`, осколки
#     (ASaoDeathShards) реально появляются в мире;
#   * респавн -> `... респавнился в ...` и HP снова полное.
#
# Нужно от lead (сейчас в коде нет): exec `SaoBoar.Spawn [distanceCm]` и
# `SaoBoar.Dead [name]`; смерть/респавн уже логируются в SaoBoarCharacter.cpp
# (`%s убит (%s). Осколки: %d, респавн через %.1f с`, `%s респавнился в %s`).
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar.py -TimeoutSec 600

import re
import time

import api
import _rig

SPAWN_FAR_CM = 900.0
SPAWN_NEAR_CM = 100.0
DEATH_RE = re.compile(r"(\S+) убит \((\S*)\)\. Осколки: (\d+), респавн через ([\d.]+) с")
RESPAWN_RE = re.compile(r"(\S+) респавнился в \(([-\d.]+) ([-\d.]+) ([-\d.]+)\)")
STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (\S+) hp=([-\d.]+)/([-\d.]+) state=(\d+) "
    r"loc=\((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)"
    r"(?:.*?death=(\w+) hidden=(\d+))?"
    r"(?:.*?beltVis=(\d+) beltFrac=([-\d.]+))?")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")
BREAKDOWN_RE = (
    r"base (?P<base>[\d.]+) x speed (?P<speed>[\d.]+) "
    r"\((?P<speed_mps>[\d.]+) m/s\) x coverage (?P<cov>[\d.]+) \((?P<cov_cm>[\d.]+) cm\) "
    r"x zone (?P<zone>\w+) (?P<zone_mul>[\d.]+) = (?P<final>[\d.]+) "
    r"\(applied (?P<applied>[\d.]+)")

# Высота удара (см от пола) и подпись ожидаемой зоны.
ZONE_SWINGS = [
    (40.0, "Legs", "ноги"),
    (70.0, "Body", "тело"),
    (110.0, "Head", "голова"),
]
# ESaoBoarState: Idle=0, Patrol=1, Chase=2, Attack=3, Return=4, Dead=5.
STATE_CHASE = 2
STATE_ATTACK = 3
STATE_DEAD = 5


def boars():
    return [actor for actor in _rig.find_actors("SaoBoarCharacter") if actor is not None]


def read_boars(timeout=1.2):
    """SaoBoar.Status -> {name: {hp, max_hp, state, loc}} (все кабаны сразу)."""
    api.exec_command("SaoBoar.Status")
    found = {}
    for line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.4):
        found[match.group(1)] = {
            "hp": float(match.group(2)),
            "max_hp": float(match.group(3)),
            "state": int(match.group(4)),
            "loc": (float(match.group(5)), float(match.group(6)), float(match.group(7))),
            "death": match.group(8) or "none",
            "hidden": int(match.group(9)) if match.group(9) is not None else 0,
            "belt_vis": int(match.group(10)) if match.group(10) is not None else None,
            "belt_frac": float(match.group(11)) if match.group(11) is not None else None,
        }
    return found


def spawn_boar(distance_cm):
    """SaoBoar.Spawn <distance>; вернуть (actor, описание)."""
    api.exec_command("SaoBoar.Spawn %.0f" % distance_cm)
    line = api.wait_for(SPAWN_RE.pattern, 3.0)
    api.wait(0.4)
    if line is None:
        names = sorted(read_boars())
        return None, ("нет строки `SaoBoar: spawned <name> at (...)`; кабаны в мире: %s"
                      " (exec `SaoBoar.Spawn <distance>` не реализована?)" % (names,))

    match = SPAWN_RE.search(line)
    name = match.group(1)
    player = api.player_location()
    spawn_world = _rig.Vec3(float(match.group(2)), float(match.group(3)), float(match.group(4)))
    actual = _rig.horizontal_distance_cm(player, spawn_world) if spawn_world else -1.0
    api.check("кабан заспавнен на запрошенной дистанции (%.0f см)" % distance_cm,
              abs(actual - distance_cm) <= 50.0,
              "спавн в %.0f см от игрока" % actual)

    for actor in boars():
        if actor.get_name() == name:
            return actor, line
    return None, "кабан %s есть в логе, но не найден среди акторов SaoBoarCharacter" % name


def swing_at(boar, height_cm, side="R", attempts=2):
    """Взмах поперёк кабана на заданной высоте; вернуть (строка, match) BLADE HIT."""
    hit_re = (r"BLADE HIT %s: " % re.escape(boar.get_name())) + BREAKDOWN_RE
    for attempt in range(attempts):
        loc = api.actor_location(boar)
        hand = _rig.to_hand(loc)
        # Кисть заведомо сбоку от капсулы (r=55 см), лезвие идёт поперёк тела:
        # старт на 70 см вправо — иначе телепорт кисти в позу сам был бы ударом.
        start = (hand[0] - 25.0, hand[1] + 70.0, height_cm)
        api.hand(side, start[0], start[1], start[2], pitch=-10)
        api.wait(0.25)
        api.curve(side, (hand[0] - 10.0, hand[1] - 70.0, height_cm), duration=0.2, pitch=-10)
        line, match = _rig.wait_match(hit_re, 2.0)
        if match is not None:
            return line, match
        api.log("удар по кабану %s не попал, попытка %d" % (boar.get_name(), attempt + 1))
    return None, None


def check_zones(boar):
    name = boar.get_name()
    # Кабан не должен убегать из-под клинка во время замеров зон: замораживаем
    # движение (AI при этом остаётся жив, урон и смерть работают).
    api.exec_command("SaoBoar.Freeze %s 1" % name)
    api.wait(0.2)
    state = read_boars().get(name, {})
    hp_before = state.get("hp", _rig.health_of(boar))
    api.check("HP кабана читается (SaoBoar.Status/UHealthComponent)", hp_before is not None,
              "нет HP у %s" % name)
    if hp_before is None:
        return None

    seen = []
    hits = []
    for height, expected_zone, label in ZONE_SWINGS:
        st = read_boars().get(name, {})
        api.check("у живого кабана виден HP-пояс (beltVis=1)", st.get("belt_vis") == 1,
                  "beltVis=%s beltFrac=%s" % (st.get("belt_vis"), st.get("belt_frac")))
        line, match = swing_at(boar, height)
        if match is None:
            api.check("удар по кабану на высоте %.0f см (%s) попал" % (height, label), False,
                      "нет `BLADE HIT <кабан>: ...` за 2 попытки")
            continue
        zone = match.group("zone")
        applied = float(match.group("applied"))
        seen.append(zone)
        hits.append({"height": height, "zone": zone, "applied": applied})
        api.check("удар по %s на высоте %.0f см дал зону %s" % (label, height, zone),
                  zone == expected_zone,
                  "в логе zone %s (высота попадания — доля роста капсулы 140 см)" % zone)
        api.check("удар по %s снял HP" % label, applied > 0.0, "applied=%.2f" % applied)

        cur_state = read_boars().get(name, {})
        hp = cur_state.get("hp", _rig.health_of(boar))
        if hp is not None:
            api.check("HP кабана уменьшилось после удара по %s" % label, hp < hp_before - 0.01,
                      "было %.1f, стало %.1f" % (hp_before, hp))
            hp_before = hp
        if cur_state.get("belt_frac") is not None and cur_state.get("max_hp", 0) > 0:
            expected_frac = max(0.0, min(1.0, hp / cur_state["max_hp"]))
            api.check("HP-пояс на кабане обновился после удара по %s" % label,
                      cur_state.get("belt_vis") == 1 and abs(cur_state["belt_frac"] - expected_frac) <= 0.02,
                      "beltVis=%s beltFrac=%s expected=%.2f" % (
                          cur_state.get("belt_vis"), cur_state.get("belt_frac"), expected_frac))

    api.check("зоны урона работают (встретились минимум две разные)",
              len(set(seen)) >= 2, "встретились: %s" % seen)
    return {"zones": seen, "hits": hits}


def main():
    api.log("=== boar: спавн, агрессия, урон, смерть, респавн ===")
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.8)

    # Меч должен быть в руке: без этого свип-урон не работает (меч лежит на столе).
    api.exec_command("SaoCombat.Equip R")
    api.wait_for("SaoCombat.Equip] hand=", 5.0)
    api.wait(0.5)

    result = {}

    # 1. Спавн и агрессия.
    far, spawn_detail = spawn_boar(SPAWN_FAR_CM)
    api.check("кабан заспавнен далеко (SaoBoar.Spawn)", far is not None, spawn_detail)
    if far is not None:
        name = far.get_name()
        player = api.player_location()
        dist0 = _rig.horizontal_distance_cm(player, api.actor_location(far))
        api.wait(6.0)
        dist1 = _rig.horizontal_distance_cm(player, api.actor_location(far))
        state = read_boars().get(name, {})
        api.check("кабан перешёл в погоню/атаку (FSM Chase/Attack)",
                  state.get("state") in (STATE_CHASE, STATE_ATTACK),
                  "state=%s, HP=%s" % (state.get("state"), state.get("hp")))
        api.check("кабан агрессивен: сам сокращает дистанцию до игрока",
                  dist1 < dist0 - 80.0,
                  "было %.0f см, через 3 с %.0f см (бег 380 см/с, chase 1200 см)"
                  % (dist0, dist1))
        result["aggro"] = {"dist0": dist0, "dist1": dist1, "state": state.get("state")}

        # 2. Смерть по команде: осколки + респавн.
        api.exec_command("SaoBoar.Dead %s" % name)
        death = api.wait_for(DEATH_RE.pattern, 3.0)
        if death is None:
            api.exec_command("SaoBoar.Dead")
            death = api.wait_for(DEATH_RE.pattern, 2.0)
        api.check("кабан умер и записал осколки/респавн", death is not None,
                  death or "нет `... убит (...). Осколки: N, респавн через T с` —"
                  " exec `SaoBoar.Dead [name]` не реализована?")
        if death is not None:
            t_dead = time.monotonic()
            shards = int(DEATH_RE.search(death).group(3))
            api.check("осколков больше нуля", shards > 0, "Осколки: %d" % shards)
            api.wait(0.25)
            dead_state = read_boars().get(name, {})
            api.check("в статусе кабан мёртв (state=Dead)", dead_state.get("state") == STATE_DEAD,
                      "state=%s" % dead_state.get("state"))
            api.check("во время залагивания тело ещё видимо и осколков нет",
                      dead_state.get("death") == "lag" and dead_state.get("hidden") == 0
                      and len(_rig.find_actors("SaoDeathShards")) == 0,
                      "death=%s hidden=%s shards=%d" % (
                          dead_state.get("death"), dead_state.get("hidden"),
                          len(_rig.find_actors("SaoDeathShards"))))
            api.check("при смерти HP-пояс кабана сразу исчезает (beltVis=0)",
                      dead_state.get("belt_vis") == 0,
                      "beltVis=%s beltFrac=%s" % (dead_state.get("belt_vis"), dead_state.get("belt_frac")))

            # Ждём окончания 1.0 с залагивания + 0.6 с глитча -> распад на бирюзовые осколки (окно 1.6..2.8 с).
            rem = (t_dead + 1.85) - time.monotonic()
            if rem > 0.0:
                api.wait(rem)
            shard_actors = _rig.find_actors("SaoDeathShards")
            after_glitch = read_boars().get(name, {})
            api.check("осколки реально есть в мире (ASaoDeathShards)", len(shard_actors) > 0,
                      "акторов SaoDeathShards: %d (живут DeathShardsLifeSeconds=1.2 с)"
                      % len(shard_actors))
            api.check("тело исчезло сразу после глитча (в момент осколков)",
                      after_glitch.get("death") == "shattered" and after_glitch.get("hidden") == 1
                      and after_glitch.get("belt_vis") == 0,
                      "death=%s hidden=%s beltVis=%s" % (
                          after_glitch.get("death"), after_glitch.get("hidden"), after_glitch.get("belt_vis")))

            respawn = api.wait_for(RESPAWN_RE.pattern, 14.0)
            api.check("кабан респавнился", respawn is not None,
                      respawn or "нет `... респавнился в ...` за 14 с"
                      " (RespawnDelayAfterDeath=8 с)")
            if respawn is not None:
                reborn = read_boars().get(name, {})
                api.check("после респавна HP полное (150), тело и HP-пояс видимы",
                          reborn.get("hp") is not None and reborn.get("hp") > 140.0
                          and reborn.get("hidden") == 0
                          and reborn.get("belt_vis") == 1
                          and (reborn.get("belt_frac") or 0.0) >= 0.99,
                          "HP=%s/%s hidden=%s beltVis=%s beltFrac=%s" % (
                              reborn.get("hp"), reborn.get("max_hp"), reborn.get("hidden"),
                              reborn.get("belt_vis"), reborn.get("belt_frac")))
        api.shot("boar_after_death")

    # 3. Урон по зонам на близком кабане.
    near, near_detail = spawn_boar(SPAWN_NEAR_CM)
    api.check("кабан заспавнен рядом для ударов", near is not None, near_detail)
    if near is not None:
        result["zones"] = check_zones(near)
        api.shot("boar_after_hits")

        # Убираем кабана, чтобы не кусал до конца прогона.
        api.exec_command("SaoBoar.Dead %s" % near.get_name())
        api.wait(0.5)

    _rig.save_json("boar", result)


_rig.run(main)