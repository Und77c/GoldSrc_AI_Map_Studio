# GoldSrc AI Map Studio

[简体中文](README.md) · [English](README.en.md) · **Русский**　|　[Wiki · Руководство пользователя](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/Руководство)

Редактор карт Half-Life и других игр на GoldSrc для Windows. Работайте в четырёх проекциях и нажмите **F9**, чтобы скомпилировать карту с помощью SDHLT 1.3.1 или HLTools 1.26.0.

[![Редактор GAMS показывает карту Relay Hall в текстурированном 3D-виде и в трёх проекциях](docs/media/overview/editor.png)](docs/media/overview/editor.png)

## Что нового

- Выделите дорогу и скалу и включите автоматическую стыковку на панели выделения. Проверьте, как подножие скалы повторяет изгибы и высоту края дороги, и подтвердите результат. Ctrl+Z отменяет всю операцию.

- В экспертном режиме F9 выберите команду, чтобы вставить имя карты, путь к каталогу или параметр компилятора. Можно менять порядок этапов VIS и LIGHT.
- Открывайте несколько карт в одном окне. Дважды щёлкните по ошибке компиляции с указанием места, чтобы перейти к нему во всех четырёх проекциях.

## Скачать

**0.1.0-beta.11** · [Windows x64 (ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.11/GAMS-0.1.0-beta.11-win-x64.zip) · [Windows x86 (ZIP)](https://github.com/Und77c/GoldSrc_AI_Map_Studio/releases/download/v0.1.0-beta.11/GAMS-0.1.0-beta.11-win-x86.zip)

Распакуйте архив целиком и запустите `gams.exe`. В [руководстве для начинающих](https://github.com/Und77c/GoldSrc_AI_Map_Studio/wiki/Руководство) показано, как открыть карту и собрать тестовую комнату.

## Настройки компиляции

Нажмите **F9**, чтобы выбрать этапы компиляции. В экспертном режиме введите `-threads 2` для VIS, и командная строка в списке ниже обновится.

| SDHLT · Обычный режим | HLTools · Экспертный режим |
| --- | --- |
| [![Этапы компиляции SDHLT и настройка дальности затенения для RAD](docs/media/overview/sdhlt-settings.png)](docs/media/overview/sdhlt-settings.png) | [![Команда VIS и число потоков в экспертном режиме HLTools](docs/media/overview/edit-command.gif)](docs/media/overview/edit-command.gif) |

[Открыть снимок экспертного режима HLTools](docs/media/overview/hltools-expert.png)

## Редактор в действии

| Создание браша | Прогулка по карте |
| --- | --- |
| [![Создание браша](docs/media/overview/draw-brush.gif)](docs/media/overview/draw-brush.gif) | [![Прогулка по карте](docs/media/overview/walk-preview.gif)](docs/media/overview/walk-preview.gif) |
| Задайте размеры восьмигранной колонны на виде сверху и нажмите Enter, чтобы создать браш. | Нажмите F5 и подойдите к лестнице прямо в редакторе. |

| Переключение карт | Поиск ошибки компиляции |
| --- | --- |
| [![Переключение карт](docs/media/overview/switch-maps.gif)](docs/media/overview/switch-maps.gif) | [![Поиск ошибки компиляции](docs/media/overview/locate-brush.gif)](docs/media/overview/locate-brush.gif) |
| Переключитесь между двумя окнами карт, затем разверните активное окно. | Дважды щёлкните по ошибке в примере журнала, чтобы найти и удалить проблемный браш. |

| Просмотр текстур WAD | Просмотр анимации MDL |
| --- | --- |
| [![Просмотр текстур WAD](docs/media/overview/wad-textures.gif)](docs/media/overview/wad-textures.gif) | [![Просмотр анимации MDL](docs/media/overview/mdl-animation.gif)](docs/media/overview/mdl-animation.gif) |
| Выберите текстуру в списке, чтобы увидеть её изображение и палитру. | Перемещайте ползунок кадров, чтобы посмотреть анимацию вращения вентилятора. |

## Системные требования

| Компонент | Требования |
| --- | --- |
| Операционная система | Проверено в Windows 10 22H2 x64 (сборка 19045). Версия x64 работает напрямую, версия x86 — через WoW64. |
| Процессор | x64 или x86 с поддержкой SSE2. Для небольших карт ориентир — два ядра. |
| Оперативная память | Для небольших карт ориентир — 4 ГБ ОЗУ. При запуске с пустым окном пиковое потребление памяти процессом x64 составило около 279 МиБ. |
| Графика | Для аппаратного ускорения нужен Direct3D 11 (уровень возможностей 11_0) или OpenGL 3.3. Доступен и программный рендеринг. |
| Место на диске | Архив x86 занимает 90,7 МиБ, после распаковки — 210,1 МиБ. Для x64 это 68,6 и 162,8 МиБ соответственно. Для карт и файлов сборки нужно дополнительное место. |

Работа на маломощных ПК и в 32-разрядной Windows отдельно не проверялась.

## Сборка редактора из исходного кода

Установите Git, Visual Studio 2022 с рабочей нагрузкой «Разработка классических приложений на C++», Windows SDK (с `fxc`), CMake 3.24 или новее, .NET 8 SDK и сборку Qt 6.8.1 под MSVC нужной разрядности. Потребуются приватные заголовки Qt Gui и утилита `windeployqt`.

Выполните команды в Developer PowerShell для VS 2022. Для сборки x64 укажите в `$qt` путь к установленной Qt. Для x86 задайте `$arch = 'x86'` и укажите в `$qt` путь к 32-разрядной сборке Qt под MSVC.

```powershell
git clone https://github.com/Und77c/GoldSrc_AI_Map_Studio.git
cd GoldSrc_AI_Map_Studio
$arch = 'x64'
$qt = 'C:/Qt/6.8.1/msvc2022_64'
$platform = @{ x64 = 'x64'; x86 = 'Win32' }[$arch]
$env:RuntimeIdentifier = "win-$arch"
$out = "build_release/$arch"
cmake -S . -B $out -G "Visual Studio 17 2022" -A $platform "-DCMAKE_PREFIX_PATH=$qt" -DBUILD_TESTING=OFF
cmake --build $out --config Release --target gams
& "./$out/Release/gams.exe"
```

Для работы собранных таким способом импортёра карт и сервиса MCP нужны среды выполнения .NET 8 и ASP.NET Core 8 той же разрядности. Обе входят в .NET 8 SDK соответствующей разрядности.

## Лицензия

На оригинальный код проекта распространяется [лицензия MIT](LICENSE). Условия использования Qt, файлов FGD и других сторонних компонентов и ресурсов приведены в [уведомлениях о сторонних компонентах](THIRD_PARTY_NOTICES.md).
