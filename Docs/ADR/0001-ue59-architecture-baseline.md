# ADR-0001: Архитектурная база проекта на Unreal Engine 5.9

- **Статус:** Принято (база прототипа)
- **Дата:** 2026-12-23

## Контекст
Перед началом разработки игровых систем необходимо зафиксировать версию движка, правила сборки, структуру каталогов, границы C++/Blueprint, базовый игровой каркас (`GameMode` / `PlayerController` / `Character` / `Enhanced Input`) и инфраструктуру диагностики.

## Решение
1. **Движок и стандарт сборки:** зафиксирован UE `5.9.0` с `BuildSettingsVersion.V8`, `EngineIncludeOrderVersion.Unreal5_9`, `CppStandardVersion.Cpp20` и тулчейном MSVC `14.50` LTSC.
2. **Режим оптимизации по конфигурациям:** в `hunt.Build.cs` задано `OptimizeCode = CodeOptimization.InNonDebugBuilds` (отладка локальных переменных в `DebugGame`, полная оптимизация в `Development`/`Shipping`) и макрос `HUNT_WITH_DEBUG` (`1` вне `Shipping`, `0` в `Shipping`). В `hunt.Target.cs` отключены логи в `Shipping` (`bUseLoggingInShipping = false`).
3. **Разделение ответственности ввода и персонажа:**
   - `AHuntPlayerController` управляет `UInputMappingContext` и действиями из `UDataAsset` (`UHuntInputConfig`), валидируемого через `IsDataValid`.
   - `AHuntCharacter` принимает только абстрактные намерения (`ApplyMoveInput`, `ApplyLookInput`, `StartJumpInput`, `StopJumpInput`, `ToggleCrouchInput`, `SetQuietWalkEnabled`) и не использует `Tick`.
   - `AHuntGameMode` отвечает только за классы по умолчанию; симуляция мира выносится в будущие `UWorldSubsystem`.
4. **Диагностика:** единые каналы логирования `LogHunt*`, проектные настройки `UHuntDebugSettings` (`Project Settings → Game → Hunt Debug`), консольные переменные `hunt.Debug.*` и вывод телеметрии в `DisplayDebug` (`ShowDebug`).
5. **Контроль версий:** отдельная ветка `prototype`, Git LFS для `.uasset`/`.umap` и исходных медиафайлов (`.gitattributes`), расширенный `.gitignore` с сохранением проектного `Saved/UnrealBuildTool/BuildConfiguration.xml`.

## Последствия
- Плюс: чистая, предсказуемая основа для вертикального среза без дублирования логики и без premature over-engineering.
- Ограничение: создание бинарных ассетов `IA_*`, `IMC_Default`, `DA_HuntInputConfig` и `BP_Hunt*` выполняется вручную в Unreal Editor согласно `Docs/TDD.md`.
- Ограничение: `ViewCameraComponent` в `AHuntCharacter` является временным решением до утверждения перспективы камеры в `Docs/OPEN_QUESTIONS.md`.
