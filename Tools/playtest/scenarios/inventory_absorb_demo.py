# ВРЕМЕННЫЙ сценарий для записи видео: без cvar, боевые 1.2 с / 2 см.
import api
import _rig


def main():
    api.head(0, 0, 160, 0, 0, 0)
    api.wait(0.4)
    api.exec_command("SaoCombat.Equip R")
    api.wait_for(r"\[SaoCombat\.Equip\] hand=Right grabbed=1", 3.0)
    api.exec_command("SaoMenuOpen")
    api.wait(0.8)
    api.exec_command("SaoInventorySelfTest")
    api.wait(0.2)
    api.exec_command("SaoInventoryStatus")
    api.wait(3.0)


if __name__ == "__main__":
    _rig.run(main)