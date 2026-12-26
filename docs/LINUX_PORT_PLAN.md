# Полный native Linux port

Цель этого форка — не запуск Windows-версии через Wine, а нативная Linux-реализация каждого
компонента. Текущий `linux/` core и CLI — только первый этап; они не заменяют графический
Radiant, game integration или compilers.

## Принципы миграции

- Каждый компонент получает native implementation и собственные tests.
- Windows API, MFC, D3D9, Detours, injection и PhysX DLL не эмулируются фейковыми stubs.
- Внешние программы запускаются через `execvp` с отдельными argv, без shell-интерпретации.
- Невозможная для Linux часть Windows game integration заменяется явным native backend:
  IPC/protocol, renderer, physics или game client. Она не объявляется работающей без этого backend.
- Windows source остаётся reference до миграции компонента; после завершения портирования
  Windows-only entry points и batch build files удаляются или заменяются native targets.

## Component inventory и критерии готовности

| Компонент | Текущее состояние | Критерий native готовности |
|---|---|---|
| Build system | Native Makefile | Все native targets собираются без Visual Studio/premake |
| Text, entities, brushes | Native core | Сохранить current behavior и real-map tests |
| IWI / TGA / math | Native core | Decoding/export и malformed-input tests |
| BSP v22 reader | Native core, частично | Collision lumps, ownership и validation coverage |
| `iwfx` text tools | Native core | Conversion backend отдельно от text parser |
| Process runner | Native core | POSIX execution, statuses, signals и safe argv |
| Map/light batch orchestration | Native `map build` | Native compiler backends и end-to-end real-map build |
| Fastfile compilation | Не портирован | Native linker orchestration, path/language handling и tests |
| CreateFX conversion | Не портирован | Native conversion of effects to game assets |
| Xmodel/model loading | Не портирован | Native loader и validation tests |
| BSP/model/texture preview | Не портирован | Native scene loading и renderer/backend |
| ImGui/MFC graphical editor | Не портирован | Native GUI frontend with usable editing workflows |
| D3D9 renderer/game view | Не портирован | Native renderer backend; no D3D9 dependency |
| Injection/hooks/memory access | Не портирован | Replace with native game IPC/integration; no Windows injection |
| Live-link/dvars/console | Не портирован | Native protocol/client backend and tests |
| PhysX movement/prefabs | Не портирован | Native physics backend or explicit replacement |
| Updater/Discord/WinHTTP | Не портирован | Native updater/integration with secure transport |

## Порядок работы

1. Стабилизировать существующий native core и сохранить все текущие fixtures/tests.
2. Finish native build orchestration, then port fastfile and compiler backends.
3. Define native game IPC/protocol and renderer interfaces before GUI work.
4. Port model/scene loaders and preview backends.
5. Port graphical editor and editing commands onto the native core.
6. Replace PhysX, live-link, updater and remaining Windows-only integrations.
7. Remove legacy Windows entry points only when their native replacements pass end-to-end tests.

## Definition of done для всего форка

- `make` собирает все native components, включая GUI и backends.
- Нет зависимостей от Wine, Windows DLL, MFC, D3D9 или injection для Linux build/run.
- Каждый бывший Windows component имеет native implementation, а не заглушку.
- Real CoD4 assets/maps/effects pass native end-to-end workflows.
- Automated tests cover success, malformed inputs, process failures and platform-specific paths.
