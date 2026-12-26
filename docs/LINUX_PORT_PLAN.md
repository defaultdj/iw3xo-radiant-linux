# Полный native Linux port

Цель форка — нативная реализация редактора карт CoD4 и инструментов SDK для Linux.
Ближайшие задачи и критерии приёмки находятся в [PORT_NEXT.md](PORT_NEXT.md).
Команда `tools/port status` выводит эту очередь вместе с состоянием Git.

## Порядок переноса редактора

Сначала запустить оригинальную оболочку Dear ImGui с Docking через SDL3 и OpenGL. Затем перенести меню, панели и ImGuizmo, подключить план и 3D, вынести общие команды из Qt в ядро C++20. Сохранить Qt как рабочий вариант до проверки открытия, редактирования, отмены и сохранения карт в новом интерфейсе.

Код IW3XO в `src/ggui/` задаёт внешний вид и взаимодействие с пользователем. Для вызовов из `src/game/functions.*`, которые ведут внутрь Windows EXE, восстанавливать поведение оригинального Radiant по отдельным операциям с помощью REA и сравнительных тестов. В первую очередь проверять команды, необходимые переносимым панелям.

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
| XModel | Частично | Статические поверхности v25 читаются. Остались дополнительные варианты и привязки к костям |
| Просмотр ресурсов | Частично | Модели, материалы и IWI видны в .map. Нужен просмотр BSP |
| Графический редактор | Qt 6, свойства, группы legacy-брашей и Undo/Redo | Интерфейс IW3XO на Dear ImGui, команды через общее ядро, включая CSG и правку граней |
| Рендеринг | Частично | OpenGL 3.3. Остались игровые материалы, освещение и вода |
| Injection/hooks/memory access | Не портирован | Replace with native game IPC/integration; no Windows injection |
| Live-link/dvars/console | Не портирован | Native protocol/client backend and tests |
| PhysX movement/prefabs | Не портирован | Native physics backend or explicit replacement |
| Updater/Discord/WinHTTP | Не портирован | Native updater/integration with secure transport |

## Порядок работы

1. Развивать редактирование карт и проверять совместимость сохранённых файлов.
2. Сокращать расхождения в отрисовке и чтении ресурсов, сохраняя тесты ядра и CLI.
3. Портировать компиляторы карт, освещения и fastfile, затем проверить сборку карты целиком.
4. Реализовать игровой протокол, физику и остальные интеграции по мере готовности зависимостей.
5. Сохранять исходные Windows-точки входа до сквозной проверки замены.

## Definition of done для всего форка

- `make` собирает все native components, включая GUI и backends.
- Нет зависимостей от Wine, Windows DLL, MFC, D3D9 или injection для Linux build/run.
- Каждый бывший Windows component имеет native implementation, а не заглушку.
- Real CoD4 assets/maps/effects pass native end-to-end workflows.
- Automated tests cover success, malformed inputs, process failures and platform-specific paths.
