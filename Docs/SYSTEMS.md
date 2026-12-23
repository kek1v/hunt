# Реестр систем проекта — Hunt

| Система | Статус | Ответственные классы / файлы | Зависимости | Примечания |
| :--- | :--- | :--- | :--- | :--- |
| **Ядро режима** | База готова (C++) | `AHuntGameMode` | `AHuntPlayerController`, `AHuntCharacter`, `LogHuntGameMode` | Назначен как `GlobalDefaultGameMode` в `DefaultEngine.ini` |
| **Ввод (Enhanced Input)** | База готова (C++), нужны `.uasset` | `AHuntPlayerController`, `UHuntInputConfig` | `EnhancedInput`, `InputCore`, `LogHuntInput`, `UHuntDebugSettings` | `IsDataValid` проверяет обязательные `MoveAction` и `LookAction` |
| **Персонаж и локомоция** | База готова (C++) | `AHuntCharacter` | `UCameraComponent`, `UCharacterMovementComponent`, `UHuntDebugSettings` | Без `Tick`, временная eye-level камера до утверждения 1P/3P, `DisplayDebug` |
| **Логирование и отладка** | Готова | `HuntLogChannels`, `UHuntDebugSettings` | `DeveloperSettings`, `HUNT_WITH_DEBUG` | Настройки в `Project Settings → Game → Hunt Debug`, CVars `hunt.Debug.*` |
| **Среда (время, погода, ветер)** | Не начата | Планируется: `UWorldSubsystem` + Data Assets | — | Должна быть единым источником истины для сенсорики и визуала |
| **Животные, экология и сенсорика** | Не начата | Планируется после утверждения `OPEN_QUESTIONS.md` | Среда | Уровни детализации симуляции (ближний / средний / дальний) |
| **Следы и выслеживание** | Не начата | — | Животные, Среда | Источник, тип, возраст, пространственное хранение |
| **Оружие, выстрел и попадания** | Не начата | — | Животные, Физические материалы | Единицы измерения: `cm`, тесты крайних случаев |
| **Сохранения и совместимость** | Не начата | — | Все постоянные системы | Версионированный формат `SaveGame` |
