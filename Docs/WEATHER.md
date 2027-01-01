# Система погоды, времени суток и ветра — Hunt (UE 5.9)

> Единый источник истины для атмосферного визуала, звука, баллистики и будущих систем сенсорики, следов и сохранений на картах Монтаны (`L_BigHole_32km`, `L_HuntReserve_2500`, `L_HuntTest`, `L_LocomotionGym`, `L_WinchesterRange`).

---

## 1. Архитектура C++ и контента

| Компонент | Файл / Ассет | Назначение |
| :--- | :--- | :--- |
| Типы и снапшоты | `Source/hunt/Public/Weather/HuntWeatherTypes.h` | `EHuntWeatherType` (8 состояний), структуры визуала/ветра/атмосферы, правила переходов, `FHuntWeatherSnapshot`, `FHuntLocalWeatherQueryResult`, версионированный `FHuntWeatherSaveState` (`SchemaVersion = 1`) |
| Профиль климата | `Source/hunt/Public/Weather/HuntWeatherProfile.h`, `Private/Weather/HuntWeatherProfile.cpp`, `/Game/Environment/Weather/DA_HuntWeatherProfile_Montana` | `UPrimaryDataAsset` с географией Big Hole Valley (`45.62° N`, `DayOfYear = 265`, `ElevationDatumZCm = 84000`), суточной кривой температуры, таблицей из 8 пресетов и редакторской валидацией `IsDataValid` |
| Подсистема мира | `Source/hunt/Public/Weather/HuntWeatherSubsystem.h`, `Private/Weather/HuntWeatherSubsystem.cpp` | `UTickableWorldSubsystem`: Марковский цикл смены погоды с детерминированным `FRandomStream`, S-кривые переходы, астрономия солнца, порывистый ветер, намокание/снег, молния и задержанный гром (`distance / 343 м/с`), локальные запросы с учётом высоты и укрытия, синхронизация сцены, MPC, Niagara и аудио |
| Контроллер карты | `Source/hunt/Public/Weather/HuntWeatherController.h`, `Private/Weather/HuntWeatherController.cpp` | Опциональный актор уровня для переопределения профиля, стартовой погоды, времени, скорости времени, ветра и флага презентации без правки C++ |
| Редакторский билдер | `Source/hunt/Private/Weather/HuntWeatherEditorLibrary.h/.cpp`, `Tools/Weather/setup_weather_assets.py`, `Tools/Weather/apply_bighole_lighting.py` | Детерминированная генерация контента погоды и небесного купола `/Game/Environment/Weather/M_HuntSkyDome` (с флагом `--profile-only` / `HUNT_WEATHER_PROFILE_ONLY=1` для обновления `M_HuntSkyDome` и профиля `DA_HuntWeatherProfile_Montana`) и настройка базового редакторского света на `L_BigHole_32km` (`SurveySun`, `SurveySky`, `SurveyAtmosphere`) |
| Автотесты | `Source/hunt/Private/Tests/HuntWeatherTests.cpp` | `Hunt.Weather.Simulation`, `Hunt.Weather.BallisticsWind`, `Hunt.Weather.WorldIntegration` |

---

## 2. Погодные пресеты (Монтана / Big Hole Valley)

| Состояние (`EHuntWeatherType`) | Ветер (база + порыв, м/с) | Видимость (днём, м) | Темп. смещение (°C) | Шум среды `[0..1]` | Смыв следов (`1/ч`) | Осадки / Особенности |
| :--- | :---: | :---: | :---: | :---: | :---: | :--- |
| `Clear` | `2.0 + 1.2` | `3500` | `+2.0` | `0.08` | `0.02` | Ясное небо, высокая видимость, сухой хруст шагов (`1.05x`) |
| `PartlyCloudy` | `3.6 + 2.4` | `2200` | `+0.5` | `0.16` | `0.04` | Стартовый пресет: кучевые облака, живые тени и ветер |
| `Overcast` | `4.5 + 2.8` | `900` | `-2.0` | `0.24` | `0.08` | Характерная пасмурная Монтана, мягкий рассеянный свет |
| `Fog` | `1.1 + 0.7` | `150` | `-3.0` | `0.10` | `0.12` | Плотный долинный туман (`FogDensity = 0.030`), узкий шлейф запаха |
| `LightRain` | `5.4 + 3.2` | `520` | `-3.5` | `0.46` | `1.80` | Морось, намокание поверхности, тихие шаги (`0.78x`) |
| `HeavyRain` | `8.8 + 5.5` | `260` | `-5.0` | `0.78` | `6.00` | Сильный ливень, маскировка шума, быстрое размывание следов |
| `Thunderstorm` | `12.0 + 8.5` | `190` | `-6.0` | `0.92` | `9.00` | Шквалы, грозовые облака, двойные вспышки молнии и задержанный гром |
| `Snow` | `4.2 + 3.0` | `320` | `-13.5` | `0.28` | `1.20` | Снегопад ниже нуля, накопление снега (тает выше `+0.5 °C`), приглушённые шаги (`0.72x`) |

---

## 3. Интеграция с игровыми и визуальными системами

### Рендер, динамическое освещение, облака, туман и MPC
- Подсистема привязывается к существующим акторам сцены (`ADirectionalLight`, `ASkyLight`, `ASkyAtmosphere`, `AVolumetricCloud`, `AExponentialHeightFog`, `AWindDirectionalSource`) без их дублирования; на картах без облаков/тумана (таких как `L_BigHole_32km`) создаются лёгкие transient-акторы презентации без изменения сохранённого `.umap`.
- **Сквозной физический цикл освещения «Рассвет → День → Золотой час → Синий час → Звёздная лунная ночь» (`UpdatePresentation`):**
  - **Раздельные направленные источники Солнца и Луны (`ADirectionalLight`):** основное солнце (`AtmosphereSunLightIndex = 0`) честно опускается к самому горизонту (`+0.86°`) и плавно гаснет с отключением теней ночью (`0 мс` GPU), а выделенный transient-источник Луны (`OwnedMoonLight`, `AtmosphereSunLightIndex = 1`, `7400 K`, мягкие тени `LightSourceAngle = 1.8°` / `SoftAngle = 2.6°`, скрыт днём — `0 мс` GPU) следует по независимой лунной дуге (`EvaluateMoonArc`, поля `MoonElevationDeg` / `MoonAzimuthDeg` в `FHuntWeatherSnapshot`) без скачка теней на сумерках. Сохранены контактные тени (`ContactShadowLength = 0.075`), деликатные лучи сквозь хвою и облегчённые тени облаков (`CloudShadowMapResolutionScale = 0.5`).
  - **Сумеречно-звёздный купол (`/Game/Environment/Weather/M_HuntSkyDome`):** лёгкий `IsSky`-материал на `/Engine/EngineSky/SM_SkySphere` (скрыт днём выше `14°`, `0 мс` GPU днём), объединяющий `SkyAtmosphereViewLuminance` + `SkyAtmosphereLightDiskLuminance` с направленной сумеречной зарёй, поясом Венеры, «синим часом», трипланарным звёздным полем (`T_Sky_Stars` без швов `atan2`), тонкой полосой Млечного Пути и физическим диском Луны с серебристым ореолом, синхронизированным с `OwnedMoonLight`. Захватывается `SkyLight` (`RealTimeCapture`) для естественной подсветки земли в сумерках и ночью.
  - **Небесный свет (`ASkyLight`):** устранено двойное затемнение в золотой час и сумерки, усилен лесной отражённый отскок от земли (`LowerHemisphereColor`, `0 мс` GPU) для читаемости хвойных крон и оружия на всех уровнях графики (включая `Medium` без Lumen и `Epic` с Lumen), `CloudAmbientOcclusion` с адаптивной силой по пресетам.
  - **Атмосфера, объёмные облака и туман (`ASkyAtmosphere`, `AVolumetricCloud`, `AExponentialHeightFog`):** лесное альбедо Монтаны с переходом в снежное, озоновое поглощение (`OtherAbsorptionScale`), многократное рассеяние (`MultiScatteringFactor = 1.25`), динамическое управление морфологией и оптикой облаков (`Layout_CloudType`, `Phase_Controls` для silver lining, `Multiscatter_Controls`, `Noise_Strength`), утренний стелющийся речной туман (`04:30–09:30` в безветренную погоду) и калиброванный `FogHeightFalloff`, сохраняющий фактуру туч в пасмурную погоду и дождь.
  - **Постобработка и экспозиция (`UPostProcessComponent`):** гистограммная автоэкспозиция `AEM_Histogram` (`58..94%`, отсекает слепящие просветы неба в густом лесу), откалиброванный нижний порог `AutoExposureMinBrightness` (`-2.2` днём / `-2.0` в сумерках / `-1.55` ночью, чтобы ночь оставалась глубокой и атмосферной, а не вытягивалась в серый день), `LocalExposure` (`HighlightContrast = 0.78..0.84`, `ShadowContrast = 0.68..0.84`, `DetailStrength = 1.05`), смягчённый плёночный ACES (`FilmSlope = 0.86`, `FilmToe = 0.48`, `FilmShoulder = 0.26`), естественный блум и виньетка (`0.16`).
  - **Просвет луговой травы (`M_BigHoleMeadow`):** переведён на `MSM_TwoSidedFoliage` с мягким `SubsurfaceColor` на верхушках травинок (`Tools/Montana/forest_material.py`) для тёплого контрового света на рассвете и закате.
  - **Базовый свет редактора `L_BigHole_32km`:** обновлён скриптом `Tools/Weather/apply_bighole_lighting.py` (сохранены только 3 always-loaded OFPA-актора `SurveySun`, `SurveySky`, `SurveyAtmosphere`, с сохранением `use_ray_traced_distance_field_shadows = False` для совместимости с `VerifyCanyons`).
- Высота нижней кромки облаков автоматически смещается на `ElevationDatumZCm` (`+840 м` на `L_BigHole_32km`), чтобы облачный слой всегда находился выше долины.
- Обновляются все общие MPC:
  - `/Game/Environment/Weather/MPC_HuntWeather` (`WindDirection`, `WindVelocity`, `WindStrength`, `RainIntensity`, `SnowIntensity`, `SurfaceWetness`, `SnowAccumulation`, `CloudCoverage`, `FogDensity`, `LightningFlash`, `TemperatureC`, `TimeOfDay`, `PrecipitationTint`);
  - `/Game/Environment/Atmosphere/MPC_MontanaFog` (`FogWindDirection`, `FogWindSpeed`, `FogDriftSpeed`, `GroundFogDensity`, `LocalFogIntensity`, `FogAlbedoColor`);
  - `/Game/PN_GrassLibrary/Materials/PN_WindParameters`, `/Game/PN_interactiveSpruceForest/Materials/PN_WindParameters`, `/Game/PN_FoliageCollection/Materials/PN_WindParameters` (`WindDirection` в градусах `0..360` согласован с `PN_WindAnimation`, `WindStrength` масштабируется от скорости ветра).
- Осадки `NS_HuntRain` и `NS_HuntSnow` привязаны к камере игрока, ориентируются по ветру, используют ближнее затухание `PixelDepth` (не перекрывают оптику прицела) и полностью деактивируются при нулевых осадках.

### Баллистика
- `FHuntFlight::Advance` поддерживает необязательный параметр `WindVelocityMps` (по умолчанию `ZeroVector`, полная обратная совместимость): квадратичное аэродинамическое сопротивление вычисляется по скорости пули относительно воздушной массы `V - WindVelocityMps`.
- `UHuntWinchesterComponent::SimulateShots` при активном `bApplyWeatherWind` запрашивает `UHuntWeatherSubsystem::GetWindVelocityAtLocationMps(Flight.PositionCm)`.
- На карте тира `L_WinchesterRange` по умолчанию включается спокойный режим (`Clear`, `0 м/с`, без динамических переходов), чтобы пристрелка и тесты `Hunt.Weapons.Ballistics.Range` оставались детерминированными; ветер на тире можно задать вручную командой `hunt.Weather.Wind`.

### Сенсорика животных, следы и сохранения
- Пространственные запросы `UHuntWeatherSubsystem`:
  - `QueryWeatherAtLocation(WorldLocation, OutResult, bCheckShelter)` — локальная температура с высотным градиентом `-6.5 °C / 1000 м`, ветер с высотным сдвигом и пространственной волной порывов, коэффициент укрытия `ShelterFactor [0..1]` под кронами/навесами;
  - `GetWindVelocityAtLocationMps`, `GetScentDriftVectorAtLocation`, `GetAmbientNoiseMaskingAtLocation`, `GetVisibilityDistanceMetersAtLocation`, `GetTrackWashoutRateAtLocation`, `GetFootstepNoiseScaleAtLocation`.
- Версионированная сериализация `ExportSaveState()` / `ImportSaveState()` (`FHuntWeatherSaveState`, `SchemaVersion = 1`) точно сохраняет прогресс перехода, RNG-состояние, время, день, ветер, влажность и снежный покров.

### Аудио
- Ветер использует существующие лупы `/Game/Audio/Ambient/Starter_Wind05` и `Starter_Wind06`.
- Для дождя и грома сгенерированы временные процедурные звуки собственного скрипта без сторонних зависимостей: `/Game/Audio/Weather/SFX_HuntRainLight`, `SFX_HuntRainHeavy`, `SFX_HuntThunder_01`, `SFX_HuntThunder_02` (подлежат замене на полевые записи на этапе саунд-дизайна). Гром воспроизводится с физической задержкой `DistanceMeters / 343.0` с масштабированием громкости и тона от дистанции.

---

## 4. Игровое меню (F10) и консольные команды (`HUNT_WITH_DEBUG == 1`)

- **Вкладка «Погода и время» в меню настроек (`F10` / `Esc`, команды `HuntGraphics` и `HuntWeatherMenu`):** реализована в `SHuntGraphicsMenu` (вкладка 2 рядом с «Графика») с живым предпросмотром неба и освещения за панелью:
  - ползунки: **Время суток** (`00:00–23:57` + быстрый выбор `Рассвет` / `Утро` / `Полдень` / `Закат` / `Сумерки` / `Ночь`), **Скорость времени** (`0×–240×` + `Идёт / Пауза`), **Погода** (`0..7` + 8 кнопок пресетов), **Облачность** (`0–100%`), **Плотность тумана** (`0–100%`), **Сила дождя** (`0–100%`), **Сила снега** (`0–100%`), **Скорость ветра** (`0–25 м/с` + `Авто`), **Направление ветра** (`0°–360°`);
  - переключатель автосмены погоды (`Выкл. / Вкл.`), кнопки **«Молния»** и **«Сброс правок»**;
  - кнопка **«Применить»** фиксирует изменения обеих вкладок, **«Отмена»** (`Esc` / `F10`) откатывает время, погоду и ручные правки к состоянию на момент открытия меню.

| Команда / Настройка | Назначение |
| :--- | :--- |
| `hunt.Weather.Set <Type> [TransitionSec]` | Установить погоду (`Clear`, `PartlyCloudy`, `Overcast`, `Fog`, `LightRain`, `HeavyRain`, `Thunderstorm`, `Snow`) сразу или с плавным переходом |
| `hunt.Weather.Time <Hours 0..24> [TimeScale]` | Задать время суток и опционально масштаб времени (`0` — пауза) |
| `hunt.Weather.Wind <SpeedMps\|clear> [AzimuthDeg]` | Задать ручной ветер или вернуть автоматический (`clear`) |
| `hunt.Weather.Dynamic <0\|1>` | Выключить или включить автоматические Марковские переходы |
| `hunt.Weather.Lightning [DistanceM] [AzimuthDeg]` | Вызвать вспышку молнии и задержанный гром |
| `hunt.Weather.Status` | Вывести текущую сводку погоды в `LogHuntWorld` |
| `hunt.Weather.HUD <0\|1>` | Показать компактную диагностическую панель погоды и ветра в правом верхнем углу |
| `hunt.Debug.Weather <-1\|0\|1>` | Управление строкой `[Hunt Weather]` в `ShowDebug` (также `Project Settings -> Game -> Hunt Debug -> Show Weather Debug`) |

---

## 5. Перегенерация контентных ассетов и проверка

Перегенерация всех контентных ассетов (`MPC_HuntWeather`, материалы, Niagara, профиль и процедурные звуки) или только профиля `DA_HuntWeatherProfile_Montana` (`HUNT_WEATHER_PROFILE_ONLY=1`):

```powershell
& "$HOME\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "hunt.uproject" /Engine/Maps/Entry -RenderOffscreen -NoSaveConfig -NoSound -NoLiveCoding -NoSplash -unattended -NoSourceControl -ExecutePythonScript="Tools/Weather/setup_weather_assets.py"
```

Обновление базового редакторского освещения на `L_BigHole_32km` (`SurveySun`, `SurveySky`, `SurveyAtmosphere`):

```powershell
& "$HOME\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "hunt.uproject" /Game/Maps/Montana/L_BigHole_32km -nullrhi -NoSaveConfig -NoSound -NoLiveCoding -NoSplash -unattended -NoSourceControl "-ini:EditorPerProjectUserSettings:[/Script/Engine.WorldPartitionEditorPerProjectUserSettings]:bDisableLoadingOfLastLoadedRegions=True" -ExecutePythonScript="Tools/Weather/apply_bighole_lighting.py"
```

Проверено на UE 5.9 (`huntEditor Win64 Development`, `L_BigHole_32km`, `1920×1080`, Epic + Lumen + DLSS Quality `66.667%`, `-game -RenderOffscreen`, RTX 5070 Ti Laptop):
- Автотесты: `Hunt.Weather.Simulation`, `Hunt.Weather.BallisticsWind`, `Hunt.Weather.WorldIntegration` и все 4 теста `Hunt.UI.*` (`7/7 Success`).
- Производительность (`CSV Profiler`, 8 суточных/погодных сценариев от рассвета `06:25` до звёздной ночи `23:00` и густого леса `10:00`): `GPUTime` средний `7.61 мс` (`p95 = 9.42 мс`), отдельные проходы `VolumetricCloud` `0.48 мс`, `VolumetricCloudShadow` `0.27 мс`, `VolumetricFog` `0.29 мс`, `Lights` `0.09 мс`, `LumenReflections` `0.32 мс`, `Postprocessing` `0.26 мс`.
- Ограничения: одиночный режим (без сетевой репликации); процедурные WAV-заглушки дождя/грома; материал ландшафта `M_BigHoleForest` пока не использует `MPC_HuntWeather.SurfaceWetness` / `SnowAccumulation` для шейдерного затемнения/заснеживания земли (параметры уже публикуются в MPC для подключения после согласования в `OPEN_QUESTIONS.md`).
