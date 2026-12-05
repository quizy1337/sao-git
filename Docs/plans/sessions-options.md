# Онлайн-сессии: что реально доступно на этой машине (EOS vs Steam)

**Задача:** выбрать между EOS и Steam по фактам, а не по привычке: что из онлайн-подсистем действительно поставлено в `UE_5.8.4` на этом диске, что каждая требует от нас, и чего в проекте нет.
**Режим:** read-only по репозиторию. Единственный созданный файл — этот документ. Сборок, запусков движка, установок и правок конфигов не было.
**Проверено:** чтение установленного движка `C:\Program Files\Epic Games\UE_5.8` (5.8.4, CL 58902052, `Engine\Build\Build.version`), `Config/` и `Source/` проекта, состояние диска и реестра Windows, 2026-12-03 10:04–10:16 UTC.
**Обозначения:** `[file:строка]` — прочитано в коде/конфиге движка или проекта; `unverified` — не проверено, сказано вслух; `[neg]` — проверено отрицание (искали и не нашли).

---

## 0. TL;DR

1. **EOS и Steam не включены по умолчанию** в этой установке (`EnabledByDefault=false` у обоих), но **поставлены полностью**: плагин, собранный `UnrealEditor-*.dll` и SDK-бинарник уже на диске. Ставить ничего не нужно — нужно включить и настроить.
2. **Сейчас движок поднимает NULL-подсистему** (fallback, `OnlineSubsystemModule.cpp:205–221`) и `IpNetDriver` (`BaseEngine.ini:343`). У проекта нет ни `DefaultPlatformService`, ни сетевых секций — значит два клиента по LAN/IP можно соединить **сегодня, без аккаунтов и AppID**. Не хватает только кода сессий и репликации.
3. **EOS** требует от нас: аккаунт-организацию Epic + артефакт в Dev Portal (`ClientId`, `ClientSecret`, `ProductId`, `SandboxId`, `DeploymentId`) в `Config/DefaultEngine.ini`. Внешний клиент на машине не нужен.
4. **Steam** требует: запущенный Steam-клиент (на машине стоит) и `SteamDevAppId > 0` (реальный AppID = Steamworks-партнёрство; тестовый обычно 480). `steam_api64.dll` уже лежит в движке и копировать его в проект не надо.
5. **Не смог проверить:** наличие у тебя Epic-организации и кредов, наличие Steamworks-аккаунта и валидность AppID, что EOS-логин проходит в редакторе/в шлеме, что P2P пробивает NAT у вас. Всё это — §9.

---

## 1. Что поставлено в `Engine\Plugins\Online\` (+ соседние ветки)

`EnabledByDefault` — из `.uplugin` каждого плагина; «модуль» — наличие собранной `UnrealEditor-*.dll` для Win64 в этой установке.

| плагин | путь | EnabledByDefault | собранный модуль Win64 |
|---|---|---|---|
| `OnlineSubsystem` | `Online\OnlineSubsystem` | **true** | ядро, грузится всегда |
| `OnlineBase` | `Online\OnlineBase` | **true** | — |
| `OnlineSubsystemUtils` | `Online\OnlineSubsystemUtils` | **true** | `UnrealEditor-OnlineSubsystemUtils.dll` |
| `OnlineSubsystemNull` | `Online\OnlineSubsystemNull` | **true** | `UnrealEditor-OnlineSubsystemNull.dll` |
| `OnlineSubsystemEOS` | `Online\OnlineSubsystemEOS` | false | `UnrealEditor-OnlineSubsystemEOS.dll` |
| `EOSShared` | `Online\EOSShared` | false | — (общая часть EOS) |
| `SocketSubsystemEOS` | `Online\SocketSubsystemEOS` | false | — (зависимость EOS-плагина) |
| `EOSOverlayInputProvider` | `Online\EOSOverlayInputProvider` | false | — |
| `OnlineSubsystemSteam` | `Online\OnlineSubsystemSteam` (v1.2) | false | `UnrealEditor-OnlineSubsystemSteam.dll` |
| `SteamShared` | `Runtime\Steam\SteamShared` | false | — (`SteamShared.Build.cs` → `STEAM_SDK_INSTALLED`) |
| `SteamSockets` | `Runtime\Steam\SteamSockets` | false | — (нужен только для `SteamNetDriver`) |
| `SocketSubsystemSteamIP` | `Online\SocketSubsystemSteamIP` | false | — |
| `OnlineSubsystemGooglePlay` | `Online\Android\...` | true | не активен на Win64 |
| `OnlineSubsystemIOS` | `Online\IOS\...` | true | не активен на Win64 |
| `OnlineServices*` (EOS/EOSGS/EpicCommon/Null/OSSAdapter) | `Online\OnlineServices*` | false | — (новый API `UE::Online`, не OSSv1) |
| `OnlineSubsystemGDK` / `OnlineServicesXbl` / `PlayFabParty` / `GDKNetDriver` | `Online\Microsoft` | false | — |
| `OnlineSubsystemAmazon/Apple/Facebook/Google/Tencent` | `Online\*` | false | — |
| `EOSVoiceChat` / `VoiceChat` / `WebAuth` | `Online\VoiceChat\*`, `Online\WebAuth` | false | — |

Полный список папок — 28 штук, все перечислены выше или в этой строке; `Engine\Plugins\Online\` дополнительно содержит `OnlineFramework`, `OnlineFrameworkCommon` (обе `EnabledByDefault=false`).

---

## 2. Сводная таблица по существу

| подсистема | плагин на диске? | EnabledByDefault | SDK-бинарник в поставке | что нужно от нас (ключи) | блокирующие неизвестные |
|---|---|---|---|---|---|
| **NULL** (`OnlineSubsystemNull`) | да | **true**, `[OnlineSubsystemNull] bEnabled=true` уже в `BaseEngine.ini:2586–2592` | не нужен | ничего: при отсутствии `DefaultPlatformService` движок сам падает в NULL (`OnlineSubsystemModule.cpp:216–221`) | нет для LAN; интернета/инвайтов нет по определению |
| **EOS** (`OnlineSubsystemEOS`) | да | false → включить в `.uproject` | **да**: `Source\ThirdParty\EOSSDK\SDK\Bin\EOSSDK-Win64-Shipping.dll` (19 559 312 Б) и уже разложен в `Engine\Binaries\Win64\` | `[OnlineSubsystem] DefaultPlatformService=EOS`; `[/Script/OnlineSubsystemEOS.EOSSettings]` → `bUseEAS`, `bUseEOSConnect`, `DefaultArtifactName`, `+Artifacts=(ArtifactName,ClientId,ClientSecret,ProductId,SandboxId,DeploymentId,ClientEncryptionKey)` | есть ли у тебя Epic-организация и артефакт (`unverified`); пройдёт ли логин в шлеме (`unverified`); политика Dev Auth (`unverified`) |
| **Steam** (`OnlineSubsystemSteam`) | да | false → включить в `.uproject` | **да**: `Binaries\ThirdParty\Steamworks\Steamv164\Win64\steam_api64.dll` (327 792 Б), грузится из пути **движка** (`SteamSharedModule.cpp:31–34, 253`) | `[OnlineSubsystem] DefaultPlatformService=Steam`; `[OnlineSubsystemSteam] bEnabled=True`, `SteamDevAppId=<id>` | есть ли Steamworks-аккаунт/AppID (`unverified`); статус логина в Steam на машине (`unverified` — клиент не запущен) |
| `IpNetDriver` (не подсистема, но альтернатива сессиям) | в `OnlineSubsystemUtils`, `EnabledByDefault=true` | — | не нужен | уже дефолт: `NetDriverDefinitions GameNetDriver → /Script/OnlineSubsystemUtils.IpNetDriver` (`BaseEngine.ini:343`), `[URL] Port=7777` (`BaseEngine.ini:27–31`) | нет; это прямой connect по IP |

Примечание: `OnlineServicesEOS`/`OnlineServicesNull` — новый интерфейс (`UE::Online`), в проекте не используется и здесь не рассматривается: для сессий по OSSv1 нужен как раз `OnlineSubsystemEOS`.

---

## 3. EOS: что именно надо, чтобы заработало

**Плагин и зависимости.** `OnlineSubsystemEOS.uplugin`: `EnabledByDefault=false`, платформа Win64 разрешена, зависимости — `OnlineSubsystem`, `OnlineSubsystemUtils`, `EOSShared`, `EOSVoiceChat`, `SocketSubsystemEOS`, `EOSOverlayInputProvider`, `VoiceChat`. Собранный `UnrealEditor-OnlineSubsystemEOS.dll` в поставке есть → пересборка плагина не требуется.

**SDK.** Два места, оба уже на диске:
- исходники/либы: `Engine\Source\ThirdParty\EOSSDK\SDK\Bin\EOSSDK-Win64-Shipping.dll` (19 559 312 Б) + `SDK\Lib\EOSSDK-Win64-Shipping.lib`;
- разложенный рантайм: `Engine\Binaries\Win64\EOSSDK-Win64-Shipping.dll` (тот же размер).

`EOSSDK.Build.cs` линкует именно `EOSSDK-<Platform>-Shipping` (`EOSSDK.Build.cs:112–123`, `:295`) и добавляет RuntimeDependency в `Engine\Binaries\Win64\` (`:306`). Отдельного «Editor»-варианта SDK в поставке нет — грузится shipping-бинарь, это норма для 5.8.

**Конфиг.** Класс настроек: `UEOSSettings`, `UCLASS(MinimalAPI, Config=Engine, DefaultConfig)` (`EOSSettings.h:103`), секция ровно `[/Script/OnlineSubsystemEOS.EOSSettings]` (`EOSSettings.cpp:20`). Значения читаются в `GEngineIni`, т.е. `Config/DefaultEngine.ini`. Минимум для сессий:

```ini
[OnlineSubsystem]
DefaultPlatformService=EOS

[/Script/OnlineSubsystemEOS.EOSSettings]
bUseEAS=True
bUseEOSConnect=True
DefaultArtifactName=SaoVRDev
+Artifacts=(ArtifactName="SaoVRDev",ClientId="<client-id>",ClientSecret="<client-secret>",ProductId="<product-id>",SandboxId="<sandbox-id>",DeploymentId="<deployment-id>",ClientEncryptionKey="<64 hex>")
```

- `bUseEAS` — логин в EOS Auth (Epic Account Services), `bUseEOSConnect` — EOS Connect (игровые сервисы, в т.ч. сессии/лобби). Оба по умолчанию `false` (`EOSSettings.h:166–172`, `EOSSettings.cpp:148–149`), без них логина и сессий не будет.
- `Artifacts` — массив структур `FArtifactSettings`; ключ `ClientEncryptionKey`, а не `EncryptionKey`: имя `EncryptionKey` вырезается из шиппинга через `+IniKeyDenylist=EncryptionKey` (`BaseGame.ini:152`, комментарий `EOSSettings.h:62–64`). Парсер принимает оба имени (`EOSSettings.cpp:127–132`), но писать надо `ClientEncryptionKey`.
- Если артефакт не найден, в лог уходит `no settings found` (`EOSSettings.cpp:316–317`), а подсистема не инициализируется: `EOS API failed to initialize!` (`OnlineSubsystemEOSModule.cpp:40–45`).
- `DefaultArtifactName` нужен потому, что `-EpicApp`/`-EpicSandboxId`/`-EpicDeploymentId` приходят только из Epic Games Store; при запуске из редактора или `sao_VR.exe` берётся именно `DefaultArtifactName` (комментарий `EOSSettings.cpp:282–283`).
- `[OnlineSubsystemEOS] bEnabled` в конфиге не обязателен: если ключа нет, `IsEnabled` возвращает `true` (`OnlineSubsystem.cpp:427–486`, лог «bEnabled is not set, defaulting to true»).

**Логин.** Типы креденшелов, которые понимает `UserManagerEOS.cpp:198–228`: `exchangecode` (передаёт Epic Games Launcher), `developer` (Dev Auth Tool — вход без Epic-аккаунта), `password`, `accountportal` (браузерный вход в Epic), `persistentauth` (сохранённый токен), `externalauth` (например Steam-тикет). `ShowAccountPortalUI` жёстко использует тип `accountportal` (`EOSHelpers.cpp:49–55`).

**Чего в поставке нет:** ни одного примера значений. `Engine\Plugins\Online\OnlineSubsystemEOS\Config\DefaultOnlineSubsystemEOS.ini` содержит только `CoreRedirects` (переименование `EncryptionKey → ClientEncryptionKey`); в `Engine\Templates\` ни один шаблон не упоминает EOS/Steam (`[neg]`). Готового конфига «скопировал и работает» в этой установке нет.

---

## 4. Steam: что именно надо, чтобы заработало

**Плагин.** `OnlineSubsystemSteam.uplugin` v1.2, `EnabledByDefault=false`, Win64 в `PlatformAllowList` (arm64 запрещён), зависимости — `OnlineSubsystem`, `OnlineSubsystemUtils`, `SteamShared`. `UnrealEditor-OnlineSubsystemSteam.dll` в поставке есть.

**SDK.** `Engine\Binaries\ThirdParty\Steamworks\Steamv164\Win64\steam_api64.dll` (327 792 Б) + `androidarm64\libsteam_api.so`. `.lib` нет — библиотека грузится динамически: `FSteamSharedModule::GetSteamModulePath()` = `FPaths::EngineDir()/Binaries/ThirdParty/Steamworks/<ver>/Win64/` (`SteamSharedModule.cpp:31–34`), `GetDllHandle(... "steam_api64.dll")` (`:253`). **Копировать DLL в `Binaries\Win64` проекта не нужно и не стоит.**

**Steam-клиент обязателен.** `InitSteamworksClient` берёт handle у `FSteamSharedModule`; если тот невалиден — `bSteamworksClientInitialized=false` (`OnlineSubsystemSteam.cpp:521–523`). В game-only/server-only сборке дополнительно проверяется подписка: не подписан → `Steam User is NOT subscribed, exiting.` и выход из игры (`:560–580`). Итог в логе: `[AppId: %d] Client API initialized %i` (`:583`).

**`steam_appid.txt`.** В **не**-shipping сборках `SteamShared` сам пишет `steam_appid.txt` рядом с исполняемым файлом (`FPlatformProcess::BaseDir()`) из секции `[OnlineSubsystemSteam] SteamDevAppId`; если ключа нет или значение `<= 0` — предупреждение и файл не создаётся (`SteamSharedModule.cpp:65–115`, вызовы `:353, :432`). В shipping этот блок скомпилирован out (`#if !UE_BUILD_SHIPPING ... :65`), т.е. релиз обязан запускаться **из Steam**.

**Конфиг.** Секции в `BaseEngine.ini`:

```ini
; BaseEngine.ini:2510–2519 — defaults
[OnlineSubsystemSteam]
bEnabled=false        ; ← обязательно включить
SteamDevAppId=0       ; ← обязательно > 0
GameServerQueryPort=27015
bInitServerOnClient=false
bRelaunchInSteam=false
GameVersion=1.0.0.0
bVACEnabled=1
bAllowP2PPacketRelay=true
P2PConnectionTimeout=90
```

Наш минимальный набор в `Config/DefaultEngine.ini`:

```ini
[OnlineSubsystem]
DefaultPlatformService=Steam

[OnlineSubsystemSteam]
bEnabled=True
SteamDevAppId=480          ; временно; реальный AppID — из Steamworks
bInitServerOnClient=True   ; listen server должен поднять GameServer API
bRelaunchInSteam=False     ; при True движок перезапускает игру из Steam (SteamAPI_RestartAppIfNecessary)
```

`bEnabled=false` в `BaseEngine.ini:2511` — единственная причина, по которой Steam «включённый плагин, но мёртвый»: плагин зарегистрирует `STEAM_SUBSYSTEM` (`OnlineSubsystemModuleSteam.cpp:88`), а `IOnlineSubsystem::IsEnabled` вернёт `false` и подсистема не создастся.

**P2P vs IP.** В `BaseEngine.ini` есть заготовки `[/Script/OnlineSubsystemSteam.SteamNetDriver]` (`:2521–2522`) и `[/Script/SteamSockets.SteamSocketsNetDriver]` (`:2524–2535`), но **дефолтный** net driver остаётся `IpNetDriver` (`:343`). Для LAN/listen-server по IP менять это не нужно; `SteamNetDriver`+`SteamSockets` нужны только для P2P-соединения через Steam-relay.

**Что на машине фактически есть:**

| факт | значение |
|---|---|
| Steam-клиент | `C:\Program Files (x86)\Steam\steam.exe` — **есть** |
| путь из реестра | `HKCU\Software\Valve\Steam` → `SteamPath = c:/program files (x86)/steam` |
| запущен сейчас | **нет** (`Get-Process steam*` пусто на 10:05 UTC) |
| установленные приложения | `steamapps\appmanifest_{570, 250820, 228980, 546560}.acf`; **нашей игры нет** |
| `steam_appid.txt` в проекте | нет (`[neg]`, поиск по всему дереву) |
| AppID в `Config/` и `.uproject` | нет (`[neg]`) |

Тестовый AppID 480 (Spacewar) — общепринятая практика для проверки Steamworks, но **проверить его валидность отсюда нельзя** (`unverified`, см. §9).

---

## 5. `OnlineSubsystemUtils` и сессии: что есть и чего нет

**Что даёт** (`Engine\Plugins\Online\OnlineSubsystemUtils`, `EnabledByDefault=true`):

- классы для кода на C++: `UCreateSessionCallbackProxy` (`CreateSession(..., int32 PublicConnections, bool bUseLAN, bool bUseLobbiesIfAvailable = true)` — `CreateSessionCallbackProxy.h:25`), `UFindSessionsCallbackProxy` (`FindSessionsCallbackProxy.cpp:46`), `UJoinSessionCallbackProxy`, `UDestroySessionCallbackProxy`, `UOnlineSessionClient` (`OnlineSessionClient.h:23`);
- `IpNetDriver`/`IpConnection` — транспорт по IP, дефолт для `GameNetDriver`;
- `AOnlineBeaconHost`/`AOnlineBeaconClient` + `[/Script/OnlineSubsystemUtils.OnlineBeaconHost] ListenPort=15000` (`BaseEngine.ini:2654–2666`);
- `[/Script/Engine.OnlineEngineInterface] ClassName=/Script/OnlineSubsystemUtils.OnlineEngineInterfaceImpl` (`BaseEngine.ini:365–366`) — именно через него движок зовёт `IOnlineSession`.

**Три уточнения к формулировкам задания — по коду 5.8.4:**

1. **`GameSessionsClass` в 5.8.4 не существует.** Поиск `GameSessionsClass` по `Engine\Source\Runtime\Engine`, `Engine\Plugins\Online`, `Engine\Config` — `[neg]`, 0 совпадений. Есть другое: `AGameModeBase::GameSessionClass` — `UPROPERTY(EditAnywhere)` с типом `TSubclassOf<AGameSession>` (`GameModeBase.h:86–88`), **не** `Config`, задаётся в C++/BP-дефолтах геймода. Реализовывать конфиг-ключ `GameSessionsClass` нельзя — его никто не прочитает.
2. **`MaxSearchResults` — не ini-ключ, а значение по умолчанию в коде: `1`.** `FOnlineSessionSearch::MaxSearchResults` объявлен в `OnlineSessionSettings.h:581`, инициализируется единицей в конструкторе (`:600`). В `BaseEngine.ini` этого ключа нет (`[neg]`). Если не задать руками — вернётся максимум один сервер; для списка из 8 сессий ставить `MaxSearchResults = 8..10` (в `UFindSessionsCallbackProxy` это параметр `MaxResults`).
3. **`OnlineSession` создаётся кодом, а не конфигом.** `UGameInstance::Init` → `GetOnlineSessionClass()` → `NewObject<UOnlineSession>` (`GameInstance.cpp:104–108`), а `GetOnlineSessionClass()` возвращает `UOnlineSession::StaticClass()` (`:1419–1421`). Настраивается только переопределением в потомке `UGameInstance`.

**Ключи, которые реально читаются и пригодятся:**

| ключ | где | смысл |
|---|---|---|
| `DefaultPlatformService` | `[OnlineSubsystem]`, читается `OnlineSubsystemModule.cpp:208` | имя подсистемы; пусто/ошибка → fallback NULL (`:216–221`) |
| `bEnabled` | `[OnlineSubsystem<Name>]`, `OnlineSubsystem.cpp:461` | выключить/включить подсистему; отсутствие ключа = `true` |
| `MaxPlayers=16`, `MaxSpectators=2` | `[/Script/Engine.GameSession]` в `BaseGame.ini:67–69` (`globalconfig`, `GameSession.h:32–37`) | лимит игроков; для coop 8 ставить 8 |
| `Port=7777` | `[URL]`, `BaseEngine.ini:27–31` | порт listen server'а и LAN-бикона (порт берётся из NetDriver: `OnlineSessionInterfaceNull.cpp:47`) |
| `SteamDevAppId` | `[OnlineSubsystemSteam]` | AppID + автозапись `steam_appid.txt` в dev-сборках |
| `bOnlinePIEEnabled`, `Logins` | `[/Script/OnlineSubsystemUtils.OnlinePIESettings]`, `config=EditorPerProjectUserSettings` (`OnlinePIESettings.h:11–29`) | вход в подсистему при PIE; секция живёт в `Config/DefaultEditorPerProjectUserSettings.ini` |

**NumPublicConnections.** `FOnlineSessionSettings::NumPublicConnections` по умолчанию `0` (`OnlineSessionSettings.h:271`) — на 8 игроков его надо выставить явно, иначе сессия создастся «на ноль» слотов.

---

## 6. Что уже есть в проекте (факты)

- **Ноль упоминаний онлайн-подсистем.** Греп по `Config/**/*.ini` и `sao_VR.uproject` по `OnlineSubsystem|Steam|EOS|DefaultPlatformService|OnlineSession` дал единственное совпадение — комментарий «Windows/Steam» в `Config/DefaultEngine.ini:6`. По `Source/**/*.{h,cpp}`: `IOnlineSession|OnlineSubsystem|CreateSession|FindSessions|JoinSession|GetSessionInterface` — **0 совпадений** (`[neg]`).
- **Нет секции `DefaultPlatformService`** в `Config/DefaultEngine.ini` → движок грузит NULL (см. §2). Секций `[OnlineSubsystemSteam]`, `[OnlineSubsystemEOS]`, `[/Script/OnlineSubsystemEOS.EOSSettings]` в проекте нет.
- **Нет `NetDriverDefinitions`** в проекте → действуют движковые: `GameNetDriver → IpNetDriver` (`BaseEngine.ini:343`).
- **Репликация выключена:** `SaoRemoteAvatar.cpp:59` и `SaoCrossWaveActor.cpp:79` — `bReplicates = false`; `VRPlayerPawn` не реплицируется (подробный разбор — `Docs/plans/net-local-only-audit.md`, §0 и §5).
- **Кода переходов нет:** `ServerTravel|ClientTravel|OpenLevel` по `Source/` — 0 совпадений (`[neg]`). Значит «зашёл в сессию → оказался в мире» писать с нуля.
- **Есть собранный исполняемый файл, но нет packaged-сборки:** `Binaries\Win64\sao_VR.exe` (341 867 008 Б) и `UnrealEditor-sao_VR.dll` присутствуют; каталогов `Build\`, `Packaged\`, `Saved\Staging` нет, `steam_appid.txt` нет. То есть запустить два процесса можно (`sao_VR.exe -game`), но это dev-бинарь, не staging.
- **Подходящее место для сессий уже есть по образцу:** `Source/sao_VR/Hostility/SaoHostilitySubsystem.h:25` — `UGameInstanceSubsystem`, живёт в GameInstance и переживает переходы (комментарий там же). Такой же подсистемой логично делать сессии: `GameInstanceClass` в проекте не переопределён (`BaseEngine.ini:13` действует по умолчанию).

---

## 7. Рекомендация для нашего случая

Условия: PCVR, только Windows, listen server, coop 8, выделенного сервера нет, машина разработчика, staging-сборки нет.

### Шаг 0 — то, что уже работает и не является альтернативой EOS/Steam

**NULL-подсистема + `IpNetDriver` + LAN-сессии.** Включено в движке по умолчанию: `[OnlineSubsystemNull] bEnabled=true` (`BaseEngine.ini:2586–2587`), fallback на NULL при пустом `DefaultPlatformService` (`OnlineSubsystemModule.cpp:216–221`), LAN-сессии и биконы в Null реализованы и покрыты движковым тестом (`OnlineSubsystemNullLANTest.cpp:23–27, 54–96`, там же `bIsLanQuery = true`). Ни аккаунтов, ни AppID, ни SDK. На этом пути надо отлаживать репликацию (audit §5–§6), а бэкенд подключать, когда два клиента уже стабильно видят друг друга. Для «двух клиентов на одной машине» достаточно `open 127.0.0.1` (`[URL] Port=7777`).

### Основной вариант: **EOS**

Почему именно он:
1. **Ничего не нужно ставить на машину тестера.** SDK-бинарь и модуль плагина уже в этой установке движка (§3), внешнего клиента, как у Steam, нет.
2. **Нет зависимости от Steam-клиента и AppID.** У нас сейчас нет ни AppID, ни (проверяемо) Steamworks-партнёрства; Steam-клиент на машине есть, но не запущен, и один клиент не даёт двух одновременных логинов — для локального теста двух процессов это реальная помеха.
3. **Бесплатно и без магазина.** EOS даёт сессии/лобби/релей P2P без публикации игры; Steam требует партнёрского аккаунта и AppID.
4. **Windows-only проект** — Win64 в `PlatformAllowList` у плагина, никаких мобильных веток трогать не нужно.

Цена: аккаунт-организация Epic, артефакт в Dev Portal и пять идентификаторов в `DefaultEngine.ini` (§3); логин каждого тестера (`accountportal`) либо Dev Auth. `bUseLobbiesIfAvailable`/лобби на EOS в рантайме не проверял — `unverified`.

### Запасной вариант: **Steam**

Когда: если игра всё равно выходит в Steam (для VR это вероятнее всего) — тогда Steam даёт друзей/инвайты/магазин бесплатно «в комплекте», а конфиг состоит из двух ключей.
Цена: Steamworks-партнёрство и AppID; **Steam-клиент должен быть запущен у каждого**, кто запускает игру (`OnlineSubsystemSteam.cpp:521–523`), а в game-only сборке ещё и подписка на AppID (`:560–580`). Для локального теста двух клиентов нужны два разных Steam-аккаунта.

**Итого:** основной — EOS, запасной — Steam, а отладочный фундамент (два клиента, репликация, LAN) — NULL+IP, который уже включён.

### Чего делать не надо

- Не добавлять `GameSessionsClass` в конфиг — такого ключа в 5.8.4 нет (§5, п. 1).
- Не копировать `steam_api64.dll`/`EOSSDK-Win64-Shipping.dll` в проект — оба грузятся из путей движка.
- Не включать `SteamSockets`/`SteamNetDriver` «на всякий случай»: дефолтный `IpNetDriver` покрывает LAN и прямой connect.
- Не ставить `bEnabled=True` в `[OnlineSubsystemEOS]` «для надёжности» — ключа достаточно в `.uproject`+`DefaultPlatformService`.

---

## 8. Что делать в первую очередь (к двум клиентам в одной сессии)

Порядок такой, что каждый шаг проверяем без бэкенда; бэкенд — только на шаге 5.

1. **Лимит игроков под coop 8.** `Config/DefaultGame.ini`: добавить `[/Script/Engine.GameSession]` с `MaxPlayers=8`, `MaxSpectators=0` (движковый дефолт 16/2 — `BaseGame.ini:67–69`). Проверка: `MaxPlayers` видно в `AGameSession` при старте.
2. **Довести репликацию до «два клиента видят друг друга»** — по шагам §5 `Docs/plans/net-local-only-audit.md`. Файлы: `Source/sao_VR/VRPlayerPawn.cpp` (`bReplicates` только после закрытия гейтов `IsLocalViewerPawn`), `Source/sao_VR/Net/SaoNet.*` (владение/локальный PC), `Source/sao_VR/Net/SaoVRPoseComponent.*` (поза 25 Гц). Проверка: PIE 2 клиента, listening server; либо два процесса + `open 127.0.0.1`.
3. **Подсистема сессий (новый файл).** `Source/sao_VR/Net/SaoSessionSubsystem.{h,cpp}` — `UGameInstanceSubsystem` по образцу `Hostility/SaoHostilitySubsystem.h:25`; внутри `IOnlineSession::CreateSession/FindSessions/JoinSession/DestroySession`, на LAN — `bIsLANQuery=true`, `NumPublicConnections=8`, `MaxSearchResults=8` (в коде, не в ini). Плюс регистрация в `Source/sao_VR/sao_VR.Build.cs` (модуль `OnlineSubsystem`, `OnlineSubsystemUtils`).
4. **Переходы в мир.** Там же: `ServerTravel` на карту из `Config/DefaultEngine.ini:4` (`/Game/SaoAssets/City/L_TownOfBeginnings`) после успешного `CreateSession`, `ClientTravel` по `ConnectString` из результата поиска — сейчас в проекте 0 вызовов travel.
5. **Включить бэкенд.** `sao_VR.uproject` → плагин `OnlineSubsystemEOS` (или `OnlineSubsystemSteam`); `Config/DefaultEngine.ini` → `[OnlineSubsystem] DefaultPlatformService=EOS` + блок `[/Script/OnlineSubsystemEOS.EOSSettings]` из §3 (для Steam — блок из §4, `SteamDevAppId` обязателен). Проверка в логе: для EOS — нет `EOS API failed to initialize!`; для Steam — `[AppId: N] Client API initialized 1`.
6. **Меню Host/Join.** `Source/sao_VR/Menu/SaoVRMenuWidget.{h,cpp}` + `Menu/SaoMenuTypes.h` — две кнопки, вызывающие `SaoSessionSubsystem`; список найденных сессий — из `FindSessions` (по умолчанию вернётся 1 результат, см. §5 п. 2).
7. **Прогон на двух клиентах.** PIE: `Config/DefaultEditorPerProjectUserSettings.ini` → `[/Script/OnlineSubsystemUtils.OnlinePIESettings] bOnlinePIEEnabled=True` + `Logins` (нужно только для входа в бэкенд; для LAN не требуется). Без PIE: два процесса `Binaries\Win64\sao_VR.exe -game -log -abslog=<свой файл>` (dev-бинарь уже есть, §6) или `UnrealEditor.exe <проект> -game`. Проверки PASS — таблица §6 audit'а.

---

## 9. Unverified — что я НЕ смог проверить здесь

1. **Наличие Epic-организации и артефакта** (`ClientId`/`ClientSecret`/`ProductId`/`SandboxId`/`DeploymentId`). В репозитории и на диске кредов нет; Dev Portal из этой сессии не открывался.
2. **Работоспособность EOS-логина** (`accountportal`, `developer`, `persistentauth`) в редакторе и в шлеме. Код прочитан, живой вход не выполнялся — редактор не запускался.
3. **Политика Dev Auth** в вашей организации (нужна ли отдельная client policy, чтобы тестеры входили без Epic-аккаунтов) и **можно ли держать два EOS-логина на одной машине**: persistent-auth кэш пишется в `<UserDir>/<ArtifactId>/<CacheDir>` (`EOSSettings.h:110–116`), возможно перетирание токена между двумя процессами — риск, не проверял.
4. **Наличие Steamworks-аккаунта и валидность AppID**, в том числе тестового 480. Установленные `appmanifest` на машине к нашей игре отношения не имеют.
5. **Текущий статус логина Steam-клиента** (вход выполнен/нет) — клиент не запускался, `Get-Process steam*` пусто.
6. **Прохождение NAT** через EOS P2P / Steam relay из вашей сети: всё проверенное — локальный диск; сетевой прогон не делался.
7. **Лобби EOS** (`bUseLobbiesIfAvailable`): плагин его поддерживает, но поведение в 5.8.4 на этой сборке не проверялось.
8. **Точные формулировки PIE-меню** «Number of Clients / Play As Listen Server» — уже помечено как `unverified` в `Docs/plans/net-local-only-audit.md` §6, повторяю.
9. **Совместимость `sao_VR.exe` из `Binaries\Win64` с `-game`**: файл есть и собран, но запуск не производился.

---

## 10. Источники (что именно прочитано)

**Движок:** `Engine\Build\Build.version`; `Engine\Config\BaseEngine.ini` (27–31, 343, 365–366, 1852–1871, 2490–2500, 2510–2519, 2521–2535, 2580–2592, 2654–2666); `Engine\Config\BaseGame.ini` (67–69, 152); `Engine\Plugins\Online\*\*.uplugin`; `OnlineSubsystem\Source\Private\OnlineSubsystemModule.cpp` (205–221), `OnlineSubsystem.cpp` (64–141, 427–486); `OnlineSubsystemSteam\Source\Private\OnlineSubsystemSteam.cpp` (106–116, 337–354, 503–585), `OnlineSubsystemModuleSteam.cpp:88`; `OnlineSubsystemEOS\Source\OnlineSubsystemEOS\Public\EOSSettings.h` (14–23, 37–67, 103–172), `Private\EOSSettings.cpp` (20, 88–137, 139–212, 258–330), `Private\OnlineSubsystemEOSModule.cpp` (37–45, 88–105), `Private\UserManagerEOS.cpp` (198–228), `Private\EOSHelpers.cpp` (49–55); `Engine\Source\ThirdParty\EOSSDK\EOSSDK.Build.cs`; `SteamShared\Source\SteamShared\Private\SteamSharedModule.cpp` (29–51, 65–129, 253); `OnlineSubsystemUtils\Source\...\OnlinePIESettings.h`; `OnlineSubsystem\Source\Public\OnlineSessionSettings.h` (271, 581, 600); `Engine\Source\Runtime\Engine\Classes\GameFramework\GameModeBase.h` (86–88), `GameSession.h` (32–37); `Engine\Source\Runtime\Engine\Private\GameInstance.cpp` (104–108, 1419–1421); `OnlineSubsystemNull\Source\Private\OnlineSessionInterfaceNull.cpp` (25–53), `Tests\OnlineSessionNullLANTest.cpp` (23–96).

**Диск:** `Engine\Plugins\Online\` (28 папок), `Engine\Binaries\ThirdParty\Steamworks\Steamv164\Win64\`, `Engine\Source\ThirdParty\EOSSDK\SDK\{Bin,Lib}\`, `Engine\Binaries\Win64\`, `C:\Program Files (x86)\Steam\`, `HKCU\Software\Valve\Steam`.

**Проект:** `sao_VR.uproject`; `Config\DefaultEngine.ini` (1–6); `Config\DefaultGame.ini` (секции); `Config\DefaultEditorPerProjectUserSettings.ini`; `Source\sao_VR\{Net,Menu,Hostility}\*`; `Binaries\Win64\`; `Docs\plans\net-local-only-audit.md` (§0, §5, §6).