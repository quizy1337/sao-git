# SAO VR

VR-игра по Sword Art Online на **Unreal Engine 5.8**, геймплей на C++.

Публичный срез **кода** (без ассетов): меню в мире, инвентарь, прогрессия, боевые скиллы,
звуковая подсистема, HUD и инструменты playtest.

## Что внутри

- `Source/sao_VR/` — игровой модуль: `Menu/`, `Inventory/`, `Progression/`, `Skills/`, `HUD/`,
  `Combat/`, `Audio/`, `Net/`, `VR/` и другие системы.
- `Config/` — настройки проекта и игровые ini-секции.
- `Docs/` — контракты систем, планы и замеры производительности.
- `Tools/playtest/` — сценарии автоматической проверки через PlaytestRig.
- `Plugins/PlaytestRig*/Source/` — исходники плагина автоматизации.

## Чего нет

Каталог `Content/` (модели, текстуры, уровни, Niagara, звуки — около 12 ГБ) и бинарные
инструменты из `Tools/` в публичный репозиторий не включены: GitHub не принимает такой объём
одним push. Для запуска проекта нужен локальный `Content/` из рабочей копии.

## Сборка

```powershell
& "C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat" `
  sao_VREditor Win64 Development -Project="<path>\sao_VR.uproject" -WaitMutex
```

## Проверка меню

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\playtest\run_script.ps1 `
  -Script Tools\playtest\scenarios\menu_bugs.py -TimeoutSec 600
```

## Последние изменения меню

- **Appraisal** — отдельное окно предпросмотра предмета с 3D-моделью (SceneCapture2D +
  рендер-таргет), вызывается кнопкой Preview на строке инвентаря.
- **Player Growth** — меню прокачки по референсу: карточка статов, граф Attribute Matrix,
  `Upgrade STR` / `Upgrade AGI`, счётчик очков навыков.

Подробности и решения прошлых сессий — в `AGENTS.md`.
