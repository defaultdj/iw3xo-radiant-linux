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
  - `bounds()` и `validate()` для закрытого выпуклого объёма: проверка вырожденных,
    открытых, инвертированных и пустых brush’ов, а также расчёт bounds по вершинам;
  - атомарная запись через временный файл, `fsync` и `rename`.
- **Текстовый формат `iwfx`**:
  - lexer с номерами строк/колонок и обработкой комментариев;
  - parser и validator для версий 1–2, всех 69 полей, flags, graphs, trailDef и visual types;
  - canonical `normalize` с повторным разбором без потери данных;
  - diagnostics работают без запущенной игры и регистрации материалов.
- **POSIX process runner**: прямые `fork`/`execvp`, раздельная передача аргументов без shell, объединённый stdout/stderr, working directory и код завершения.
- **Portable primitives**: строковые утилиты, XDG paths, math/quaternion helpers и uncompressed TGA export.

### Конвенция нормалей плоскостей

`Plane::normal()` считает `(p2 - p0) × (p1 - p0)` — ровно как `PlaneFromPoints()` из `common/mathlib.c` (id Software) и как спецификация `.map`. Нормаль смотрит **наружу** от объёма браша, внутренняя полуплоскость — `dot(normal, x) <= distance`. Обратный порядок сомножителей даёт инвертированные (внутренние) нормали и перевёрнутый winding — так было в первой версии порта.

Для закрытого выпуклого браша `bounds()` и `validate()` пересекают тройки непараллельных плоскостей и оставляют только точки, удовлетворяющие всем остальным полуплоскостям. Таким образом точки, использованные для задания бесконечной плоскости, не путаются с реальными вершинами браша. Проверяются ограниченность объёма, наличие внутренней области и отсутствие нулевого объёма; тесты используют как простой cube, так и реальный ассет `dynamic_collision_bmodels.map`. Для `patchDef2`/`terrainDef` геометрическая проверка пока пропускается, поскольку их вложенный формат не преобразован в список planes.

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
| Brush/plane inspection и geometry | Да | Legacy и brushDef2, normal/distance, closed-volume validation и bounds |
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

## Исправлено при тестировании

Ниже — дефекты, найденные при прогоне CLI в изолированной Linux-песочнице (g++ 14, Debian) и закрытые вместе с регрессионными тестами.

| # | Проблема | Было | Стало |
|---|---|---|---|
| 1 | Winding нормалей плоскостей | `(p1-p0) × (p2-p0)`, нормали смотрели внутрь браша, winding всех граней перевёрнут | `(p2-p0) × (p1-p0)`, нормали наружу, как в `mathlib.c` / спецификации `.map` |
| 2 | Каталоги и special files | `entities validate DIR` возвращал `OK (0 entities)`, `/dev/zero` уходил в OOM (kill -9) | `read_file` требует regular file, понятная ошибка и код возврата 1 |
| 3 | UTF-8 BOM | BOM склеивался с `iwmap`, заголовок «не находился» и проверка версии молча пропускалась (`iwmap 99` проходил как OK) | BOM пропускается, версия валидируется |
| 4 | Симлинки при записи | `entities set` заменял симлинк обычным файлом, реальная карта не менялась | запись идёт через `weakly_canonical` в цель ссылки, симлинк сохраняется |
| 5 | CRLF-карты | при добавлении свойства вставлялся одиночный `LF` → смешанные переводы строк | стиль перевода строки определяется по файлу и сохраняется |

Известные особенности, оставленные сознательно:

- `effects normalize` печатает отступы 4 пробелами, поэтому файл с табами переписывается целиком (данные не теряются, но git-diff большой). Кандидат на опцию `--indent tab`.
- `entities set` для файла с правами `0444` завершается успешно: атомарная запись создаёт временный файл в каталоге и делает `rename`. Права (`0444`) при этом сохраняются. Если нужно строгое поведение «нельзя писать в read-only», это отдельное решение.

## Проверка

```sh
make check
```

Тесты используют реальные файлы из `assets/` и дополнительно проверяют malformed input, escaped strings, graph/trail validation, process exit codes и atomic writes. Linux workflow `.github/workflows/build-linux.yml` собирает binary и запускает те же проверки в GitHub Actions.
