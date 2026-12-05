"""ProfileGPU на точке спавна (runner2): прогрев -> ProfileGPU -> ожидание -> кадр.

Зачем отдельный файл: `ProfileGPU` — консольная команда БЕЗ аргументов, поэтому её
можно отдать через `api.exec_command` (`ProcessUserConsoleInput` берёт первый токен
как имя объекта, `Engine/Source/Runtime/Core/Private/HAL/ConsoleManager.cpp:3079-3119`),
в отличие от `r.CVar=Value`.

Точка — спавн (`p_final_spawn`): x=-8350 y=12400 gz=2.2 yaw=180, head 160, pitch -10
(те же координаты, что в `city_drawcall_measure.py`; взяты из
`ue_500m_build_level.py spawn_gameplay()`). Камера в этом билде flat (166 см), поэтому
head_z ограничен EYE_CM — для профиля проходов это не важно, важен сам вид.
"""
import api

X, Y, GZ, YAW, HEAD, PITCH = -8350.0, 12400.0, 2.2, 180.0, 160.0, -10.0

api.exec_command("SaoTravel.To %.1f %.1f %.1f %.1f" % (X, Y, GZ, YAW))
api.wait(2.5)
api.head(0, 0, HEAD, PITCH, yaw=YAW)
api.wait(2.5)

cam = api.camera_location()
api.log("[profgpu] CAM = (%.0f, %.0f, %.0f)" % (cam.x, cam.y, cam.z))

# Прогрев: шейдеры/PSO этого вида.
api.wait(6.0)

api.exec_command("ProfileGPU")
api.wait(3.0)
api.shot("p3_profgpu_spawn")
api.log("[profgpu] shot p3_profgpu_spawn")

# Второй профиль — на «остывшем» кадре, чтобы отделить разовый пик от устойчивого.
api.exec_command("ProfileGPU")
api.wait(3.0)

api.finish()