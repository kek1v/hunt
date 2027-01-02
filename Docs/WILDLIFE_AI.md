# Интеллект дикой косули (Wild Roe Deer AI) — Hunt (UE 5.9)

> Модульная C++-архитектура поведения косули (*Capreolus capreolus*), построенная на реальной этологии и интегрированная с существующими подсистемами погоды (`UHuntWeatherSubsystem`), воды (`UHuntWaterSubsystem`), баллистики (`UHuntWinchesterComponent`) и анимации (`UHuntAnimalAnimInstance`).

---

## 1. Архитектура C++

| Компонент | Файлы | Назначение |
| :--- | :--- | :--- |
| Типы и сериализация | `Source/hunt/Public/Wildlife/HuntWildlifeTypes.h`, `Private/Wildlife/HuntWildlifeTypes.cpp` | `EHuntAnimalAlertLevel`, `EHuntAnimalActivity`, `EHuntAnimalGait`, `EHuntSensoryChannel`, `EHuntStimulusKind`, `FHuntWildlifeStimulus`, `FHuntScentTrailNode`, `FHuntAnimalNeeds`, `FHuntAnimalTemperament`, `FHuntPerceivedThreat`, `FHuntDangerZoneMemory`, версионированный `FHuntAnimalAISaveState` (`SchemaVersion = 1`) |
| Профиль вида (Косуля) | `Source/hunt/Public/Wildlife/HuntRoeDeerProfile.h`, `Private/Wildlife/HuntRoeDeerProfile.cpp` | `UPrimaryDataAsset` с настроенными параметрами дикой косули: 4 аллюра (`BrowseWalk`, `Walk`, `Trot`, `BoundFlee`), панорамное зрение `290°`, слух с маскировкой погодой и рекой, обоняние по ветровому шлейфу, сумеречный график активности, этология тревоги и бегства, редакторская валидация `IsDataValid` |
| Мировая подсистема дикой природы | `Source/hunt/Public/Wildlife/HuntWildlifeSubsystem.h`, `Private/Wildlife/HuntWildlifeSubsystem.cpp` | `UTickableWorldSubsystem`: реестр животных, социальные группы (`GroupId`), шина стимулов (`EmitStimulus`), шлейф запаха охотника (`ScentTrailNodes` + `SampleScentAtLocation`), акустика игрока по походке/воде/влажности, реакция на близкий пролёт пули (`NotifyBulletTrajectorySegment`), подписка на молнии/гром `UHuntWeatherSubsystem::OnLightningStrike`, консольные команды и 3D-отладка |
| Мозг косули | `Source/hunt/Public/Wildlife/HuntRoeDeerAIComponent.h`, `Private/Wildlife/HuntRoeDeerAIComponent.cpp` | `UActorComponent` на `AHuntAnimalCharacter`: ступенчатая по дистанции сенсорика, полифазный сумеречный цикл питания/лёжки/водопоя, эскалация тревоги с гистерезисом, замирание, «лающий» тревожный крик, бегство в укрытие с паузой и оглядкой (`PauseLookBack`), память опасных зон и долговременная настороженность (`Wariness`) |
| Животное и локомоция | `Source/hunt/Public/Wildlife/HuntAnimalCharacter.h`, `Private/Wildlife/HuntAnimalCharacter.cpp` | Режим `EHuntAnimalBehaviorMode::WildAI` (при сохранении совместимости с `Idle`, `PatrolWaypoints`, `RunInPlace`), автоактивация `WildAI` при отсутствии вейпоинтов, 7-лучевой контекстный обход препятствий/склонов/глубокой воды, плавные развороты на месте и динамические параметры `CharacterMovementComponent` по аллюрам |
| Анимационный мост | `Source/hunt/Public/Wildlife/HuntAnimalAnimInstance.h`, `Private/Wildlife/HuntAnimalAnimInstance.cpp` | Сохраняет все прежние переменные для `ABP_HuntRoeDeer` и добавляет `AlertLevel`, `ActivityState`, `CurrentGait`, `bIsVigilantScanning`, `bIsChewing`, `bIsBedding`, `bIsSleeping`, `bIsDrinking`, `bIsBarking`, `bIsWalkGrazing`, `HeadLookYaw/Pitch/Alpha` |
| Автотесты | `Source/hunt/Private/Tests/HuntWildlifeTests.cpp` | `Hunt.Wildlife.RoeDeer.ProfileAndSchedule`, `Hunt.Wildlife.RoeDeer.Senses`, `Hunt.Wildlife.RoeDeer.EthologyAndSocial`, `Hunt.Wildlife.RoeDeer.SaveAndDeterminism` |

---

## 2. Поведение, приближенное к дикой косуле

1. **Сумеречный и полифазный ритм (`EvaluateCrepuscularActivityFactor`, `EvaluateBeddingPreference`):**
   - Пики кормёжки на рассвете (`~06:30`) и на закате (`~19:15`), короткие полифазные выходы в течение суток.
   - Днём (`11:00–16:00`), глубокой ночью и особенно в сильный дождь/грозу растёт стремление уйти под полог леса (`ShelterFactor`) и залечь на лёжку и пережёвывание жвачки (`Bedding`).
2. **Избирательное питание («concentrate selector») и постоянная бдительность:**
   - Короткие переходы (`BrowseWalk` 4–14 м) → пауза на кормёжку (`Foraging` 3.5–9 с) → подъём головы и сканирование по сторонам (`VigilanceScan` 2.2–5.2 с).
   - Выход из лесного укрытия на открытую поляну сопровождается предварительной паузой осмотра на опушке (экотон).
   - При высокой жажде и наличии мелководья (`UHuntWaterSubsystem`) косуля подходит к кромке воды (`Drinking`) и обязательно осматривается сразу после водопоя.
3. **Трёхканальная сенсорика:**
   - **Обоняние (главный канал защиты):** использует `UHuntWeatherSubsystem::GetScentDriftVectorAtLocation` и шлейф запаха охотника. В оптимальный ветер `~4 м/с` косуля чует охотника с подветренной стороны на расстоянии до `~160 м`, тогда как с наветренной стороны пузырь запаха сдувается; дождь смывает запах. Подтверждённый запах человека исключает любопытство и сразу переводит косулю в `Alert` или `Fleeing`.
   - **Слух:** различает походки игрока (`QuietWalk ~24 м`, `Crouched ~28 м`, `Walk ~62 м`, `Sprint ~135 м`, всплески воды, прыжки, щелчок затвора Winchester `~48 м`, выстрел до `800 м`, попадание пули и близкий сверхзвуковой пролёт пули в радиусе `14 м`). Учитывает маскировку шумом дождя/ветра (`GetAmbientNoiseMaskingAtLocation`), шумом реки (`GetRiverAmbientNoiseAtLocation`) и мягкостью мокрого/снежного грунта (`GetFootstepNoiseScaleAtLocation`).
   - **Зрение:** панорамный сектор `290°` (`±34°` бинокулярный центр + боковой периферийный обзор и слепая зона сзади `~70°`). Очень чувствительно к движению (неподвижный присевший охотник заметен в разы хуже бегущего в полный рост), зависит от дальности видимости погоды/тумана/ночи и ослаблено, когда голова опущена при кормёжке или на лёжке.
4. **Характерная эскалация опасности и социальность:**
   - **`Suspicious` (Замирание и высматривание):** мгновенная остановка и поворот головы/корпуса к неясной улике.
   - **`Alert` (Лающий тревожный крик):** косуля издаёт серию характерных тревожных криков (`AlarmBark`), предупреждая других косуль в радиусе `~220 м`; при приближении угрозы, подтверждении запахом или исчерпании паузы немедленно срывается в бегство.
   - **`Fleeing` (Бегство в укрытие + пауза с оглядкой):** выбирает вектор ухода с учётом удаления от угрозы, наличия крон/стволов, разрыва линии видимости, обхода крутых склонов и глубокой воды и лёгкого бокового уклонения. Пробежав рывок `95–195 м`, косуля выполняет характерную остановку у кромки укрытия с разворотом и взглядом назад (`PauseLookBack`, иногда с прощальным лаем), после чего при отсутствии погони скрытно уходит рысью/шагом (`Evading`) и сохраняет повышенную настороженность (`Wariness`) и память опасной зоны (`DangerZones`).
   - **Малые группы (2–4 особи):** свободная дистанция `7–24 м`, зрительное и акустическое заражение тревогой внутри группы и среди соседей, индивидуальный детерминированный темперамент (`Boldness`, `Curiosity`, `VigilanceBias`, `SocialCohesion`).

---

## 3. Консольные команды и отладка (`HUNT_WITH_DEBUG == 1`)

| Команда | Назначение |
| :--- | :--- |
| `hunt.AI.SpawnRoeDeer [Count=1..6] [DistanceMeters=35]` | Заспавнить косулю или семейную группу `BP_HuntRoeDeer` перед игроком в режиме `WildAI` на любой карте (включая `L_BigHole_32km`) |
| `hunt.AI.Status` | Вывести сводку состояния всех активных косуль в `LogHuntAI` |
| `hunt.AI.TriggerStimulus <Gunshot\|Noise\|AlarmBark\|Thunder>` | Отправить тестовый стимул из позиции игрока |
| `hunt.Debug.AI <-1\|0\|1\|2>` | `-1` = настройка проекта, `0` = выкл., `1` = строка `[Hunt AI]` в `ShowDebug`, `2` = 3D-отрисовка конуса запаха от игрока, секторов зрения, целей движения и статуса над животными |

---

## 4. Ограничения текущего среза

- Навигация опирается на контекстное руление по лучам, рельефу и воде (работает на `L_BigHole_32km` без глобального NavMesh); при появлении сложных замкнутых оград в будущем может потребоваться локальный NavMesh Invoker.
- Для тревожного лая косули предусмотрен слот `UHuntRoeDeerProfile::AlarmBarkSound` и делегат `OnAlarmBark`, но аудиозапись голоса косули пока не добавлена.
- Существующий `ABP_HuntRoeDeer` уже получает `GroundSpeed`, `TurnRate`, `bIsMoving`, `bIsRunning`, `bIsGrazing`, а новые флаги (`bIsVigilantScanning`, `bIsBedding`, `bIsSleeping`, `bIsWalkGrazing`, `HeadLookYaw/Pitch/Alpha`) подготовлены в `UHuntAnimalAnimInstance` для подключения дополнительных анимаций `ANIM_DeerDoe_*` в редакторе.
- Попадание пули вызывает хук `AHuntAnimalCharacter::NotifyProjectileHit` (мгновенная реакция бегства); система урона, витальных зон и кровяных следов остаётся отдельной задачей.
