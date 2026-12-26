# Native Linux core

В репозитории теперь есть отдельная нативная Linux-часть утилиты. Она не использует Wine, Windows DLL, Detours или инжект в процесс CoD4. Windows-версия Radiant остаётся в `src/` и собирается прежним Visual Studio/premake pipeline.

## Что уже работает

- **Нативный CLI и static core** на C++20/POSIX, без внешних runtime-библиотек.
- **Чтение и редактирование entity-данных `.map`**:
  - заголовок `iwmap`, properties, вложенные brush-блоки и комментарии;
  - список entities, получение и установка property;
  - extraction entities без потери brush-содержимого;
  - поиск `script_model`/`dyn_model`, origin и angles;
  - нативный parser legacy/`brushDef2` brush’ов: planes, material, contents, layer;
  - normal и distance для каждой plane для future geometry/renderer backends;
  - атомарная запись через временный файл, `fsync` и `rename`.
- **Текстовый формат `iwfx`**:
  - lexer с номерами строк/колонок и обработкой комментариев;
  - parser и validator для версий 1–2, всех 69 полей, flags, graphs, trailDef и visual types;
  - canonical `normalize` с повторным разбором без потери данных;
  - diagnostics работают без запущенной игры и регистрации материалов.
- **POSIX process runner**: прямые `fork`/`execvp`, раздельная передача аргументов без shell, объединённый stdout/stderr, working directory и код завершения.
- **Portable primitives**: строковые утилиты, XDG paths, math/quaternion helpers и uncompressed TGA export.

## Сборка

Нужны только `make`, `g++` с поддержкой C++20 и POSIX API:

```sh
make -j2 all
make check
```

Бинарь: `build/linux/iw3xo-radiant`.

Для установки:

```sh
make install PREFIX=/usr/local
```

## Команды

```sh
# Версия и нативные пути
build/linux/iw3xo-radiant version
build/linux/iw3xo-radiant paths

# Карты
build/linux/iw3xo-radiant entities validate map.map
build/linux/iw3xo-radiant entities list map.map
build/linux/iw3xo-radiant entities get map.map 2 classname
build/linux/iw3xo-radiant entities set map.map 2 targetname "new name"
build/linux/iw3xo-radiant entities set map.map 2 targetname "new name" -o changed.map
build/linux/iw3xo-radiant entities models map.map --include-dynamic
build/linux/iw3xo-radiant entities extract map.map -o entities.map
build/linux/iw3xo-radiant entities brushes map.map
build/linux/iw3xo-radiant entities planes map.map

# Effects
build/linux/iw3xo-radiant effects validate effect.efx
build/linux/iw3xo-radiant effects info effect.efx
build/linux/iw3xo-radiant effects normalize effect.efx -o normalized.efx

# Запуск native compiler/tool без shell
build/linux/iw3xo-radiant run --cwd /path/to/work -- /path/to/compiler arg1 arg2
```

Индексы entities в CLI **1-based**. `entities set` изменяет файл на месте, если не указан `-o`.

## feature matrix

| Возможность оригинального Radiant |Linux core| Комментарий |
|---|---|---|
| Entity properties и script models | Да | Нативный parser/editor |
| Brush/plane inspection и geometry | Да | Legacy и brushDef2, normal/distance |
| `iwfx` text parsing и normalization | Да | Не conversion в игровой binary format |
| External process execution | Да | Нативные программы; `.bat` не исполняются directly |
| TGA и math primitives | Да | Библиотека core |
| ImGui/MFC graphical editor | Нет | Требуется отдельный SDL/GLFW + OpenGL/Vulkan frontend |
| D3D9 renderer и game view | Нет | Нужен native renderer/backend |
| Injection, hooks и memory access | Нет | Windows-specific; не эмулируется через Wine |
| Live-link, dvars и game console | Нет | Нужен protocol/client backend |
| PhysX movement/prefabs | Нет | Нужен Linux PhysX или замена physics backend |
| BSP/model/texture preview | Нет | Нужны loaders и renderer |
| CreateFX conversion | Нет | Нужен conversion backend, не только text parser |
| Discord/WinHTTP updater | Нет | Отдельные native integrations |

## Почему не просто `#ifdef _WIN32`

Оригинальный проект примерно на 92 тыс. строк C++ тесно связан с адресами Windows-процесса, MFC, Direct3D9 и PhysX DLL. Механическая замена заголовков не даст работающий редактор. Linux core изолирован в `linux/` и не влияет на Windows-сборку; game-specific части должны быть переписаны за отдельными интерфейсами, а не скрыты фейковыми stubs.

## Проверка

```sh
make check
```

Тесты используют реальные файлы из `assets/` и дополнительно проверяют malformed input, escaped strings, graph/trail validation, process exit codes и atomic writes. Linux workflow `.github/workflows/build-linux.yml` собирает binary и запускает те же проверки в GitHub Actions.
