# Производительность L_HuntReserve_2500

## Запуск

Обычный запуск после перезапуска UE 5.9 использует `Config/DefaultScalability.ini`. На Epic сохранены Lumen, DLSS Quality, плотность растительности и дальность прорисовки. Обновление уже захваченных страниц Lumen Surface Cache ограничено примерно одной страницей за кадр при стандартном бюджете 300. Захват новых поверхностей сохраняет прежний бюджет. Изменения материалов могут отражаться в непрямом освещении позже. Дискретные LOD статических мешей переключаются примерно вдвое ближе к камере. Уровни Cinematic используют штатные значения обоих параметров.

Для обычного запуска игры без редактора и без ограничений графики используйте `Tools/PlayGame.cmd` — скрипт проверяет сборку C++ (`huntEditor Win64 Development`) и открывает основную карту проекта (`L_BigHole_32km`) в режиме `-game` с сохранёнными настройками экрана, апскейлинга, графики и управления из `GameUserSettings.ini` (меню открывается по `F10` / `Esc`). При необходимости разрешение и режим экрана можно временно переопределить аргументами запуска (`-fullscreen`, `-windowed`, `-ResX=...`, `-ResY=...`), а другую карту — её путём.

Для максимального FPS запустите `Tools/PlayMaxFPS.cmd` на Windows с установленным UE 5.9 и собранным модулем huntEditor. Скрипт запускает карту проекта в окне 1920×1080. Только в этом процессе отключаются VSync, лимит FPS, непрямое освещение и отражения Lumen. DLSS использует внутренние 960×540. Упрощаются направленные тени, статические меши раньше переходят на следующие LOD. Объекты с заданным MaxDrawDistance могут исчезать раньше из-за `r.ViewDistanceScale=0.55`. Для возврата к обычному режиму закройте игру и запустите её стандартным способом.

## Замеры

Core Ultra 9 275HX, RTX 5070 Ti Laptop, 32 ГБ ОЗУ, UE 5.9.0 Development Editor в режиме `-game`, D3D12. Редактор оставался открыт. Для сравнения нужны минимум 1350 кадров с `-RenderOffscreen -NoSound -NoVSync -csvGpuStats -ExitAfterCsvProfiling` и вывод 1920×1080. Игрок неподвижен на старте у озера. Базовые группы качества Epic, туман карты High. Для каждого профиля взяты кадры 380–599, 675–844 и 1040–1329 одного запуска. Это исключает прогрев, захват скриншота и переключение статистики. Средний FPS равен 1000 / среднее время кадра в мс. P95 показывает время, в которое укладываются 95% кадров.

| Режим | FPS | Кадр, мс | P95, мс | GPU, мс | Game Thread, мс | Render Thread, мс | Локальная видеопамять, МБ | Draw calls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Исходный Epic | 35,5 | 28,13 | 43,7 | 27,11 | 5,02 | 28,13 | 7064 | 1569 |
| Обновлённый Epic | 55,0 | 18,17 | 19,8 | 17,54 | 5,29 | 18,17 | 7139 | 1515 |
| PlayMaxFPS | 72,1 | 13,87 | 15,5 | 13,01 | 4,83 | 13,87 | 6076 | 1505 |

На Epic среднее время `GPU/LumenSceneUpdate` снизилось с 5,74 до 0,16 мс, `GPU/Basepass` с 5,68 до 3,45 мс. Для повторного сравнения в той же сессии можно вернуть исходные параметры командами `r.LumenScene.SurfaceCache.CardCaptureRefreshFraction 0.125` и `r.StaticMeshLODDistanceScale 1`. В другой точке после короткой ходьбы к озеру сравнение в одном процессе дало 40,0 FPS с исходными параметрами и 57,0 FPS с новыми.

Результаты относятся к этой сцене. Загрузку карты, редкие рывки при стриминге и производительность упакованной сборки эти цифры не характеризуют.

## Оптимизация L_BigHole_32km (ветка `perf/optimization`)

### Внесённые изменения

1. **Virtual Shadow Maps (VSM) и тени от WPO-растительности** (`Config/DefaultEngine.ini`, `Config/DefaultScalability.ini`):
   - Из `DefaultEngine.ini` удалены жёсткие VSM-параметры, блокировавшие `SetByScalability`, а профили `[ShadowQuality@0..Cine]` перенесены в `DefaultScalability.ini`.
   - На Epic (`ShadowQuality@3`) настроены `r.Shadow.Virtual.ResolutionLodBiasDirectional=0.5`, `ResolutionLodBiasDirectionalMoving=1.0`, `Clipmap.WPODisableDistance.LodBias=0`, `Clipmap.LastCoarseLevel=17`, `MarkCoarsePagesDirectional=2`, `NonNanite.IncludeInCoarsePages=0` и `SMRT.RayCountDirectional=3` / `SamplesPerRayDirectional=2` (`r.Shadow.Virtual.SMRT.MaxRayAngleFromLight=0.16` задан в `DefaultEngine.ini`, так как не имеет флага `ECVF_Scalability`).
2. **Lumen GI, отражения, SSS, туман и неиспользуемая RT-сцена** (`Config/DefaultEngine.ini`, `Config/DefaultScalability.ini`, `UHuntGameUserSettings`):
   - В `[GlobalIlluminationQuality@0..Cine]` отключена сборка неиспользуемой аппаратной RT-сцены при Software Lumen (`r.RayTracing.Scene.BuildMode=0`, `r.RayTracing.Geometry.SkeletalMeshes=0`), на High/Epic отключены дорогие трассировки `TraceMeshSDFs.Allow=0`, `TwoSidedFoliageBackfaceDiffuse=0`, `ScreenTraces.HZBTraversal.FullResDepth=0`, `ShortRangeAO.DownsampleFactor=2`, `DownsampleFactor=24` (Epic) / `32` (High), `TranslucencyVolume.GridPixelSize=64`.
   - В `[ReflectionQuality@2..3]` включены `DownsampleFactor=2`, `SSR.HalfResSceneColor=1`, жёсткий порог шероховатости листвы (`MaxRoughnessToTraceForFoliage=0.10` / `0.05`) и `ScreenSpaceReconstruction.NumSamples=3`.
   - В `[EffectsQuality@0..3]` включён half-res Subsurface Scattering (`r.SSS.HalfRes=1`, `SampleSet=1` на Epic) и перенесён `r.TranslucencyLightingVolume.Dim` (устранено предупреждение `SetByScalability ignored`).
   - В `[TextureQuality@0..Cine]` пул текстур масштабируется от `1024` до `6144` МБ с амортизацией загрузок (`MaxNumTexturesToStreamPerFrame=4`).
3. **Nanite, LOD растительности и синхронизация non-`ECVF_Scalability` CVars** (`Config/DefaultScalability.ini`, `UHuntGameUserSettings`, `AHuntPlayerController`):
   - В `[FoliageQuality@0..Cine]` добавлено масштабирование `foliage.LODDistanceScale` (`0.35 / 0.55 / 0.70 / 0.80 / 1.00`) для более раннего перехода не-Nanite травы и растительности на упрощённые LOD без сокращения дальности прорисовки.
   - `r.Nanite.MaxPixelsPerEdge` (`3.0 / 2.25 / 1.75 / 1.5 / 1.0` по `ViewDistanceQuality`) и `r.Lumen.Reflections.MaxRoughnessToTrace` (`0.15 / 0.15 / 0.20 / 0.25 / 0.40` по `ReflectionQuality`) заданы значениями по умолчанию в `DefaultEngine.ini` и динамически применяются через `UHuntGameUserSettings::ApplyCustomRenderCVars()` (`ECVF_SetByGameOverride`) при старте и нажатии «Применить» в меню — без ошибок `Scalability.ini can only set ECVF_Scalability`.
4. **Оптимизация CPU (Game Thread) и обновлений MPC в C++**:
   - `UHuntFoliageInteractionSubsystem`: кэшируются `UMaterialParameterCollectionInstance` и последнее записанное состояние каждого из 6 слотов — пустые слоты обнуляются один раз при освобождении, а неподвижные акторы не переписывают MPC каждый кадр; сортировка пропускается при `<= 1` акторе; `SpruceBendingMPC` переведён в `UPROPERTY(Transient)`.
   - `AHuntCharacter::UpdateWaterRippleMPC`: кэширован инстанс MPC, запись на суше выполняется один раз при выходе из воды и затем пропускается.
   - `UHuntClimbComponent`: тик отключён по умолчанию (`bStartWithTickEnabled=false`) и включается только во время лазания, доворота после подъёма или удержания прыжка в воздухе.
   - `AHuntWaterRippleSimulator`: добавлен режим сна рендер-таргета волн (симуляция просыпается при поступлении возмущений воды и засыпает с очисткой через 4,5 с бездействия).

### Замеры до и после на `L_BigHole_32km`

RTX 5070 Ti Laptop, 1920×1080 (`ScreenPercentage=66.67%`, DLSS Quality Preset K, `grass.CullDistanceScale=2.5`), UE 5.9 Development Editor в режиме `-game -RenderOffscreen -NoSound -NoVSync -csvGpuStats -csvCaptureFrames=420`, усреднение по стабильному окну кадров 320–420. Во время прогонов на GPU присутствовала параллельная фоновая нагрузка сторонних приложений (нормализатор `GPU/DLSS` оставался сопоставимым: `3,79` vs `3,68 мс` на лугу и `3,52` vs `3,50 мс` в лесу); абсолютный FPS без фоновой нагрузки выше (в одиночном разгруженном прогоне густого леса медиана кадра составила `20,25 мс` / `49,4 FPS`, `GPU 16,88 мс`).

| Сцена (`L_BigHole_32km`, Epic) | FPS | Кадр, мс | P95, мс | GPU, мс | Game Thread, мс | Nanite Vis+Base, мс | Shadows (Depth+Proj), мс | Lumen Refl, мс | Deferred Lighting, мс | SSS, мс |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Стартовый луг — до | 26,58 | 37,63 | 54,62 | 31,17 | 8,14 | 4,70 | 4,74 | 1,36 | 1,77 | 1,00 |
| Стартовый луг — после | 31,00 (+16,6%) | 32,26 (-5,37) | 37,55 (-17,07) | 27,53 (-11,7%) | 7,41 (-0,73) | 4,47 | 4,20 | 1,72 | 0,92 (-48%) | 0,43 (-57%) |
| Густой лес — до | 27,02 | 37,01 | 42,36 | 32,92 | 8,06 | 7,23 | 5,49 | 1,97 | 1,68 | 0,85 |
| Густой лес — после | 31,11 (+15,1%) | 32,15 (-4,87) | 36,78 (-5,58) | 26,43 (-19,7%) | 8,37 | 5,51 (-23,8%) | 4,68 (-14,8%) | 1,08 (-45%) | 0,76 (-55%) | 0,61 (-28%) |

Примечание: парный эксперимент с `r.HZBOcclusion=2` и телеметрией `nvidia-smi` показал, что на открытом лугу консервативный HZB-отбор увеличивает число не-Nanite треугольников на `+20%` (`3,85M -> 4,63M`) и ухудшает `Prepass+Basepass` на `+0,7 мс`, поэтому оставлен штатный режим окклюзии (`r.HZBOcclusion=0`). Профиль `r.NGX.DLSS.Preset=5` (CNN Preset E) ускоряет проход DLSS примерно вдвое относительно Transformer Preset K (`11`), но на Epic оставлен Preset K ради сохранения максимальной чёткости хвои и травы.

## Меню настроек

Откройте меню клавишей **F10** или **Esc**. В PIE используйте F10, поскольку Esc может остановить сеанс редактора. Для диагностики доступны команды `HuntGraphics` и `HuntWeatherMenu`. Меню разделено на три вкладки:

1. **«Экран и апскейл»**:
   - **Экран**: режим экрана (`Полный экран` / `Без рамок` / `В окне`), разрешение экрана (список поддерживаемых режимов монитора + быстрый выбор), лимит FPS (`30 / 60 / 90 / 120 / 144 / Без лим.`), вертикальная синхронизация (`VSync`). В PIE размер окна редактора не изменяется — выбранные режим и разрешение сохраняются для запуска игры; в режиме `-game` изменения применяются сразу (`ApplyDisplaySettings(false)`).
   - **Апскейлинг и сглаживание**: выбор метода (`Выкл. (TAA)` / `Unreal TSR` / `NVIDIA DLSS` / `AMD FSR`), отображение статуса поддержки GPU/плагина и расчётного внутреннего разрешения рендера:
     - **NVIDIA DLSS** (`Plugins/DLSS`, NGX `310.9.16`): выбор версии/модели через `r.NGX.DLSS.Preset` (`Авто (SDK)`, `DLSS 3.x CNN E/F`, `DLSS 4.0 Transformer J/K`, `DLSS 4.5 Transformer v2 L/M`), качество (`Авто / DLAA / Качество / Баланс / Произв. / Ультра`), резкость (`0.00–1.00`), `Автоэкспозиция DLSS` (`r.NGX.DLSS.AutoExposure`), `DLSS Ray Reconstruction` (`r.NGX.DLSS.DenoiserMode` через `UDLSSLibrary::EnableDLSSRR`) и выбор модели `DLSS-RR` (`Авто / D / E / F`). На GPU без поддержки DLSS автоматически включается резервный `TSR` с тем же масштабом рендера.
     - **AMD FSR**: выбор версии/провайдера (`Авто / FSR 2.x / FSR 3.1 / FSR 4 (ML)`), качество (`Native AA / Качество / Баланс / Произв. / Ультра`), резкость RCAS (`0.00–1.00`), генерация кадров (`r.FidelityFX.FI.Enabled`, доступна для `FSR 3.1 / FSR 4`) и автоэкспозиция. При установленном плагине AMD FidelityFX (`r.FidelityFX.FSR.*` / `FSR3.*` / `FSR2.*`) параметры применяются напрямую; без установленного плагина FSR настройки сохраняются, а в рендере активируется резервный `TSR` с соответствующим `r.ScreenPercentage` и уведомлением в UI.
     - **Unreal TSR**: пресеты качества (`Натив. / Качество / Баланс / Произв. / Ультра / Свой`) и ручной масштаб рендера (`35%–100%`, шаг `5%`).
2. **«Графика и управление»**:
   - **Графика**: 9 групп качества (`Низко`..`Кино`, где «Ультра» соответствует Epic, «Кино» — Cinematic), включая **«Дальность травы»** (`grass.CullDistanceScale`: `1.00× / 1.50× / 2.00× / 2.50× (Ультра по умолчанию) / 3.25×` с приоритетом `ECVF_SetByGameOverride`, а также ускоренный стриминг тайлов травы `grass.MaxCreatePerFrame=4`, `grass.MaxAsyncTasks=8` в `Config/DefaultEngine.ini`). Сброс CVar-синков после обновления `grass.CullDistanceScale` выполняется в `UHuntGameUserSettings::ApplyNonResolutionSettings()` и `ApplyGrassDistanceScale()` с временным отключением синхронной перегенерации травы (`grass.Enable=0` на время `CallAllConsoleVariableSinks()`, затем восстановление через `Unset(ECVF_SetByTemp)`): это синхронизирует `GrassCVarSinkFunction()` ещё до загрузки `L_BigHole_32km` и предотвращает баг UE 5.9 с синхронной генерацией травы по всей карте при нулевом числе камер на кадре `[0]` (или в `-nullrhi`), когда сохранено значение `GrassDistanceQuality != 3`.
   - **Управление**: раздельная чувствительность мыши без прицела и в прицеле (`0.10–4.00`, шаг `0.05`).
3. **«Погода и время»**:
   - Живой предпросмотр времени суток, скорости времени, пресетов погоды, облачности, тумана, дождя, снега, ветра и молний с откатом всех изменений по «Отмена» (подробнее в [WEATHER.md](WEATHER.md)).

«Применить» сохраняет выбор через `UHuntGameUserSettings` (подкласс `UGameUserSettings`, прописанный в `Config/DefaultEngine.ini`), «Отмена» и повторное нажатие клавиши отбрасывают изменения. В Max FPS недоступны параметры, которые задаёт скрипт запуска (включая апскейлинг, лимит FPS и VSync); настройки экрана, дальности травы и чувствительности мыши остаются активными.

Тесты `Hunt.UI.Graphics.ApplyAndCancel`, `Hunt.UI.Graphics.GrassDistanceSinkSync`, `Hunt.UI.Graphics.UpscalersAndVersions` и `Hunt.UI.WeatherTab.LivePreviewApplyAndCancel` проверяют выбор/отмену/сохранение режима экрана, разрешения, DLSS (версии 3.x/4.0/4.5, качество, резкость, AutoExposure, Ray Reconstruction и пресет DLSS-RR), TSR, FSR (резервный TSR-путь и живой CVar-контракт `r.FidelityFX.FSR.*` / `FI`), дальности травы (включая безопасный сброс CVar-синков без изменения `grass.Enable`), живого предпросмотра погоды и смешивания чувствительности мыши в `AHuntPlayerController::GetEffectiveLookSensitivity()`. Для проверки записи и повторного чтения настроек запустите `UnrealEditor-Cmd.exe` с путём к проекту и параметрами `/Game/Maps/Range/L_WinchesterRange -game -nullrhi -unattended -UserDir="<отдельная папка теста>" -ExecCmds="Automation RunTests Hunt.UI" -TestExit="Automation Test Queue Empty"` без режима Max FPS.

## Пересечения и длительность кадров

Стек зависания проходил через `PerformMovement`, `FScopedMovementUpdate::GetOverlapsAtEnd` и `UPrimitiveComponent::ComponentOverlapComponentImpl`. В быстрой проверке конечного положения UE 5.9 ожидал два валидных физических тела и вызывал `ensure` в `PrimitiveComponent.cpp:3877`. Проект использует `p.EnableFastOverlapCheck=0`, поэтому при наличии пересечений движок повторяет пространственный запрос в конечном положении. События пересечений и блокирующие коллизии сохраняются. На сценах с большим количеством движущихся объектов дополнительный запрос может увеличить нагрузку на CPU.

На уровнях текстур 1–3 загрузка 2D-текстур на GPU распределена по кадрам с лимитом четыре текстуры за кадр. При быстром перемещении детальные mip-уровни могут подгружаться позже. Из `DefaultInput.ini` исключена отладочная привязка Left Shift, которая при удержании в тесте спринта вызывала переключение столбцов отладчика.

Только `PlayMaxFPS.cmd` включает экспериментальную инкрементальную проверку достижимости объектов с мягким бюджетом 2 мс. В UE 5.9 для неё необходим `UE_WITH_GC_BARRIER`, доступный в установленной сборке редактора. В обычной игре и при стандартном запуске редактора используется штатная сборка мусора. Для проверки проекта с новыми плагинами или при подозрении на ошибки времени жизни объектов повторите запуск без этого профиля.

Контрольный маршрут в `L_HuntReserve_2500` выполнялся без второго редактора, 1920×1080, `-game -RenderOffscreen -NoSound -NoVSync -Deterministic -FPS=60 -csvGpuStats -csvCaptureFrames=4130 -ExitAfterCsvProfiling`. Шаг симуляции фиксирован, время кадра измерено по реальному времени CSV Profiler. Удерживались W на кадрах 400–799, D на 800–2149 и A на 2150–3499. Кадры захвата снимков и меню исключены.

| Метрика | Epic до исправления | Epic с полной проверкой, лимитом загрузок и пробным инкрементальным GC | PlayMaxFPS.cmd |
| --- | ---: | ---: | ---: |
| Самый длинный кадр при появлении персонажа, 170–349 | 2099,7 мс | 25,7 мс | 29,9 мс |
| Движение, средний FPS | 57,34 | 57,51 | 80,56 |
| Движение, P99 | 20,47 мс | 20,08 мс | 15,23 мс |
| Движение, самый длинный кадр | 26,06 мс | 26,84 мс | 23,56 мс |
| Движение, Game Thread / GPU | 7,02 / 16,68 мс | 6,66 / 16,67 мс | 6,49 / 11,58 мс |
| Самый длинный кадр в окне GC, 3660–3724 | 89,94 мс | 44,01 мс | 39,08 мс |

По одному прогону на вариант. Во всех трёх за 3100 кадров движения не было кадров дольше 33,3 мс. Пики при появлении персонажа и при сборке мусора измерены отдельно от движения. В Max FPS дополнительно меняется качество графики, поэтому его прирост FPS нельзя приписывать изменению проверки пересечений.

Улучшение относится прежде всего к редким остановкам. В отдельном прогоне со вторым открытым редактором наблюдались задержки GPU при погружении в воду. В журналах также остаются предупреждения создания тел Instanced Skinned Mesh и отсутствующие зависимости анимации и камер, включая `/Game/Misc/SandboxAnimCurveCompressionSettings`.

## Файлы проекта

- Ввод, чувствительность обзора и жизненный цикл меню находятся в `Source/hunt/Public/Player/HuntPlayerController.h` и `Source/hunt/Private/Player/HuntPlayerController.cpp`; сохраняемые пользовательские настройки — в `Source/hunt/Public/Core/HuntGameUserSettings.h` и `Source/hunt/Private/Core/HuntGameUserSettings.cpp` (`GameUserSettingsClassName` в `Config/DefaultEngine.ini`).
- Виджет находится в `Source/hunt/Private/UI/SHuntGraphicsMenu.h` и `SHuntGraphicsMenu.cpp`. Зависимости Slate подключены в `Source/hunt/hunt.Build.cs`. Проверка сохранения находится в `Source/hunt/Private/Tests/HuntGraphicsMenuTests.cpp`.
- Проверка пересечений задаётся в `Config/DefaultEngine.ini`, отладочная привязка в `Config/DefaultInput.ini`, настройки качества, теней, Lumen, LOD растительности и загрузки текстур в `Config/DefaultScalability.ini`. Скрипты запуска находятся в `Tools/PlayGame.cmd` (обычный запуск в режиме игры без ограничений графики), `Tools/PlaySimulate.cmd` (PIE Simulate) и `Tools/PlayMaxFPS.cmd` (профиль Max FPS).
- C++ оптимизации тиков, кэширования MPC и динамического применения CVars находятся в `Source/hunt/Private/Core/HuntGameUserSettings.cpp`, `Source/hunt/Private/Wildlife/HuntFoliageInteractionSubsystem.cpp`, `Source/hunt/Private/Character/HuntCharacter.cpp`, `Source/hunt/Private/Character/HuntClimbComponent.cpp` и `Source/hunt/Private/Water/HuntWaterRippleSimulator.cpp`.
