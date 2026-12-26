# iw3xo Radiant для Linux

В репозитории теперь есть отдельная нативная Linux-часть утилиты. Она не использует Wine, Windows DLL, Detours или инжект в процесс CoD4. Windows-версия Radiant остаётся в `src/` и собирается прежним Visual Studio/premake pipeline.

## Интерфейс IW3XO на Dear ImGui

Для отдельного окна ImGui нужны C++20, Make, pkg-config, SDL3, заголовки GLM и OpenGL 3.3. Из корня проекта выполните

```sh
git submodule update --init deps/imgui
make -j4 imgui
build/linux/iw3xo-imgui assets/map_source/prefabs/_iw3xo/iwmap4_layers_crlf.map
```

Путь можно опустить. Откройте карту через File → Open, Ctrl+O, значок папки или перетащите файл в окно. Для системного диалога SDL нужен доступный файловый диалог рабочего стола. Карты из map_source используют соседний каталог raw для статических моделей. Камера показывает геометрию с заливкой без текстур. Файлы карт открываются только для чтения.

Щелчок по ребру на плане или по грани в 3D выделяет объект в обоих окнах. Shift+щелчок переключает отдельный объект, Esc снимает выделение. В Camera Window правая кнопка вращает камеру, средняя перемещает, колесо меняет расстояние. Наведите указатель на камеру для WASD и Q/E, удерживайте Shift для ускорения. Во время ввода в фильтр навигация с клавиатуры отключена.

В Grid Window колесо меняет масштаб сетки, средняя кнопка перемещает её. Базовые сочетания перенесены из hotkeys.ini. Чтение пользовательских привязок пока не подключено.

| Действие | Управление |
|---|---|
| Переключить XY → YZ → XZ | Ctrl+Tab, кнопка текущей проекции или View → Next |
| Выбрать конкретную проекцию | View → Grid Window |
| Центрировать сетку и камеру | Ctrl+End или Home |
| Изменить масштаб | Insert и Delete |
| Показать или скрыть сетку | 0 или кнопка Grid на панели |
| Уменьшить или увеличить шаг | [ и ] |
| Задать шаг от 0,5 до 512 | Меню Grid. Клавиши 1–7 выбирают 1–64, 8 и 9 выбирают 256 и 512. Шаг 128 доступен через меню, 0,5 также по клавише с тильдой на английской раскладке. |

Console показывает сведения об окружении и поддерживает фильтр. Перетаскивайте вкладки для стыковки. Раскладка сохраняется в каталоге настроек SDL для iw3xo/radiant. View → Reset layout восстанавливает расположение панелей. Верхняя панель закреплена горизонтально. Значки загружаются из `assets/bin/IW3xRadiant/images`. Браузеры ресурсов, Filters и Toolbox пока представлены пустыми панелями. Недоступные команды отключены.

Команда `make check-imgui` открывает отдельное окно, проверяет стыковку панелей, сброс раскладки, переключение проекций тремя способами, шаг сетки, ввод, изменение размера, подсветку тестового браша в обоих окнах и движение камеры и закрывает его без записи пользовательской раскладки. Для сохранения кадра выполните `build/linux/iw3xo-imgui --smoke-test build/linux/frame.bmp`. Если драйвер SDL поддерживает режим offscreen, можно выполнить `SDL_VIDEODRIVER=offscreen make check-imgui`.

Редактирование, сохранение и отображение текстур пока доступны только в Qt.

## Запуск графического редактора Qt

Установите Qt 6 Widgets, Qt 6 OpenGL Widgets, libzip и pkg-config, затем выполните из корня проекта

```sh
make -j4 GUI=1
make check check-gui
build/linux/iw3xo-radiant gui "$COD4_ROOT/map_source/mp_backlot_geo.map"
```

В этом примере `COD4_ROOT` указывает на каталог игры. Без аргументов приложение открывает пустое окно. Через Ctrl+O выберите файл карты. Программа запоминает последний каталог.

- Верхняя панель позволяет переключать каркасный вид Wireframe, сплошную заливку Solid и текстурированный режим Textured. Для двух последних нужен OpenGL 3.3. Внизу можно переключаться между XY, XZ и YZ. Колесо меняет масштаб, средняя кнопка перемещает вид, правая вращает 3D-вид. Ctrl+0 возвращает камеру в исходное положение. Щёлкните по 3D-виду Solid или Textured для выбора объекта и управления камерой. WASD перемещает её по горизонтали, Q и E меняют высоту, Shift ускоряет движение.
- Щелчок по маркеру или ребру выбирает сущность. Переключатель Entity markers скрывает невыбранные маркеры. Справа есть фильтр по классу и модели.
- Выберите свойство в таблице или введите новый ключ и значение. Нажмите Apply property или Enter в поле значения. Undo и Redo работают с применёнными правками. Ctrl+Shift+S сохраняет копию, Ctrl+S записывает текущий файл.
- Редактор показывает рёбра выпуклых брашей и сетки mesh и curve. Каркас показывает управляющие точки curve. В OpenGL квадратичные участки сетки разбиваются на 4×4 ячейки. Форматы patchDef2 и terrainDef пропускаются при отрисовке. Счётчик skipped показывает число блоков без рёбер.
- Prefabs включает показ вложенных карт misc_prefab с учётом origin, angles и modelscale. Щелчок по ребру выбирает родительский экземпляр. Правки его свойств обновляют расположение геометрии. Файлы вложенных карт читаются без записи и кешируются до повторного открытия карты.
- Ссылки разрешаются относительно map_source или каталога карты, если она находится вне map_source. Поиск предпочитает точное совпадение имени и допускает однозначное совпадение без учёта регистра. Счётчик unresolved включает отсутствующие, циклические и недоступные ссылки, выход за пределы корня и превышение лимитов просмотра (24 уровня, 100 тысяч ссылок, 2 млн вложенных рёбер).
- XModels переключает показ статических моделей IW3 версии 25. Читаются первый LOD и жёсткие поверхности с флагами 0 и 2 без дополнительных привязок к костям. У неподдерживаемых моделей остаются маркеры в каркасном виде при наличии origin. Изменение origin обычной сущности не переносит вершины брашей.
- Для карт внутри map_source редактор ищет ресурсы в родительском каталоге игры. Для других карт задайте COD4_ROOT. Редактор читает colorMap из raw/materials, ищет IWI в raw/images и main/*.iwd, загружает доступный mip до 512 пикселей и использует простое направленное освещение. Серый цвет обозначает отсутствие текстуры. Некоторые служебные материалы скрыты.
- Пока нет редактирования отдельных вершин, точного воспроизведения игровых шейдеров, запечённого освещения, анимации и смешивания слоёв. UV и прозрачность могут отличаться от Windows Radiant.
- Дробные координаты в файлах всегда читаются с точкой независимо от LC_NUMERIC. Тест check-gui проверяет открытие карты с дробными координатами браша и mesh, правку, отмену и сохранение. При наличии ru_RU.UTF-8 тест использует её числовой формат.

## Редактирование брашей

1. Создайте карту через Ctrl+N или откройте существующую через Ctrl+O. Для изучения готовой карты удобно сначала сохранить копию через Ctrl+Shift+S в том же каталоге, чтобы сохранить пути к prefab.
2. Выберите проекцию XY, XZ или YZ и шаг Grid от 0,5 до 512. Start задаёт начало по оставшейся оси, Depth задаёт толщину. Для XY это ось Z, для XZ — Y, для YZ — X.
3. Укажите материал в поле или откройте Browse через Ctrl+T. Поиск фильтрует имена из raw/materials. Двойной щелчок выбирает имя. Если цветовая текстура недоступна, остаётся серая плитка.
4. Включите Draw box клавишей B и протяните прямоугольник левой кнопкой в нижней проекции. Первый браш новой карты можно рисовать сразу. Браш добавляется в worldspawn. Esc отменяет рисование и снимает выделение.
5. Щёлкните по ребру на плане или по грани в 3D. Обычный щелчок заменяет выделение, Shift+щелчок добавляет объект или исключает его из группы, Esc снимает выделение. Prefab выбирается целиком.
6. Потяните за ребро выделенного браша на плане, чтобы сдвинуть всю группу с привязкой к сетке. Clone (Ctrl+D) сдвигает копии на один шаг по X и Y и выделяет их. Delete удаляет выделение. В группе должны быть только браши legacy из открытой карты.
7. Для одного браша Bounds задаёт минимальные и максимальные координаты по трём осям, Apply material заменяет материал на всех гранях.
8. Каждая групповая операция занимает один шаг истории. Ctrl+Z и Redo отменяют и повторяют операции с геометрией и свойствами в общей истории. Ctrl+S сохраняет карту. Запись использует исходный текст с локальными заменами. Смена материала сохраняет параметры проекции. Перемещение не корректирует смещения текстуры.

Редактируются плоско-гранные браши формата legacy в открытом файле. Для изменения внутренних брашей prefab откройте его исходный файл отдельно. Сетки mesh и curve остаются доступными для просмотра. Новые карты сохраняются в формате iwmap 4. Нативные тесты проверяют повторное чтение, совместимость с Windows Radiant и компилятором карт требует отдельной проверки.

## Что уже работает

- **Нативный CLI и static core** на C++20/POSIX, без внешних runtime-библиотек.
- **Чтение и редактирование entity-данных `.map`**:
  - заголовок `iwmap`, properties, вложенные brush-блоки и комментарии;
  - layer-декларации шапки `iwmap 4` через `Document::layers` и `entities layers`;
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
- **Native map build orchestration**: `map build` заменяет `compile_bsp.bat` для native `cod4map`/`cod4rad`; копирует map/grid, передаёт опции отдельными argv, останавливается при ошибке и не запускает Windows batch/exe.
- **Portable primitives**: строковые утилиты, XDG paths, math/quaternion helpers и uncompressed TGA export.
- **Нативный reader/decoder IWI v6**: проверка magic/version, размеров mip-chain и picmip file-size
  entries, защита от переполнения размеров и ограничение выделяемой памяти. Поддерживаются
  uncompressed BGR/BGRA, luminance, luminance-alpha и alpha, а также DXT1/BC1, DXT3/BC2,
  DXT5/BC3 и DXN/BC5. Decoded pixels имеют единый BGRA формат; mip-levels хранятся в порядке
  mip 0 → smallest, а на диске chain записан в обратном порядке. Поддержаны cubemap faces и
  volume slices; export в TGA сохраняет alpha.
- **Нативный reader BSP v22 (`.d3dbsp`)**: проверка `IBSP`-директории, границ и
  выравнивания chunk-ов; чтение materials, planes, brush sides/brushes, models, entities,
  а также layered/simple render vertices, indices и triangle soups. Brush-side axial
  distances преобразуются в outward-facing planes для существующего `bounds()`/`validate()`.
  Команды `bsp info`, `bsp lumps`, `bsp entities`, `bsp brushes`, `bsp validate` и
  `bsp export` доступны в CLI; OBJ export по умолчанию использует simple geometry,
  `--layered` выбирает layered geometry.
- **Явные ограничения форматов**: wavelet IWI (`0x06`–`0x0A`) пока отклоняется с понятной
  ошибкой, а не декодируется неправильно. BSP reader не декодирует collision-лумы,
  не восстанавливает entity-to-brush owner и не выводит BSP в 3D-окно. Unknown BSP chunk payloads сохраняются
  в directory, но их содержимое не интерпретируется.

### Конвенция нормалей плоскостей

`Plane::normal()` считает `(p2 - p0) × (p1 - p0)` — ровно как `PlaneFromPoints()` из `common/mathlib.c` (id Software) и как спецификация `.map`. Нормаль смотрит **наружу** от объёма браша, внутренняя полуплоскость — `dot(normal, x) <= distance`. Обратный порядок сомножителей даёт инвертированные (внутренние) нормали и перевёрнутый winding — так было в первой версии порта.

Для закрытого выпуклого браша `bounds()` и `validate()` пересекают тройки непараллельных плоскостей и оставляют только точки, удовлетворяющие всем остальным полуплоскостям. Таким образом точки, использованные для задания бесконечной плоскости, не путаются с реальными вершинами браша. Проверяются ограниченность объёма, наличие внутренней области и отсутствие нулевого объёма; тесты используют как простой cube, так и реальный ассет `dynamic_collision_bmodels.map`. Для `patchDef2`/`terrainDef` геометрическая проверка пока пропускается, поскольку их вложенный формат не преобразован в список planes.

## Сборка

Для ядра и CLI нужны `make`, `g++` с поддержкой C++20 и POSIX API. При наличии Qt6Widgets, Qt6OpenGLWidgets и libzip через pkg-config сборка автоматически включает GUI. Чтобы собрать только CLI, укажите `GUI=0`.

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
build/linux/iw3xo-radiant entities layers map.map
build/linux/iw3xo-radiant entities get map.map 2 classname
build/linux/iw3xo-radiant entities set map.map 2 targetname "new name"
build/linux/iw3xo-radiant entities set map.map 2 targetname "new name" -o changed.map
build/linux/iw3xo-radiant entities models map.map --include-dynamic
build/linux/iw3xo-radiant entities models map.map --include-prefabs
build/linux/iw3xo-radiant entities extract map.map -o entities.map
build/linux/iw3xo-radiant entities brushes map.map
build/linux/iw3xo-radiant entities planes map.map

# CoD4 BSP v22
build/linux/iw3xo-radiant bsp validate map.d3dbsp
build/linux/iw3xo-radiant bsp info map.d3dbsp
build/linux/iw3xo-radiant bsp lumps map.d3dbsp
build/linux/iw3xo-radiant bsp entities map.d3dbsp
build/linux/iw3xo-radiant bsp brushes map.d3dbsp
build/linux/iw3xo-radiant bsp export map.d3dbsp -o map.obj
build/linux/iw3xo-radiant bsp export map.d3dbsp -o layered.obj --layered

# Effects
build/linux/iw3xo-radiant effects validate effect.efx
build/linux/iw3xo-radiant effects info effect.efx
build/linux/iw3xo-radiant effects normalize effect.efx -o normalized.efx

# IWI v6 текстуры
build/linux/iw3xo-radiant textures validate image.iwi
build/linux/iw3xo-radiant textures info image.iwi
build/linux/iw3xo-radiant textures export image.iwi -o image.tga
build/linux/iw3xo-radiant textures export image.iwi -o mip2.tga --mip 2
build/linux/iw3xo-radiant textures export cubemap.iwi -o face3.tga --face 3
build/linux/iw3xo-radiant textures export volume.iwi -o slice1.tga --slice 1

# Native map/light build orchestration (native compiler executables required)
build/linux/iw3xo-radiant map build map.map --output-dir build-map \
  --cod4map /path/to/cod4map --cod4rad /path/to/cod4rad \
  --bsp-option -onlyents --light-option -fast
# Tools can also be selected with COD4MAP/COD4RAD; repeated options are argv-safe.
build/linux/iw3xo-radiant map build map.map --output-dir build-map --skip-bsp

# Запуск native compiler/tool без shell
build/linux/iw3xo-radiant run --cwd /path/to/work -- /path/to/compiler arg1 arg2
```

Индексы entities в CLI **1-based**. `entities set` изменяет файл на месте, если не указан `-o`.
Индексы `--mip`, `--face` и `--slice` в `textures export` **0-based**. По умолчанию
export выбирает mip 0, face 0 и slice 0; для 2D-текстуры `--slice` допустим только со значением 0.
BSP API использует zero-based индексы, а номера brush-ов в `bsp brushes` CLI **1-based**.
`bsp validate` проверяет поддерживаемые BSP references и закрытую convex-геометрию brush-ов; это не
проверка игрового collision/PhysX и не связывание brush-ов с entities.

`map build` — это native orchestration, а не встроенный BSP/light compiler. Для него нужны
собственные Linux executables `cod4map` и `cod4rad` (или пути через `--cod4map`/`--cod4rad`).
Команда не вызывает shell, `.bat` или Windows `.exe`. Source и output каталоги должны различаться;
на успешном завершении временные map/grid/intermediate файлы очищаются, `.lin` возвращается в
source-каталог. При ошибке компиляции следующие шаги не запускаются, а артефакты остаются для
диагностики; `--keep-intermediates` отключает очистку после успеха.

## feature matrix

| Возможность оригинального Radiant |Linux core| Комментарий |
|---|---|---|
| Entity properties и script models | Да | Нативный parser/editor |
| Браши и плоскости | Частично | Чтение legacy и brushDef2, проверка замкнутости, создание и правка legacy |
| `iwfx` text parsing и normalization | Да | Не conversion в игровой binary format |
| External process execution | Да | Нативные программы; `.bat` не исполняются directly |
| Map/light batch compilation | Частично | Native orchestration есть; native `cod4map`/`cod4rad` backend ещё нужен |
| Fastfile compilation | Нет | Native linker orchestration и backend ещё не портированы |
| TGA и math primitives | Да | Библиотека core |
| IWI v6 decoding и TGA export | Да | DXT1/3/5, DXN/BC5 и uncompressed; wavelet отклоняется |
| BSP v22 reading, validation и OBJ export | Частично | Container, entities, brushes, models и render lumps; collision-лумы и entity/brush owner не реализованы |
| Графический редактор | Частично | Qt 6, свойства сущностей, каркас и выбор в 3D |
| 3D-вид карты | Частично | OpenGL 3.3, текстуры и проверка глубины |
| Injection, hooks и memory access | Нет | Windows-specific; не эмулируется через Wine |
| Live-link, dvars и game console | Нет | Нужен protocol/client backend |
| PhysX movement/prefabs | Нет | Нужен Linux PhysX или замена physics backend |
| BSP/model/texture preview | Частично | Статические XModel и текстуры IWI в .map, BSP только через CLI |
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

| 6 | Ложное «OK» на не-картах | `entities validate RadiantFilters.txt` → `OK (65 entities)`, `iw3xradiant.def` → `OK (0 entities)`, библиотека материалов → `OK (4 entities)` | документ без заголовка `iwmap` и без единого `classname`/`def` отвергается как не-map; фрагменты из `entities extract` остаются валидными |
| 7 | Бинарный ввод после 64 КиБ | NUL за пределами первых 64 КиБ мог обойти проверку и передать binary asset в text lexer | проверяется весь источник; регрессионный тест с NUL за этой границей покрыт |

Известные особенности, оставленные сознательно:

- `effects normalize` печатает отступы 4 пробелами, поэтому файл с табами переписывается целиком (данные не теряются, но git-diff большой). Кандидат на опцию `--indent tab`.
- `entities set` для файла с правами `0444` завершается успешно: атомарная запись создаёт временный файл в каталоге и делает `rename`. Права (`0444`) при этом сохраняются. Если нужно строгое поведение «нельзя писать в read-only», это отдельное решение.

## Проверено на настоящих картах CoD4

Прогон на `mp_backlot` и `mp_launchyard` (реальные `.map`, CRLF, iwmap 4):

- `entities validate` — OK; `mp_launchyard` даёт 11 entities / 165 brushes, плоскости считаются 165×6 = 990 без потерь;
- `brushes::bounds()` — все 165 брашей закрытые, `diagnostics` пустые, размеры граней от 1 до 3328 юнитов;
- round-trip `entities set` на CRLF-картах — меняется ровно одна строка, шапка со слоями цела, переводы строк 1385/1385 (и 1386/1386 после вставки нового ключа);
- `entities extract` даёт валидный фрагмент без потери сущностей;
- byte-fidelity: `set` тем же значением не меняет ни байта.

Декларации слоёв в шапке `iwmap 4` теперь доступны через API `Document::layers` и команду
`entities layers`:

```
iwmap 4
"000_Global" flags  active
"The Map" flags 
```

Для каждой декларации сохраняются имя, значение после `flags` (может быть пустым), исходный
диапазон и координаты строки. Привязки браш→слой в реальных картах могут отсутствовать
(ключевого слова `layer` в них не встречается), поэтому `layer` в выводе brush-ов может быть
пустым — для настоящих карт CoD4 это норма. Исходный диапазон декларации сохранён для будущей
записи карт (сохранение/фильтры), без переписывания остального файла.

Ещё две особенности реальных карт:

- `misc_prefab` ссылается на другой `.map` через `"model" "prefabs/.../name.map"`. Такие ссылки теперь доступны через `entities models --include-prefabs`; по умолчанию вывод остаётся только про `script_model`/`dyn_model`;
- сущности нового стиля имеют и `"def" "light_point_linear"`, и `"classname" "light"` — `classname` присутствует всегда (68/68 в `mp_backlot`), так что фильтры по classname работают.

Для формата заведена фикстура `assets/map_source/prefabs/_iw3xo/iwmap4_layers_crlf.map`: шапка со слоями, legacy-браш worldspawn, def-сущность и prefab-ссылка, CRLF — она проверяется в тестах и в Linux-workflow.

## Проверка

```sh
make check
```

Тесты используют реальные файлы из `assets/`, включая mipmapped DXT5 и cubemap DXT1 IWI.
Layer-шапка проверяется на real-data `iwmap 4` fixture, включая CRLF, пустые `flags`,
комментарии и сохранение declarations при `entities set`.
Для BSP добавлены компактные real-data fixtures из `linux/tests/fixtures/bsp/` с исходными
lump bytes, provenance и лицензией; они покрывают axial/non-axial brushes и dynamic models.
Дополнительно проверяются synthetic pixels для всех поддерживаемых format family, malformed
containers, escaped strings, graph/trail validation, process exit codes и atomic writes.
Linux workflow `.github/workflows/build-linux.yml` собирает binary и запускает те же проверки
в GitHub Actions.
