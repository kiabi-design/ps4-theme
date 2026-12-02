# PS4 Theme Studio — iOS port (personal use)

Порт [PS4-Theme-Studio-Mobile](https://github.com/metal-sonic-jh/PS4-Theme-Studio-Mobile) (Android) на iOS.
Нативное C++ ядро (PKG/PFS, ATRAC9, KVAG, VAGp) перенесено без изменений логики; JNI заменён на
чистый C API (`core/capi`), интерфейс переписан на SwiftUI.

```
core/        портируемое C++ ядро + C API (ps4ts_capi.h)
ios/         SwiftUI-приложение + project.yml (XcodeGen)
tests/       smoke-тест ядра (Linux/macOS): SFO → GP4 → PFS → PKG + KVAG/ATRAC9/VAGp
.github/     сборка неподписанного IPA на macOS-раннере
LICENSES/    лицензии и уведомления третьих сторон
```

## Сборка IPA
1. Создайте **приватный** репозиторий на GitHub, залейте содержимое этой папки.
2. Вкладка *Actions* → *Build unsigned IPA* → *Run workflow* (или просто push в `main`).
3. Скачайте artifact `PS4ThemeStudio-unsigned-ipa` → внутри `PS4ThemeStudio-unsigned.ipa`.
4. Установите через AltStore / SideStore / Sideloadly (подпись вашим Apple ID) или TrollStore.

Если сборка упала — скачайте artifact `build-log` и пришлите ошибки: Swift-часть писалась без компилятора.

## Что есть в интерфейсе (как в Android-версии)
- **Главная**: шапка, «Мои темы» (карточки, переименование и удаление долгим нажатием), создание темы.
- **☰ Меню**: Мои темы · Создать тему · Конвертеры VAG · Конфигурация.
- **Конфигурация**: язык (13 языков, каталог переводов Android), 5 цветовых схем, свой акцентный цвет и цвет фона,
  прозрачность карточек 45–100 %, фоновое изображение приложения, путь хранилища.
- **Редактор темы**: фоны, 6 цветовых полей `theme.xml` + цвет системы PS4, иконки функций и контента,
  аудио (ATRAC9 72–144 kbps, зацикливание, звуки навигации), Title ID / Content ID / PROVIDER,
  PARAM.SFO → GP4 → PKG.
- **Конвертеры VAG**: MP3 → KVAG и MP3 → VAGp в `VAG Files/`.
- Иконка приложения собрана из Android-иконки (палитра + кисть + логотип) на фоне #080916.

Не перенесено: генератор пакета ресурсов (его графика из PS4 Theme Creator), обрезка изображений жестами,
выбор ICON0/PIC1 вручную (создаются автоматически из главного фона), браузер аудиофайлов.
Строки, которых нет в каталоге Android, переведены только на русский и английский (в `Extra.swift`),
для остальных языков они показываются по-английски.

## Использование
Проекты лежат в *Файлы → На iPhone → PS4 Theme Studio → Theme Studio Files*.
Готовые PKG — в `PKG Themes/<имя>/`. Структура проекта (`theme.xml`, `project.json`, `sce_sys`, `sound`,
`texture/*`) совместима с Android-версией.

## Статус проверки
- Ядро: собрано `g++ -std=c++17` и прогнано через C API (CI job `core-smoke`):
  `DIGEST_FAIL=0`, `HEADER_REPRODUCED=YES`. Совпадение с Android-версией побайтно **не** сверялось.
- Swift/SwiftUI: не компилировалось (нет Xcode в среде разработки) — проверит GitHub Actions.
- Работа PKG на консоли: только на вашей прошитой PS4.

## Лицензии
`core/at9/*` — порт PS5 AT9 Converter, **GPL-3.0-or-later**; таблицы — LibAtrac9 (MIT). Бинарник IPA
содержит этот код, поэтому при его распространении нужно предоставлять исходники под GPL-3.0.
Графика PS4 Theme Creator из оригинального репозитория сюда **не** включена (права не выяснены).
Подробности — `LICENSES/THIRD_PARTY_NOTICES.md`. Общей лицензии на оригинальный код автор не указал —
для публикации форка спросите разрешение у metal-sonic-jh.
