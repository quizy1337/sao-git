# Probe: каким входом гнётся грип — осью или цифровым кликом.
import api

api.head(0, 0, 160, 0, 0, 0)
api.hand("R", 40, 10, 165, pitch=-20)
api.wait(1.0)


def grasp_line(tag):
    api.exec_command("SaoHandsStatus")
    line = api.wait_for("hand right: anim=", timeout=2.0)
    api.log("%s -> %s" % (tag, line or "нет строки"))


grasp_line("до всего")

api.axis("OculusTouch_Right_Grip_Axis", 1.0)
api.wait(0.6)
grasp_line("после Grip_Axis=1.0")
api.axis("OculusTouch_Right_Grip_Axis", 0.0)
api.wait(0.4)

api.button_down("R", "grip_click")
api.wait(0.6)
grasp_line("после Grip_Click")
api.button_up("R", "grip_click")
api.wait(0.3)

api.axis("ValveIndex_Right_Grip_Axis", 1.0)
api.wait(0.6)
grasp_line("после ValveIndex_Grip_Axis=1.0")
api.axis("ValveIndex_Right_Grip_Axis", 0.0)

api.finish()