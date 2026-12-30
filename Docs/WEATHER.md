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
| Редакторский билдер | `Source/hunt/Private/Weather/HuntWeatherEditorLibrary.h/.cpp`, `Tools/Weather/setup_weather_assets.py` | Детерминированная генерация `MPC_HuntWeather`, `M_HuntRainDrop`, `M_HuntSnowFlake`, `NS_HuntRain`, `NS_HuntSnow`, процедурных звуков и `DA_HuntWeatherProfile_Montana` |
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

### Рендер, облака, туман и MPC
- Подсистема привязывается к существующим акторам сцены (`ADirectionalLight`, `ASkyLight`, `ASkyAtmosphere`, `AVolumetricCloud`, `AExponentialHeightFog`, `AWindDirectionalSource`) без их дублирования; на картах без облаков/тумана (таких как `L_BigHole_32km`) создаются лёгкие transient-акторы презентации без изменения сохранённого `.umap`.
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

## 4. Консольные команды и отладка (`HUNT_WITH_DEBUG == 1`)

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

Перегенерация всех контентных ассетов (`MPC_HuntWeather`, материалы, Niagara, профиль и процедурные звуки):

```powershell
& "$HOME\Epic Games\UE_5.9\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "hunt.uproject" /Engine/Maps/Entry -RenderOffscreen -NoSaveConfig -NoSound -NoLiveCoding -NoSplash -unattended -NoSourceControl -ExecutePythonScript="Tools/Weather/setup_weather_assets.py"
```

Проверено на UE 5.9 (`huntEditor Win64 Development`, `L_BigHole_32km`, `1920×1080`, `-game -RenderOffscreen`, RTX 5070 Ti Laptop):
- Автотесты: `Hunt.Weather.Simulation`, `Hunt.Weather.BallisticsWind`, `Hunt.Weather.WorldIntegration`, `Hunt.Water.BigHole.Confluence`, `Hunt.Weapons.Ballistics.Integration`, `Hunt.Weapons.Ballistics.Range` — все `Success`.
- Стоимость погодных проходов GPU (`CSV Profiler`): `VolumetricCloud` `0.60–1.57 мс`, `VolumetricCloudShadow` `0.21–0.44 мс`, `VolumetricFog` `0.88–1.34 мс`, `Translucency` (осадки Niagara) `0.06–0.12 мс`; `GameThread` `7.9–9.1 мс`.
- Ограничения: одиночный режим (без сетевой репликации); процедурные WAV-заглушки дождя/грома; материал ландшафта `M_BigHoleForest` пока не использует `MPC_HuntWeather.SurfaceWetness` / `SnowAccumulation` для шейдерного затемнения/заснеживания земли (параметры уже публикуются в MPC для подключения).
