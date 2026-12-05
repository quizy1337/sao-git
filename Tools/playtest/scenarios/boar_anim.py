# Copyright quizy. Проверка скелетного кабана: клип под состояние FSM + 3-фазная смерть + кадры.
#
# Что доказывает:
#   * у кабана включён скелетный меш (в SaoBoar.Status skel=1);
#   * клип меняется по FSM: Idle -> Run (погоня) -> Attack (удар);
#   * смерть: залагивание 1 с (поза заморожена, не падает на землю) ->
#     сине-бирюзовый глитч-эффект -> исчезновение тела в момент появления бирюзовых осколков;
#   * кадры каждого состояния сохраняются в Saved/Playtests/Shots.
#
# Запуск:
#   cd Tools\playtest
#   .\run_script.ps1 -Script scenarios\boar_anim.py -TimeoutSec 300

import re
import time

import api
import _rig

SPAWN_CM = 320.0

STATUS_RE = re.compile(
    r"\[SaoBoar\.Status\] (?P<name>\S+) hp=(?P<hp>[-\d.]+)/(?P<max>[-\d.]+) "
    r"state=(?P<state>\d+) loc=\((?P<x>-?[\d.]+) (?P<y>-?[\d.]+) (?P<z>-?[\d.]+)\)"
    r"(?:.*?)anim=(?P<anim>\S+)/(?P<rate>[\d.]+) skel=(?P<skel>\d+)"
    r"(?:.*?death=(?P<death>\w+) hidden=(?P<hidden>\d+))?")
SPAWN_RE = re.compile(r"SaoBoar: spawned (\S+) at \((-?[\d.]+) (-?[\d.]+) (-?[\d.]+)\)")

STATE_NAMES = {0: "Idle", 1: "Patrol", 2: "Chase", 3: "Attack", 4: "Return", 5: "Dead"}


def status_of(name, timeout=1.2):
    """SaoBoar.Status -> словарь по одному кабану (или None)."""
    api.exec_command("SaoBoar.Status")
    for _line, match in _rig.read_lines(STATUS_RE.pattern, timeout, silent=0.25):
        if match.group("name") == name:
            return {
                "hp": float(match.group("hp")),
                "max_hp": float(match.group("max")),
                "state": int(match.group("state")),
                "anim": match.group("anim"),
                "rate": float(match.group("rate")),
                "skel": int(match.group("skel")),
                "death": match.group("death") or "none",
                "hidden": int(match.group("hidden")) if match.group("hidden") is not None else 0,
            }
    return None


def wait_anim(name, wanted, timeout=8.0):
    """Ждать, пока у кабана будет нужный клип. Возвращает статус или None."""
    deadline = time.time() + timeout
    last = None
    while time.time() < deadline:
        last = status_of(name, timeout=0.9)
        if last and last["anim"].endswith(wanted):
            return last
        api.wait(0.2)
    return last


def wait_until(target_monotonic):
    rem = target_monotonic - time.monotonic()
    if rem > 0.0:
        api.wait(rem)


def main():
    # Отходим влево от стола с мечом на чистую часть площади, чтобы кабан не упирался
    # в стол и был целиком в центре кадра.
    api.head(0, 0, 160, 0, 0, 0)
    api.stick("L", -1.0, 0.0)
    api.wait(1.4)
    api.stick("L", 0.0, 0.0)
    api.wait(0.2)

    api.exec_command("SaoBoar.Spawn %.0f" % SPAWN_CM)
    line = api.wait_for(SPAWN_RE.pattern, 3.0)
    if line is None:
        api.check("кабан заспавнен", False, "нет строки SaoBoar: spawned")
        return
    name = SPAWN_RE.search(line).group(1)
    api.log("кабан: " + name)

    # Сразу замораживаем движение, чтобы снять чистый кадр на дистанции.
    api.exec_command("SaoBoar.Freeze %s 1" % name)
    api.wait(0.25)
    st = status_of(name)
    api.check("скелетный меш у кабана включён (skel=1)", bool(st and st["skel"] == 1),
              "status=%s" % (st,))
    api.shot("boar_anim_idle")

    # Разморозка: кабан видит игрока и переходит в погоню (Run) или сразу в атаку.
    api.exec_command("SaoBoar.Freeze %s 0" % name)
    st = wait_anim(name, "Run", timeout=8.0)
    api.check("погоня играет клип Run", bool(st and (st["anim"].endswith("Run") or st["anim"].endswith("Attack"))),
              "state=%s anim=%s rate=%.2f" % (STATE_NAMES.get(st["state"]) if st else "?",
                                              st["anim"] if st else "?", st["rate"] if st else -1))
    api.shot("boar_anim_chase")

    # Атака: ждём состояние Attack и клип Attack.
    st = wait_anim(name, "Attack", timeout=14.0)
    api.check("атака играет клип Attack", bool(st and st["anim"].endswith("Attack")),
              "state=%s anim=%s rate=%.2f" % (STATE_NAMES.get(st["state"]) if st else "?",
                                              st["anim"] if st else "?", st["rate"] if st else -1))
    api.shot("boar_anim_attack")

    # Отходим на 2.2 м назад, чтобы кабан при смерти был целиком в кадре, а не вплотную к камере.
    api.exec_command("SaoBoar.Freeze %s 1" % name)
    api.stick("L", 0.0, -1.0)
    api.wait(0.95)
    api.stick("L", 0.0, 0.0)
    api.wait(0.15)

    # Смерть (прогон 1 — точные кадры всех 3 фаз):
    #   1) залагивание 1.0 с (поза заморожена, не падает на землю);
    #   2) сине-бирюзовый глитч-эффект (1.0 .. 1.6 с);
    #   3) распад на бирюзовые осколки и исчезновение тела (сразу после 1.6 с).
    t0 = time.monotonic()
    api.exec_command("SaoBoar.Dead %s" % name)
    wait_until(t0 + 0.25)
    api.shot("boar_death_lag")
    st_lag = status_of(name)
    api.check("состояние Dead после удара", bool(st_lag and st_lag["state"] == 5),
              "state=%s" % (st_lag["state"] if st_lag else "?"))
    api.check("фаза 1 (Lag): поза заморожена, не играет Anim_Death",
              bool(st_lag and st_lag["death"] == "lag" and st_lag["rate"] == 0.0
                   and not st_lag["anim"].endswith("Death")),
              "status=%s" % (st_lag,))
    api.check("фаза 1 (Lag): тело видимо, осколков ещё нет",
              bool(st_lag and st_lag["hidden"] == 0 and len(_rig.find_actors("SaoDeathShards")) == 0),
              "hidden=%s shards=%d" % (st_lag["hidden"] if st_lag else "?", len(_rig.find_actors("SaoDeathShards"))))

    # Кадр ровно в середине глитч-фазы (без задержки на status_of перед shot).
    wait_until(t0 + 1.18)
    api.shot("boar_death_glitch")

    # Кадр сразу после глитча: тело исчезло, бирюзовые осколки разлетаются.
    wait_until(t0 + 1.72)
    api.shot("boar_death_shards")
    st_shatter = status_of(name)
    shard_actors = _rig.find_actors("SaoDeathShards")
    api.check("фаза 3 (Shattered): тело исчезло, появились бирюзовые осколки",
              bool(st_shatter and st_shatter["death"] == "shattered"
                   and st_shatter["hidden"] == 1 and len(shard_actors) > 0),
              "death=%s hidden=%s shards=%d" % (
                  st_shatter["death"] if st_shatter else "?",
                  st_shatter["hidden"] if st_shatter else "?", len(shard_actors)))

    # Респавн: тело снова видимо и полное HP.
    respawn_line = api.wait_for(r"%s респавнился" % re.escape(name), 14.0)
    api.check("кабан респавнился", respawn_line is not None, respawn_line or "нет строки респавна")
    st_reborn = status_of(name)
    api.check("после респавна тело видимо и полное HP",
              bool(st_reborn and st_reborn["death"] == "none" and st_reborn["hidden"] == 0
                   and abs(st_reborn["hp"] - st_reborn["max_hp"]) < 0.5),
              "status=%s" % (st_reborn,))

    # Прогон 2 (без shot в глитче): проверяем статус и актор ASaoDeathGlitch ровно в фазе Glitch.
    api.exec_command("SaoBoar.Freeze %s 1" % name)
    t1 = time.monotonic()
    api.exec_command("SaoBoar.Dead %s" % name)
    wait_until(t1 + 1.08)
    glitch_actors = _rig.find_actors("SaoDeathGlitch")
    st_glitch = status_of(name)
    api.check("фаза 2 (Glitch): активен глитч-эффект, тело ещё видимо",
              bool(st_glitch and st_glitch["death"] == "glitch" and st_glitch["hidden"] == 0
                   and len(glitch_actors) > 0),
              "death=%s hidden=%s glitch=%d" % (
                  st_glitch["death"] if st_glitch else "?",
                  st_glitch["hidden"] if st_glitch else "?",
                  len(glitch_actors)))


main()
api.finish()
