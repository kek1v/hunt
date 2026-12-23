# Правила именования и структура проекта — Hunt

Согласовано с `AGENTS.md` и стандартами Epic Games C++ для Unreal Engine 5.9.

---

## 1. Структура папок проекта

```text
hunt/
├── AGENTS.md
├── hunt.uproject
├── .gitattributes                 # Git LFS для бинарных ассетов UE
├── .gitignore
├── Config/
├── Content/
│   ├── Core/                      # BP_HuntGameMode, BP_HuntPlayerController и др.
│   ├── Characters/                # BP_HuntCharacter, меши, анимации игрока
│   ├── Input/
│   │   └── Actions/               # IA_Move, IA_Look, IA_Jump, IA_Crouch, IA_QuietWalk
│   ├── Animals/                   # Виды животных (отдельная подпапка на вид)
│   ├── Environment/               # Биомы, ландшафт, растительность, пропы
│   ├── WeaponsAndGear/            # Оружие, оптика, экипировка
│   ├── Audio/                     # Звуки, MetaSounds, миксеры
│   ├── UI/                        # Widget Blueprints, шрифты, иконки
│   └── Maps/                      # Игровые и тестовые карты
├── Source/
│   ├── hunt.Target.cs
│   ├── huntEditor.Target.cs
│   └── hunt/
│       ├── hunt.Build.cs
│       ├── Public/
│       │   ├── hunt.h
│       │   ├── Core/              # HuntGameMode.h
│       │   ├── Player/            # HuntPlayerController.h
│       │   ├── Character/         # HuntCharacter.h
│       │   ├── Input/             # HuntInputConfig.h
│       │   └── Debug/             # HuntLogChannels.h, HuntDebugSettings.h
│       └── Private/
│           ├── hunt.cpp
│           ├── Core/
│           ├── Player/
│           ├── Character/
│           ├── Input/
│           └── Debug/
├── Plugins/
├── Docs/
│   ├── TDD.md
│   ├── NAMING_CONVENTIONS.md
│   ├── SYSTEMS.md
│   ├── OPEN_QUESTIONS.md
│   └── ADR/
└── Saved/UnrealBuildTool/
    └── BuildConfiguration.xml
```

> **Примечание:** фактическое имя модуля сохранено как `hunt` (`HUNT_API`), чтобы не ломать `.uproject` и `ActiveGameNameRedirects`. Все новые C++-типы внутри модуля используют `PascalCase` с доменным префиксом `Hunt`.

---

## 2. Именование C++

### Префиксы типов
| Префикс | Назначение | Пример |
| :--- | :--- | :--- |
| `A` | Подклассы `AActor` | `AHuntGameMode`, `AHuntCharacter`, `AHuntPlayerController` |
| `U` | Подклассы `UObject`, `UActorComponent`, `UDataAsset`, `UDeveloperSettings` | `UHuntInputConfig`, `UHuntDebugSettings`, `UHuntStaminaComponent` |
| `F` | Структуры и обычные C++-типы | `FHuntTrackData`, `FHuntShotResult` |
| `E` | Перечисления (`enum class`) | `EHuntStance`, `EHuntAlertState` |
| `I` | Интерфейсы (`UInterface` + `I*`) | `IHuntInteractable` |
| `T` | Шаблонные классы | `THuntSpatialGrid<T>` |

### Переменные, параметры и компоненты
- **Булевы переменные и поля:** префикс `b` (`bIsQuietWalkActive`, `bShowCharacterLocomotionDebug`).
- **Параметры функций:** префикс `In` для входных (`InMovementVector`, `InPriority`), `Out` для выходных (`OutErrorMessage`), `InOut` для изменяемых (`InOutYL`). Это также исключает ошибки затенения имён `/we4458`.
- **Компоненты:** суффикс `Component` (`ViewCameraComponent`).
- **Ссылки на `UObject` в `UPROPERTY`:** только `TObjectPtr<T>` (требование `UE_REFERENCE_COLLECTOR_REQUIRE_OBJECTPTR=1` в UE 5.9).
- **Необязательные / временные ссылки на акторы и пешки:** `TWeakObjectPtr<T>`.
- **Категории логирования:** префикс `LogHunt` (`LogHunt`, `LogHuntGameMode`, `LogHuntPlayer`, `LogHuntInput`, `LogHuntAI`, `LogHuntWorld`).
- **Консольные переменные:** пространство имён `hunt.<Subsystem>.<Name>` (например, `hunt.Debug.Locomotion`).
- **Макросы препроцессора:** `HUNT_<FEATURE>` и всегда определяются в `0` или `1` (требование `/we4668`).

---

## 3. Именование контентных ассетов (`Content/`)

| Префикс | Тип ассета | Пример |
| :--- | :--- | :--- |
| `BP_` | Blueprint Class | `BP_HuntGameMode`, `BP_HuntPlayerController`, `BP_HuntCharacter` |
| `WBP_` | Widget Blueprint | `WBP_HUD`, `WBP_PauseMenu` |
| `ABP_` | Animation Blueprint | `ABP_HuntCharacter`, `ABP_Deer` |
| `IA_` | Input Action | `IA_Move`, `IA_Look`, `IA_Jump`, `IA_Crouch`, `IA_QuietWalk` |
| `IMC_` | Input Mapping Context | `IMC_Default`, `IMC_UI` |
| `DA_` | Data Asset | `DA_HuntInputConfig` |
| `PDA_` | Primary Data Asset | `PDA_AnimalSpecies_Deer` |
| `DT_` | Data Table | `DT_FootstepSurfaces` |
| `ST_` | String Table | `ST_UI_Common` |
| `M_` | Master Material | `M_FoliageMaster` |
| `MI_` | Material Instance | `MI_PineBark` |
| `MF_` | Material Function | `MF_WindSway` |
| `MPC_` | Material Parameter Collection | `MPC_Weather` |
| `T_` | Texture (`_D`, `_N`, `_ORM` суффиксы) | `T_SpruceBark_D`, `T_SpruceBark_N` |
| `SM_` | Static Mesh | `SM_PineTree_A` |
| `SK_` | Skeletal Mesh | `SK_Deer` |
| `S_` | Skeleton | `S_Deer` |
| `PHYS_` | Physics Asset | `PHYS_Deer` |
| `AN_` | Animation Sequence | `AN_Deer_Walk` |
| `AM_` | Animation Montage | `AM_Rifle_Reload` |
| `BS_` | Blend Space | `BS_Deer_Locomotion` |
| `NS_` | Niagara System | `NS_BreathVapor` |
| `MS_` | MetaSound | `MS_Footstep_Grass` |
| `SFX_` | Sound Wave / Cue | `SFX_Elk_Call_01` |
| `MAP_` | Level / Map | `MAP_Prototype`, `MAP_TestGym` |

> **Запрещено:** пробелы, кириллица и спецсимволы в именах файлов и папок ассетов. Используйте `PascalCase` и подчёркивания только для отделения префикса и суффикса варианта.
