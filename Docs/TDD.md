# Technical Design Document (TDD) — Hunt

> Базовая техническая архитектура прототипа проекта **hunt** на **Unreal Engine 5.9**.
> Документ фиксирует только подтверждённую техническую базу. Открытые продуктовые решения вынесены в [OPEN_QUESTIONS.md](OPEN_QUESTIONS.md).

---

## 1. Платформа и фиксация версии

| Параметр | Значение | Источник истины |
| :--- | :--- | :--- |
| Движок | Unreal Engine **5.9.0** (Launcher/Installed build) | `hunt.uproject` (`"EngineAssociation": "5.9"`) |
| BuildSettings | `BuildSettingsVersion.V8` | `Source/hunt.Target.cs`, `Source/huntEditor.Target.cs` |
| IncludeOrder | `EngineIncludeOrderVersion.Unreal5_9` | `Source/hunt.Target.cs`, `Source/huntEditor.Target.cs` |
| Стандарт C++ | `CppStandardVersion.Cpp20` | `Source/hunt.Target.cs`, `Source/huntEditor.Target.cs` |
| Компилятор (Win64) | MSVC **14.50** LTSC (`14.50.35717`) | `.vsconfig`, `UECommon.props` |
| Windows SDK | `10.0.26100.0` | `Saved/Logs/AutoSDKInfo.txt` |
| Решение IDE | `hunt.slnx` (Visual Studio 2026) | `Saved/UnrealBuildTool/BuildConfiguration.xml` |
| Ветка прототипа | `prototype` (с локальным Git LFS) | `.gitattributes`, `.gitignore` |
| Базовые единицы мира | Сантиметры (`cm`), скорость `cm/s` | Стандарт Unreal Engine |

---

## 2. Архитектура C++ и Blueprint

### Граница ответственности

| Слой | За что отвечает | Примеры |
| :--- | :--- | :--- |
| **C++** | Базовые классы, критичная игровая логика, схемы данных, валидация, симуляция мира/животных/следов, сенсорика, сохранения, логирование и профилируемые алгоритмы | `AHuntGameMode`, `AHuntPlayerController`, `AHuntCharacter`, `UHuntInputConfig`, `UHuntDebugSettings`, `LogHunt*`, будущие `UWorldSubsystem` и компоненты |
| **Data Assets** | Изменяемые дизайнером параметры, ссылки на действия ввода, профили видов, оружия и погоды | `DA_HuntInputConfig`, `IA_*`, `IMC_Default`, будущие `PDA_*` / `DT_*` |
| **Blueprints** | Контентное наследование базовых C++-классов, назначение ссылок на меши/ассеты ввода/UI, презентационный и аудиовизуальный слой | `BP_HuntGameMode`, `BP_HuntPlayerController`, `BP_HuntCharacter`, `ABP_*`, `WBP_*`, `NS_*` |

### Стабилизация листвы

Модуль `HuntRendering` загружается в фазе `PostConfigInit` для регистрации глобального шейдера `Shaders/Private/StabilizeFoliage.usf`. После инициализации движка расширение игрового вида добавляет проход после тонального отображения. Он работает для одного игрового вида с отложенным рендерингом и использует маску `Two Sided Foliage` из GBuffer.

При неподвижной камере фильтр кратковременно сохраняет маску для просветов между листьями. При движении камеры шейдер находит координаты предыдущего кадра по глубине, снижает вес истории и проверяет векторы движения объектов. При смене вида, проекции или размера кадра история сбрасывается.

Для проверки на `L_BigHole_32km` сравните кроны на фоне неба при `hunt.Foliage.Stabilize 0` и `hunt.Foliage.Stabilize 1` (по умолчанию). После поворота и остановки камеры проверьте контуры веток и движущихся объектов. Пользовательский выбор сглаживания сохраняется.

### Ключевые правила

1. **Единый источник истины:** состояние и правила не дублируются между C++ и Blueprint.
2. **Направление зависимостей:**
   - `AHuntGameMode` — задаёт только правила сессии и классы по умолчанию (`DefaultPawnClass`, `PlayerControllerClass`), а не симуляцию мира.
   - `AHuntPlayerController` — владеет контекстами `Enhanced Input` (`DefaultMappingContext`) и действиями из `UHuntInputConfig`, передаёт намерения в `AHuntCharacter`.
   - `AHuntCharacter` — отвечает за физическое представление, перемещение и стойку (без жёсткой привязки к устройствам ввода и без лишнего `Tick`).
   - `UHuntCharacterMovementComponent` рассчитывает движение относительно течения на участках `RiverGrid`. Подробности и проверка описаны в разделе [Реки Big Hole](RIVER_WATER.md).
   - Будущие мировые системы (время, погода, ветер, популяции, следы) — реализуются через `UWorldSubsystem` и компоненты, а не внутри `GameMode` или монолитного менеджера.
3. **Валидация данных:** схемы данных реализуют `#if WITH_EDITOR EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;` (пример: `UHuntInputConfig`).
4. **Безопасность памяти и GC (UE 5.9):** все удерживаемые ссылки на `UObject` в `UPROPERTY` объявляются через `TObjectPtr<T>`; необязательные кэшированные ссылки — через `TWeakObjectPtr<T>`.
5. **Ошибки сборки `/W4`:** затенение имён базовых классов (`/we4456`, `/we4458`, `/we4459`) и неинициализированные `#if` макросы (`/we4668`) считаются ошибками компиляции — параметры имеют префикс `In*`, проектные макросы всегда задаются как `0` или `1`.

---

## 3. Настройка Enhanced Input в Unreal Editor

C++-инфраструктура (`AHuntPlayerController`, `UHuntInputConfig`, `DefaultInput.ini` с `EnhancedPlayerInput` / `EnhancedInputComponent` и плагин `EnhancedInput` в `hunt.uproject`) готова. Поскольку бинарные `.uasset` создаются только в редакторе, выполните следующие шаги:

1. В `Content/Input/Actions/` создайте 5 ассетов **Input Action**:
   - `IA_Move` — Value Type: `Axis2D (Vector2D)`
   - `IA_Look` — Value Type: `Axis2D (Vector2D)`
   - `IA_Jump` — Value Type: `Digital (bool)`
   - `IA_Crouch` — Value Type: `Digital (bool)`
   - `IA_QuietWalk` — Value Type: `Digital (bool)`
2. В `Content/Input/` создайте **Input Mapping Context** `IMC_Default` и добавьте привязки:
   - `IA_Move`: `W` (`Swizzle Input Axis Values`: YXZ), `S` (`Swizzle`: YXZ + `Negate`), `D` (без модификаторов), `A` (`Negate`).
   - `IA_Look`: `Mouse XY 2D-Axis` (при необходимости инверсии Y добавьте `Negate` только на ось Y).
   - `IA_Jump`: `Space Bar`.
   - `IA_Crouch`: `C` или `Left Ctrl`.
   - `IA_QuietWalk`: `Left Shift` или `Left Alt` (решение по кнопкам предварительное).
3. В `Content/Input/` создайте **Data Asset** класса `HuntInputConfig` с именем `DA_HuntInputConfig` и заполните все 5 полей.
4. В `Content/Core/` создайте Blueprint `BP_HuntPlayerController` (родитель `AHuntPlayerController`), назначьте `DefaultMappingContext = IMC_Default` и `InputConfig = DA_HuntInputConfig`.
5. В `Content/Core/` создайте Blueprint `BP_HuntGameMode` (родитель `AHuntGameMode`), укажите `PlayerControllerClass = BP_HuntPlayerController` и при необходимости свой `BP_HuntCharacter`.
6. Выберите `BP_HuntGameMode` в **Project Settings → Maps & Modes → Default GameMode** (или для конкретной карты в `World Settings`).

---

## 4. Система логирования и отладки

### Категории логов (`Source/hunt/Public/Debug/HuntLogChannels.h`)

| Категория | Назначение | Вербозность по умолчанию (`DefaultEngine.ini`) |
| :--- | :--- | :--- |
| `LogHunt` | Общие события модуля | `Log` |
| `LogHuntGameMode` | Инициализация режима и правил сессии | `Log` |
| `LogHuntPlayer` | Владение пешкой (`OnPossess`), состояние игрока | `Log` |
| `LogHuntInput` | Регистрация `IMC_*`, привязка `UHuntInputConfig`, диагностика ввода | `Log` |
| `LogHuntAI` | Будущее поведение и сенсорика животных | `Log` |
| `LogHuntWorld` | Будущие системы времени, погоды, ветра и следов | `Log` |

### Настройки и консольные команды

- **`Project Settings → Game → Hunt Debug`** (`UHuntDebugSettings`):
  - `bShowCharacterLocomotionDebug` — отображать строку `[Hunt Locomotion] Stance | Horizontal Speed` при активной команде `ShowDebug`.
  - `bLogDiscreteInputActions` — логировать дискретные действия (`Jump`, `Crouch`, `QuietWalk`) на уровне `Verbose` в `LogHuntInput`.
- **Консольные переменные** (доступны при `HUNT_WITH_DEBUG == 1`, полностью вырезаны в `Shipping`):
  - `hunt.Debug.Locomotion` (`-1` = настройка проекта, `0` = выкл, `1` = вкл)
  - `hunt.Debug.LogInput` (`-1` = настройка проекта, `0` = выкл, `1` = вкл)
- **Команда просмотра отладки персонажа в игре:** откройте консоль (`~`) и выполните `ShowDebug`.

---

## 5. Конфигурации сборки

| Конфигурация | Оптимизация модуля `hunt` | Оптимизация движка | `HUNT_WITH_DEBUG` | Логи (`bUseLoggingInShipping`) | Назначение |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`Development Editor` / `Development`** | Включена | Включена | `1` | Включены | Ежедневная разработка, запуск редактора, профилирование |
| **`DebugGame Editor` / `DebugGame`** | Выключена (`CodeOptimization.InNonDebugBuilds`) | Включена | `1` | Включены | Пошаговая C++-отладка (все локальные переменные и стек вызовов доступны) |
| **`Shipping`** | Включена | Включена | `0` | Выключены (`false`) | Финальная релизная сборка |

> **Примечание по Visual Studio 2026:** файл [BuildConfiguration.xml](../Saved/UnrealBuildTool/BuildConfiguration.xml) отключает включение внутренних C#-проектов движка (`bIncludeEnginePrograms=false`, `bIncludeDotNetPrograms=false`) в `hunt.slnx`, чтобы `Rebuild Solution` не падал на отсутствующем исходнике `EditorApp` в установленном UE 5.9.0.
