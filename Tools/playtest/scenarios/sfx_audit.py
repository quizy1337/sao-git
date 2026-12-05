# Приёмочный сценарий аудио и низкого HP:
#   1) все 35 событий CC0 загружены в USaoAudioSubsystem (0 пропущенных ассетов);
#   2) реальная игра провоцирует звук на шаги, прыжок/приземление, меч/взмах,
#      кабана (агро, боль, глитч, распад), меню (закрытие), урон/лечение игрока;
#   3) при HP <= 10% включается виньетка (лёгкая, <= 0.25) и сердцебиение, а при лечении гаснут.

import re
import unreal

import api
import _rig

STATUS_LINE_RE = re.compile(
    r"\[SaoAudio\.Status\] loaded=(\d+)/(\d+) events=(\d+)/(\d+) played=(\d+)"
)
EVENT_LINE_RE = re.compile(r"^\s*([A-Za-z]+)\s+variants=(\d+)\s+played=(\d+)\s*$")


def read_audio_status():
    api.exec_command("SaoAudio.Status 1")
    summary = None
    counts = {}
    for line, _ in _rig.read_lines(r"SaoAudio\.Status|variants=\d+\s+played=\d+", 3.0, silent=0.4):
        m = STATUS_LINE_RE.search(line)
        if m:
            summary = {
                "loaded": int(m.group(1)),
                "expected": int(m.group(2)),
                "events": int(m.group(3)),
                "total_events": int(m.group(4)),
                "played": int(m.group(5)),
            }
            continue
        em = EVENT_LINE_RE.search(line.strip())
        if em:
            counts[em.group(1)] = (int(em.group(2)), int(em.group(3)))
    return summary, counts


def read_vignette_state():
    pawn = api.player()
    if not pawn:
        return None

    def _read():
        comps = pawn.get_components_by_class(unreal.PostProcessComponent)
        if not comps:
            return None
        settings = comps[0].get_editor_property("settings")
        audio_playing = any(
            ac.get_name() == "SaoHeartbeatAudio" and ac.is_playing()
            for ac in pawn.get_components_by_class(unreal.AudioComponent)
        )
        return (
            bool(settings.get_editor_property("override_vignette_intensity")),
            float(settings.get_editor_property("vignette_intensity")),
            bool(audio_playing),
        )

    return api._call(_read)


def main():
    summary0, before = read_audio_status()
    api.check("SaoAudio.Status ответил", summary0 is not None, "нет ответа SaoAudio.Status")
    if summary0:
        api.check(
            "все звуковые события загружены без пропусков",
            summary0["events"] == summary0["total_events"] and summary0["loaded"] == summary0["expected"],
            str(summary0),
        )

    # 1. Ходьба по каменному полу (> 80 см хода -> минимум 1-2 шага)
    api.stick("L", y=1.0)
    api.wait(0.95)
    api.stick("L", y=0.0)
    api.wait(0.15)

    # 2. Прыжок + приземление (SpaceBar / OculusTouch_Right_A_Click)
    api.key_press("SpaceBar", 0.12)
    api.wait(1.3)

    # 3. Меч: взять со стола и сделать быстрый взмах
    api.exec_command("SaoCombat.Equip R")
    api.wait_for(r"SaoCombat\.Equip\] hand=", 5.0)
    api.wait(0.25)
    api.hand("R", 25, 45, 115)
    api.wait(0.12)
    api.curve("R", (35, -55, 95), duration=0.22)
    api.wait(0.25)

    # 4. Кабан на 650 см: бег к игроку (копыта + рык), замах и укус (боль игрока), смерть (глитч + осколки)
    api.exec_command("SaoBoar.Spawn 650")
    line = api.wait_for(r"SaoBoar: spawned (\S+)", 3.0)
    boar_name = None
    if line:
        m = re.search(r"SaoBoar: spawned (\S+)", line)
        if m:
            boar_name = m.group(1)
    api.wait(3.2)
    # Рубим рядом с собой
    for _ in range(3):
        api.hand("R", 35, 50, 75)
        api.wait(0.08)
        api.curve("R", (45, -50, 70), duration=0.18)
        api.wait(0.45)

    if boar_name:
        api.exec_command(f"SaoBoar.Dead {boar_name}")
    else:
        api.exec_command("SaoBoar.Dead")
    api.wait_for(r"убит", 4.0)
    api.wait(1.9)  # ждём 1.0 с залагивания + 0.60 с глитча + распад

    # 5. Низкое HP <= 10%: сначала урон игроку (PlayerHurt), затем проверка виньетки + сердцебиения и лечение
    api.exec_command("SaoHpDamage 12")
    api.wait(0.25)
    api.exec_command("SaoHpSet 8")
    api.wait(1.3)
    vig_low = read_vignette_state()
    api.check(
        "виньетка и сердцебиение включены при 8% HP (интенсивность <= 0.25)",
        vig_low is not None and vig_low[0] and 0.04 <= vig_low[1] <= 0.25 and vig_low[2],
        str(vig_low),
    )

    api.exec_command("SaoHpHeal 150")
    api.wait(1.4)
    vig_high = read_vignette_state()
    api.check(
        "виньетка и сердцебиение гаснут после лечения",
        vig_high is not None and (not vig_high[0] or vig_high[1] < 0.02) and not vig_high[2],
        str(vig_high),
    )

    # Проверка смерти игрока и возрождения (PlayerShatter + Revive)
    api.exec_command("SaoHpSet 0")
    api.wait(0.35)
    api.exec_command("SaoHpSet 100")
    api.wait(0.25)

    # 6. Меню: открыть и закрыть (MenuClose)
    api.exec_command("SaoMenuOpen")
    api.wait(0.35)
    api.exec_command("SaoMenuClose")
    api.wait(0.25)

    summary1, after = read_audio_status()
    api.check(
        "суммарно сработали звуки событий",
        summary1 is not None and summary0 is not None and summary1["played"] > summary0["played"],
        f"before={summary0} after={summary1}",
    )

    for ev in ("StepStone", "Jump", "Land", "GrabWeapon", "SwingBlade",
               "Hoof", "BoarRoar", "BoarSnarl", "BoarBite",
               "PlayerHurt", "MobGlitch", "MobShatter", "PlayerShatter",
               "Revive", "Heal", "MenuClose"):
        b_cnt = before.get(ev, (0, 0))[1]
        a_cnt = after.get(ev, (0, 0))[1]
        api.check(f"событие {ev} проигралось в игре", a_cnt > b_cnt, f"{ev}: before={b_cnt} after={a_cnt}")

    # Анти-спам: груша машет ~1 раз/с + 4 маха игрока (~18 махов за 13 с), не по 1 в кадр (было 91)
    swing_delta = after.get("SwingBlade", (0, 0))[1] - before.get("SwingBlade", (0, 0))[1]
    api.check("SwingBlade не спамит каждый кадр", swing_delta <= 25, f"swing_delta={swing_delta}")

    _rig.save_json("sfx_audit", {"before": summary0, "after": summary1, "vignette_low": vig_low, "vignette_high": vig_high})


_rig.run(main)