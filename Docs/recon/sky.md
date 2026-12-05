# Небо в L_TownOfBeginnings: причина чёрного фона и итог попытки с куполом

Дата: 2026-11-19 · автор: агент `sky` (task-7) · статус: **причина найдена; фикс куполом не годится, откатан; карта в исходном виде**

## 1. Симптом

На кадрах от лица игрока (`Saved/Playtests/Shots/tour_*.png`, `sky_check_*.png`)
верхняя треть кадра — чистый чёрный (RGB ≈ 0), при этом дома, деревья и тени
освещены. Замер по кадрам (сетка яркости 16×9): чёрные ячейки идут ровно в области
фона неба, граница чёрного повторяет силуэт крыш — это отсутствующее небо, а не
недорисованная половина кадра.

## 2. Замеры (свежий прогон 19.11 01:50, `-run=pythonscript`, карта загружена)

Скрипт `Tools/city_build/ue_fix_sky.py`, режим `SAO_SKY_MODE=diag` (ничего не меняет).
Сырой лог — `Saved/Logs/sao_VR.log`, строки с префиксом `[SKY]`.

| Что | Значение |
|---|---|
| DirectionalLight | 1 шт., `City_Sun`, hidden=False, loc (0,0,60000), rot pitch −42 yaw 35 |
| sun.mobility / intensity | `MOVABLE` / 8.0, цвет (255,240,214) |
| sun.atmosphere_sun_light | **True**, index 0 |
| SkyAtmosphere | 1 шт., `City_SkyAtmosphere`, hidden=False, MOVABLE, planet-режим, дефолты |
| SkyLight | 1 шт., `City_SkyLight` loc (0,0,30000), MOVABLE, intensity 1.0 |
| sky.real_time_capture / source | True / `SLS_CAPTURED_SCENE`, lower_hemisphere_black=True |
| ExponentialHeightFog | 1 шт. `City_Fog`, density 0.012, height falloff 0.2, volumetric off |
| PostProcessVolume | 1 шт. `City_PPV`, `unbound=True`, **ни одного override экспозиции** |
| CVar | `r.SkyAtmosphere=1`, `r.SupportSkyAtmosphere=1`, `r.Fog=1`, `r.ForwardShading=1`, `r.Substrate=1`, `r.DefaultFeature.AutoExposure=0` |
| Меши выше z=20000 | 0 — сверху небо ничем не перекрыто |

Все гейты на уровне данных выполнены: акторы есть, не скрыты, подвижны, флаг
«Atmosphere Sun Light» включён, CVar'ы включены, экспозиция не перекрыта.

## 3. Причина: forward-шейдинг UE 5.8 не рисует SkyAtmosphere

Проект рендерится в forward (`r.ForwardShading=True` — осознанный PCVR-профиль).
В 5.8 проход атмосферы вызывается только из отложенного пути и с явным запретом
для forward:

`Engine/Source/Runtime/Renderer/Private/DeferredShadingRenderer.cpp:3735`
```cpp
const bool bIsForwardShadingEnabled = IsForwardShadingEnabled(ShaderPlatform);
const bool bRenderSkyAtmosphere = !bHasRayTracedOverlay && bShouldRenderSkyAtmosphere && !bIsForwardShadingEnabled;
```
`.../DeferredShadingRenderer.cpp:3782`
```cpp
if (... && !bRenderSkyAtmosphereInFogSeparateComposition && !IsForwardShadingEnabled(ShaderPlatform)
    && ViewFamily.EngineShowFlags.DeferredAtmospherePass)
{
    RenderSkyAtmosphere(GraphBuilder, SceneTextures);
}
```
Единственный вызов `RenderSkyAtmosphere` — там же (`:3785`); мобильный путь
(`MobileShadingRenderer.cpp`) — не наш случай.

Отсюда: дома освещает DirectionalLight (он в forward работает обычно), а в сцену
не пишется ни атмосфера, ни её аэрозольная перспектива — фон остаётся очищенным
в чёрный. Поэтому `atmosphere_sun_light=True`, интенсивность и поворот солнца
не могли помочь: LUT атмосферы никто не рисует.

Снято как причины (проверено): скрытые акторы, PPV/экспозиция, перекрытие неба
геометрией сверху, `r.SkyAtmosphere`/`r.SupportSkyAtmosphere`, «солнце ниже
горизонта», захват скриншотом (`Playtest.Shot` = `FScreenshotRequest`, не SceneCapture).

## 4. Попытка фикса куполом: сделано и не сработало

Реализация — `Tools/city_build/ue_fix_sky.py`, режимы `diag` / `fix` / `revert`.
Купол: `/Engine/BasicShapes/Sphere` (радиус 50 см, пивот в центре) × 1600 → радиус
800 м, центр (0,0,0); город ±475 м, стена r=500 м, угол 475√2 ≈ 672 м.
Материал `/Game/SaoAssets/Sky/M_SaoSkyDome`: Unlit, TwoSided, Opaque, IsSky.

Проверено два варианта материала:
1. **Градиент** по `PixelNormalWS.z` (lerp горизонт → зенит).
2. **Плоский emissive** (только цвет × интенсивность, 3 ноды) — чтобы исключить
   влияние расчёта нормалей.

Флаги ставились **функциями компонента**: `set_cast_shadow(False)`,
`set_collision_enabled(NO_COLLISION)`, `set_mobility(MOVABLE)`,
`set_affect_dynamic_indirect_lighting(False)`, `affect_indirect_lighting_while_hidden=False`,
`affect_distance_field_lighting=False`, `visible_in_real_time_sky_captures=False`,
`visible_in_reflection_captures=False`, `receives_decals=False`,
`cast_static_shadow/cast_dynamic_shadow/cast_inset_shadow=False`.
Свойства `affect_sky_light` в 5.8 не существует (проверено по `PrimitiveComponent.h`:
есть только `bAffectDynamicIndirectLighting` и `bAffectIndirectLightingWhileHidden`).

Результат обоих вариантов (замер по кадрам sky_check, пиксели):

| Кадр / область | База (без купола) | Градиент | Плоский материал |
|---|---|---|---|
| `sky_check_start` — небо | яркость 32.7, 51.6 % чёрных | 189.5, 0 % | 183.9, 0 % |
| `sky_check_start` — сцена (низ) | 167.1, **0 % чёрных** | 6.3, **80.9 %** | 6.1, **83.9 %** |
| `sky_check_avenue` — сцена | 55.9, 0.2 % | 21.1, **54.1 %** | 21.1, **54.2 %** |

Вывод: небо действительно становится светлым (купол рисуется), но **освещение
города ломается**: дорога/деревья/часть домов уходят в чёрный, у земли остаётся
только синеватый скайлайт (1,6,17). Материал и тени тут ни при чём — градиент и
плоский emissive дают одинаковый результат; значит ломает сама сфера купола
(предположительно её 800-метровые bounds в forward-пути: тени/скайлайт перестают
освещать сцену). При этом правый дом на проспекте остался ровно той же яркости,
что до фикса ((215,210,183) против (217,214,185)) — то есть это не «полное
затмение», а избирательная потеря света; точный механизм до конца не подтверждён.

## 5. Откат (сделан, карта в исходном виде)

Попытка 02:07 → регрессия → материал и купол откатаны 02:20 → контрольный прогон
показал исходный вид. Повторная попытка (плоский материал) 02:24 → та же
регрессия → 02:40 актор купола удалён из текущей карты (`destroy actor` + save,
НЕ восстановление файла — чтобы не потерять кабанов и материал платформы).

Итоговое состояние карты:
- `Content/SaoAssets/City/L_TownOfBeginnings.umap`: **905 120 байт**, mtime
  **2026-11-19 02:40:42**, SHA256 `2572F6E7C5ECF170F22FBAB9EEF1FCFE8DC3705B41BF98221DD9C1F71F320B37`;
- `SAO_SKY_MODE=revert`: `dome actors found = 1 → removing … True → after = 0`,
  `save_current_level -> True`;
- материал `M_SaoSkyDome.uasset` **оставлен ассетом** (в карте не используется);
- кабаны на месте: `SaoBoarCharacter_0` в (6700,6700,130) и `SaoBoarCharacter_1`
  в (8400,6800,130) — подтверждено логом финального прогона;
- финальный `sky_check.py` — PASS, кадры совпадают с базой: `sky_check_start`
  (сцена 167.1, 0.1 % чёрных; небо 35.3, 48.6 % чёрных — чёрное небо вернулось),
  `sky_check_avenue` (сцена 56.1, 0.2 %).

Кадры-доказательства: база — `Backups/sky_check_*_before_20261119-0135.png`,
регрессия с куполом — `Backups/sky_check_*_dome_REGRESSION_0225.png`,
после отката — `Saved/Playtests/Shots/sky_check_*.png` (02:42).
Бэкапы карты: `Backups/L_TownOfBeginnings_before_sky_20261119-014800.umap`
(до купола, но и до сохранения кабанов), `Backups/L_TownOfBeginnings_with_dome_20261119-0207.umap`.

## 6. Что делать дальше (рекомендации)

1. **Небо отдельным проходом, а не геометрией в мире**: рисовать фон неба в
   композиции (второй сцен-капчер/фон в композиторе, полноэкранный unlit-квад
   за камерой в screen-space) — тогда никакая сфера не участвует в тенях/скайлайте.
2. **Проверить deferred-фон**: если фон можно получить отложенным путём (например,
   отдельной камерой/рендер-таргетом), там SkyAtmosphere рисуется штатно; но
   менять PCVR-профиль `r.ForwardShading` нельзя без отдельного решения и замера.
3. Если когда-нибудь снова купол — начинать с малого радиуса и с проверки
   освещения на одном кадре, а не с 800-метровой сферы: регрессия возникает
   именно от масштаба/присутствия сферы и не лечится флагами теней.
4. Скайлайт по-прежнему захватывает чёрный фон (атмосферы нет), поэтому
   рассеянный свет тёмный. Это отдельный вопрос освещения, не «чёрного неба».

## 7. Риски и незакрытое

- Точный механизм регрессии купола не подтверждён: известно, что дело не в
  материале (два разных материала дали одинаковый результат) и не в тенях
  (все флаги выставлялись функциями и читались False перед сохранением).
- В шлеме ничего не проверялось (HMD не подключался), все выводы — по кадрам playtest.
- Чёрное небо в игре остаётся: это ограничение выбранного рендер-пути, а не баг уровня.