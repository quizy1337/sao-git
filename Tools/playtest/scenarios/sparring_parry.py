# Сценарий приёмки: спарринг-груши (щит + меч), 100% блок щита и парирование меч-меч.
#
# Что проверяет как реальный игрок в VR-риге:
#   1. Обе груши уже стоят на тренировочной площадке рядом с ASaoTargetDummy (без SaoSpar.Spawn);
#   2. SaoSpar.SelfTest -> FAIL 0;
#   3. Взятие стартового меча, подход к груше-щитоносцу, удар в щит:
#      100% остановка (урон по груше = 0, HP 450/450), [playtest] SHIELD BLOCK (искры + звук + отскок);
#   4. Подход к груше-мечнику (4 направления удара с полным проводом), столкновение клинков в бою:
#      [playtest] PARRY # (отскок обоих мечей, искры, CC0 сталь),
#      обоюдная неуязвимость 1.0 с (урон 0 внутри окна, урон проходит после 1.25 с).
import math
import re
import time

import unreal

import api
import _rig


STATUS_RE = re.compile(
    r"\[(?P<idx>\d+)\]\s+(?P<name>\S+)\s+mode=(?P<mode>\w+)\s+"
    r"hp=(?P<hp>[\d.]+)/(?P<max>[\d.]+)\s+anim=(?P<anim>\w+)\s+"
    r"weapon=(?P<weapon>\S+)\s+tip=(?P<tip>[\d.]+)\s+m/s\s+"
    r"shield=(?P<shield>\w+)\s+blocks=(?P<blocks>\d+)"
)


def read_sparring_status():
    api.exec_command("SaoSpar.Status")
    entries = {}
    summary = None
    for line, _ in _rig.read_lines(r"mode=(?:shield|sword)|SaoSpar:\s+\d+\s+pear", 2.5, silent=0.4):
        m = STATUS_RE.search(line)
        if m:
            entries[m.group("mode")] = {
                "name": m.group("name"),
                "hp": float(m.group("hp")),
                "max": float(m.group("max")),
                "anim": m.group("anim"),
                "weapon": m.group("weapon"),
                "tip_mps": float(m.group("tip")),
                "shield": m.group("shield"),
                "blocks": int(m.group("blocks")),
            }
        elif "SaoSpar:" in line and "pear(s)" in line:
            summary = line
    return entries, summary


def get_actor_hp(actor):
    if not actor:
        return None
    return api._call(lambda: float(actor.get_component_by_class(unreal.HealthComponent).get_health()))


def get_player_hp():
    pawn = api.player()
    if not pawn:
        return None
    return api._call(lambda: float(pawn.get_component_by_class(unreal.HealthComponent).get_health()))


def get_shield_center(shield_actor):
    if not shield_actor:
        return None
    return api._call(lambda: shield_actor.get_component_by_class(unreal.SaoShieldGuardComponent).get_shield_center_world())


WEAPON_STATUS_RE = re.compile(
    r"\[SaoWeapon\.Status\].*?blockActor=(?P<blockActor>\S+)\s+blockCm=(?P<blockCm>[\d.]+).*?"
    r"loc=\((?P<lx>[-\d.]+) (?P<ly>[-\d.]+) (?P<lz>[-\d.]+)\).*?"
    r"base=\((?P<bx>[-\d.]+) (?P<by>[-\d.]+) (?P<bz>[-\d.]+)\)"
)


def read_weapon_grip_status():
    api.exec_command("SaoWeapon.Status")
    line = api.wait_for(r"^\[\d{4}\.\d{2}\.\d{2}-[^\]]+\]\[\s*\d+\]LogSaoCombatConsole: Display: \[SaoWeapon\.Status\] mesh=", 3.0) or ""
    m = WEAPON_STATUS_RE.search(line)
    if not m:
        return None, line
    loc = (float(m.group("lx")), float(m.group("ly")), float(m.group("lz")))
    base = (float(m.group("bx")), float(m.group("by")), float(m.group("bz")))
    t = 11.0 / 17.5
    grip = (
        loc[0] + (base[0] - loc[0]) * t,
        loc[1] + (base[1] - loc[1]) * t,
        loc[2] + (base[2] - loc[2]) * t,
    )
    return {"blockActor": m.group("blockActor"), "blockCm": float(m.group("blockCm")), "grip": grip}, line


def measure_hand_grip_offset(pose_mesh, space, grip_xyz):
    if not pose_mesh:
        return None

    def _read():
        hand_bone = pose_mesh.get_bone_location_by_name("hand_r", space)
        rel_loc = pose_mesh.get_editor_property("relative_location")
        dx = float(hand_bone.x) - grip_xyz[0]
        dy = float(hand_bone.y) - grip_xyz[1]
        dz = float(hand_bone.z) - grip_xyz[2]
        return (math.sqrt(dx * dx + dy * dy + dz * dz), (float(rel_loc.x), float(rel_loc.y), float(rel_loc.z)))

    return api._call(_read)


def find_pear_locations():
    """Вернуть пару (щитоносец, мечник) по свойству mode (с фолбэком по метке/углу)."""
    pears = api.actors("SaoSparringPear")
    shield_pear = None
    sword_pear = None
    shield_enum = getattr(getattr(unreal, "SaoSparringPearMode", None), "SHIELD", None)
    sword_enum = getattr(getattr(unreal, "SaoSparringPearMode", None), "SWORD", None)
    unresolved = []

    for actor in pears:
        def _inspect(a=actor):
            loc = a.get_actor_location()
            try:
                mode = a.get_editor_property("mode")
            except Exception:
                mode = None
            try:
                label = a.get_actor_label() or a.get_name()
            except Exception:
                label = a.get_name()
            return loc, mode, label

        loc, mode, label = api._call(_inspect)
        if loc is None:
            continue
        if (shield_enum is not None and mode == shield_enum) or (mode is not None and "SHIELD" in str(mode).upper()):
            shield_pear = (actor, loc)
        elif (sword_enum is not None and mode == sword_enum) or (mode is not None and "SWORD" in str(mode).upper()):
            sword_pear = (actor, loc)
        elif "SHIELD" in str(label).upper():
            shield_pear = (actor, loc)
        elif "SWORD" in str(label).upper():
            sword_pear = (actor, loc)
        else:
            unresolved.append((actor, loc))

    if (shield_pear is None or sword_pear is None) and unresolved:
        unresolved.sort(key=lambda pair: _rig.to_hand(pair[1])[1])
        if shield_pear is None and unresolved:
            shield_pear = unresolved.pop(0)
        if sword_pear is None and unresolved:
            sword_pear = unresolved[-1]
    return shield_pear, sword_pear


def actor_forward_xy(actor):
    """Единичный вектор вперёд актора в горизонтальной плоскости XY."""
    fwd = api._call(lambda: actor.get_actor_forward_vector())
    fx, fy = float(fwd.x), float(fwd.y)
    length = math.hypot(fx, fy)
    if length < 1e-4:
        return (1.0, 0.0)
    return (fx / length, fy / length)


def _wrap_deg(angle):
    return (angle + 180.0) % 360.0 - 180.0


def turn_to_point(target_point, tolerance_deg=3.0, timeout_sec=6.0):
    """Плавно повернуть пешку правым стиком лицом к target_point (VROrigin + руки + камера)."""
    deadline = time.time() + timeout_sec
    while time.time() < deadline:
        cam = api.camera_location()
        yaw = api.player_yaw()
        if cam is None or yaw is None:
            api.wait(0.06)
            continue
        dx = float(target_point.x) - float(cam.x)
        dy = float(target_point.y) - float(cam.y)
        if math.hypot(dx, dy) < 1.0:
            break
        target_yaw = math.degrees(math.atan2(dy, dx))
        delta = _wrap_deg(target_yaw - float(yaw))
        if abs(delta) <= tolerance_deg:
            break
        rate = min(1.0, max(0.25, abs(delta) / 35.0))
        api.stick("R", x=rate if delta > 0.0 else -rate)
        api.wait(0.05)
    api.stick("R", x=0.0)
    api.wait(0.18)


def walk_to_point(goal_x, goal_y, tolerance_cm=18.0, timeout_sec=14.0):
    """Дойти до (goal_x, goal_y) по позиции камеры (tracking origin совпадает с камерой по XY)."""
    deadline = time.time() + timeout_sec
    while time.time() < deadline:
        cam = api.camera_location()
        if cam is None:
            api.wait(0.08)
            continue
        goal_vec = _rig.Vec3(goal_x, goal_y, cam.z)
        tx, ty, _ = _rig.to_hand(goal_vec)
        dist = math.hypot(tx, ty)
        if dist <= tolerance_cm:
            break
        speed = min(1.0, max(0.30, dist / 90.0))
        sx = (ty / max(dist, 1.0)) * speed
        sy = (tx / max(dist, 1.0)) * speed
        api.stick("L", x=sx, y=sy)
        api.wait(0.06)
    api.stick("L", x=0.0, y=0.0)
    api.wait(0.25)


def main():
    api.log("=== sparring_parry: груши на площадке, 100% щит, парирование меч-меч и 1 с иммунитета ===")
    api.head(0, 0, 165, pitch=-6, yaw=0, roll=0)
    api.wait(1.2)

    # 1) Проверяем, что груши УЖЕ стоят на тренировочной площадке (без SaoSpar.Spawn).
    statuses, _ = read_sparring_status()
    api.check("щитоносец уже на площадке при загрузке", "shield" in statuses, str(statuses))
    api.check("мечник уже на площадке при загрузке", "sword" in statuses, str(statuses))
    if "shield" in statuses:
        api.check("щитоносец с поднятым щитом и Idle_Guard",
                  statuses["shield"]["shield"] == "up" and statuses["shield"]["anim"] == "playing",
                  str(statuses["shield"]))
    if "sword" in statuses:
        api.check("мечник играет атаку с мечом",
                  statuses["sword"]["anim"] == "playing" and statuses["sword"]["weapon"] != "None",
                  str(statuses["sword"]))

    shield_pair, sword_pair = find_pear_locations()
    api.check("найдены обе груши в мире", shield_pair is not None and sword_pair is not None,
              f"shield={shield_pair}, sword={sword_pair}")
    if not shield_pair or not sword_pair:
        return

    api.shot("sparring_platform")

    # 2) Внутренний SelfTest.
    api.exec_command("SaoSpar.SelfTest")
    st_line = api.wait_for(r"\[SaoSpar\.SelfTest\] PASS (\d+), FAIL (\d+)", 5.0)
    api.check("SaoSpar.SelfTest выполнен", st_line is not None, str(st_line))
    if st_line:
        api.check("SaoSpar.SelfTest FAIL 0", "FAIL 0" in st_line, st_line)

    # 3) Берём стартовый меч; на время ходьбы держим кисть высоко вверх.
    grabbed, detail = _rig.grab_sword("R")
    api.check("меч взят в правую руку", grabbed, detail)
    if not grabbed:
        return

    api.hand("R", 10, 22, 168, pitch=65)
    api.wait(0.2)

    # 4) Подходим со стороны фронта щита и встаём ровно в 108 см перед центром щита по shield_fwd.
    sfx, sfy = actor_forward_xy(shield_pair[0])
    s_right_x, s_right_y = -sfy, sfx
    shield_world = get_shield_center(shield_pair[0]) or _rig.Vec3(
        shield_pair[1].x + sfx * 35.0 - s_right_x * 15.0,
        shield_pair[1].y + sfy * 35.0 - s_right_y * 15.0,
        134.0,
    )
    walk_to_point(shield_world.x + sfx * 200.0, shield_world.y + sfy * 200.0)
    walk_to_point(shield_world.x + sfx * 108.0, shield_world.y + sfy * 108.0)
    turn_to_point(shield_world)
    api.head(0, 0, 165, pitch=-6, yaw=0, roll=0)
    api.wait(0.15)

    sh_x, sh_y, sh_z = _rig.to_hand(shield_world)
    api.log(f"shield tracking target: ({sh_x:.1f}, {sh_y:.1f}, {sh_z:.1f})")

    # Опускаем меч в замах справа ВНЕ зоны щита (Y = sh_y + 52), а не телепортируем в грушу.
    hand_x = max(20.0, min(55.0, sh_x - 58.0))
    z_aim = max(126.0, min(146.0, sh_z))
    api.hand("R", hand_x, sh_y + 52.0, z_aim, pitch=0)
    api.wait(0.22)
    api.shot("sparring_shield_before")

    block_line = None
    for attempt in range(3):
        sh_x, sh_y, sh_z = _rig.to_hand(shield_world)
        hand_x = max(20.0, min(55.0, sh_x - 54.0))
        z_aim = max(126.0, min(146.0, sh_z))
        api.hand("R", hand_x, sh_y + 50.0, z_aim, pitch=0)
        api.wait(0.12)
        api.curve("R", (hand_x + 14.0, sh_y - 26.0, z_aim), duration=0.16, pitch=0)
        block_line = api.wait_for(r"\[playtest\] SHIELD BLOCK #\d+", 0.45)
        if block_line:
            break

    api.shot("sparring_shield_block")
    api.check("щит отразил меч с искрами и звуком (SHIELD BLOCK)", block_line is not None, str(block_line))

    api.exec_command("SaoWeapon.Status")
    w_status = api.wait_for(r"\[SaoWeapon\.Status\]", 2.0)
    api.check("коллизия щита остановила клинок игрока (blockActor=ShieldPear)",
              w_status is not None and "SaoSparringPear" in w_status,
              str(w_status))

    after_shield, _ = read_sparring_status()
    if "shield" in after_shield:
        api.check("щит заблокировал >= 1 раз", after_shield["shield"]["blocks"] >= 1, str(after_shield["shield"]))
        api.check("урон по щитоносцу сквозь щит равен 0 (HP 450/450)",
                  abs(after_shield["shield"]["hp"] - after_shield["shield"]["max"]) <= 0.5,
                  str(after_shield["shield"]))

    # 4b) Медленное касание/упор в щит: клинок останавливается, кисть остаётся на рукояти (меч не уходит в воздух).
    pose_mesh = _rig.hand_pose_component("R")
    bone_space = _rig.bone_world_space()
    sh_x, sh_y, sh_z = _rig.to_hand(shield_world)
    z_slow = max(126.0, min(146.0, sh_z))
    api.hand("R", max(5.0, sh_x - 98.0), sh_y + 6.0, z_slow, pitch=0)
    api.wait(0.45)
    st_free, raw_free = read_weapon_grip_status()
    m_free = measure_hand_grip_offset(pose_mesh, bone_space, st_free["grip"]) if st_free else None
    if m_free is not None:
        start_x = max(5.0, sh_x - 98.0)
        end_x = sh_x - 54.0
        for step_idx in range(1, 31):
            frac = step_idx / 30.0
            api.hand("R", start_x + (end_x - start_x) * frac, sh_y + 4.0, z_slow, pitch=0)
            api.wait(0.025)
        api.wait(0.25)
        st_slow, raw_slow = read_weapon_grip_status()
        m_slow = measure_hand_grip_offset(pose_mesh, bone_space, st_slow["grip"]) if st_slow else None
        pose_shift = math.sqrt(sum((m_slow[1][i] - m_free[1][i]) ** 2 for i in range(3))) if m_slow else 0.0
        api.check("при медленном упоре в щит меч блокируется (blockCm > 5)",
                  st_slow is not None and st_slow["blockCm"] > 5.0 and "SaoSparringPear" in st_slow["blockActor"],
                  raw_slow)
        api.check("при медленном упоре в щит меч не уходит из кисти (|delta| < 1.5 см)",
                  m_slow is not None and abs(m_slow[0] - m_free[0]) < 1.5,
                  f"free={m_free[0]:.2f}, slow={m_slow}, pose_shift={pose_shift:.2f}")
        api.check("кисть сдвинулась вместе с рукоятью при упоре в щит (pose_shift > 5 см)",
                  pose_shift > 5.0,
                  f"shift={pose_shift:.2f} free={m_free} slow={m_slow}")
    else:
        api.check("замер кисть-рукоять для медленного упора в щит получен", False, f"{raw_free} / {m_free}")

    # Поднимаем меч вверх и идём к мечнику со стороны его фронта sword_fwd (минуя стол),
    # встаём в 102 см перед ним и разворачиваемся лицом к цели.
    api.hand("R", 10, 22, 168, pitch=65)
    api.wait(0.15)
    wfx, wfy = actor_forward_xy(sword_pair[0])
    walk_to_point(sword_pair[1].x + wfx * 210.0, sword_pair[1].y + wfy * 210.0)
    walk_to_point(sword_pair[1].x + wfx * 102.0, sword_pair[1].y + wfy * 102.0)
    turn_to_point(sword_pair[1])
    api.head(0, 0, 165, pitch=-6, yaw=0, roll=0)
    api.wait(0.15)

    # Ловим клинок мечника на передней дуге взмаха (впереди груди, строго вне 4 задних слотов x<=-24.5).
    parry_line = None
    for cycle in range(12):
        sw_x, sw_y, _ = _rig.to_hand(sword_pair[1])
        hand_x = max(16.0, min(40.0, sw_x - 62.0))
        y_a = sw_y + (32.0 if (cycle % 2 == 0) else -32.0)
        y_b = sw_y + (-32.0 if (cycle % 2 == 0) else 32.0)
        api.hand("R", hand_x, y_a, 118.0, pitch=0)
        api.curve("R", (hand_x + 4.0, y_b, 118.0), duration=0.20, pitch=0)
        parry_line = api.wait_for(r"\[playtest\] PARRY #\d+", 0.35)
        if parry_line:
            break

    t_parry = time.time()
    hp_sword_at_parry = get_actor_hp(sword_pair[0])
    hp_player_at_parry = get_player_hp()
    api.check("клинки столкнулись и сработало парирование (PARRY #)", parry_line is not None, str(parry_line))

    if parry_line:
        # Строго внутри 1.0 с окна: рубим тело мечника на 0.18 с (впереди игрока, вне задних слотов) и собираем события!
        sw_x, sw_y, _ = _rig.to_hand(sword_pair[1])
        slash_x = max(20.0, min(42.0, sw_x - 48.0))
        api.hand("R", slash_x, sw_y + 32.0, 118.0, pitch=-10)
        api.curve("R", (slash_x + 4.0, sw_y - 32.0, 118.0), duration=0.18, pitch=-10)
        recent_lines = api.read_lines(0.25)

        elapsed_in_window = time.time() - t_parry
        hp_sword_in_window = get_actor_hp(sword_pair[0])
        sword_hit_player_in_window = any("BLADE HIT VRPlayerPawn" in ln and "base 18.0" in ln for ln in recent_lines)
        api.check("в окне 1 с иммунитета HP мечника не падает",
                  elapsed_in_window < 1.0 and hp_sword_in_window >= hp_sword_at_parry - 0.5,
                  f"dt={elapsed_in_window:.2f}s before={hp_sword_at_parry}, during={hp_sword_in_window}")
        api.check("в окне 1 с иммунитета меч мечника не наносит урон игроку",
                  not sword_hit_player_in_window,
                  f"dt={elapsed_in_window:.2f}s player_hp={get_player_hp()} (at_parry={hp_player_at_parry})")

        # Отводим клинок вверх, делаем скриншот кадра и дожидаемся конца 1.0 с иммунитета.
        api.hand("R", 10, 22, 168, pitch=65)
        api.shot("sparring_parry")
        api.wait(1.00)

        # Дожидаемся окна, когда меч груши отведён вверх (новая анимация рубит до Z ~ 11 см на Overhead),
        # чтобы честный удар по нижней части бочки не встретил клинок груши.
        open_deadline = time.time() + 1.5
        while time.time() < open_deadline:
            def _sword_hand_z():
                fm = sword_pair[0].get_editor_property("FighterMesh")
                h = fm.get_socket_transform("hand_r", unreal.RelativeTransformSpace.RTS_WORLD).translation
                wpn = sword_pair[0].get_weapon()
                wz = wpn.get_actor_location().z if wpn else h.z
                return (float(h.z), float(wz))
            hz, wz = api._call(_sword_hand_z)
            if hz >= 122.0 and wz >= 115.0:
                break
            api.wait(0.05)

        hp_sword_before_post = get_actor_hp(sword_pair[0])
        sw_x, sw_y, _ = _rig.to_hand(sword_pair[1])
        slash_x = max(20.0, min(40.0, sw_x - 46.0))
        # Режем по нижней половине бочки (Z=52, пока клинок груши поднят), затем уводим руку.
        api.hand("R", slash_x, sw_y + 36.0, 52.0, pitch=0)
        api.wait(0.08)
        api.curve("R", (slash_x + 4.0, sw_y - 36.0, 52.0), duration=0.14, pitch=0)
        api.hand("R", 10, 22, 168, pitch=65)
        api.wait(0.30)

        hp_sword_after = get_actor_hp(sword_pair[0])
        api.check("после истечения 1 с иммунитета урон по мечнику проходит",
                  hp_sword_after < hp_sword_before_post - 1.0,
                  f"before={hp_sword_before_post}, after={hp_sword_after}")

    api.exec_command("SaoParry.Status")
    parry_stat = api.wait_for(r"SaoParry:", 2.0)
    api.check("SaoParry.Status подтвердил parries >= 1",
              parry_stat is not None and ("parries=0" not in parry_stat),
              str(parry_stat))

    _rig.save_json("sparring_parry", {
        "block": block_line,
        "parry": parry_line,
        "parry_stat": parry_stat,
    })


_rig.run(main)
