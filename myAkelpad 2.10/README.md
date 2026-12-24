# myAkelPad 3.0

Современная переработка старого Win32-редактора `myAkelPad 2.10` под Windows 10/11.

## Что изменилось

- **Подсветка синтаксиса** на основе лексера, написанного с нуля (без внешних библиотек).
- **Светлая тема IntelliJ IDEA** (`IDEA Light`).
- **Основные языки**: C, C++, C#, Java, Kotlin, Scala, Groovy, Python, JavaScript, TypeScript,
  PHP, Go, Rust, Swift, Dart, Ruby, Lua, Perl, Bash/Shell, PowerShell, SQL, HTML, XML, CSS,
  SCSS/LESS, JSON, YAML, Markdown, INI, TOML, Batch, Pascal/Delphi, Assembler, Objective-C,
  Dockerfile, Makefile. Язык определяется по расширению/имени файла или shebang; его можно
  выбрать вручную в меню `Вид → Язык`.
- **Unicode-приложение** (UTF-16 внутри, UTF-8/UTF-16/ANSI при открытии и сохранении).
- **RichEdit 4.1** (`Msftedit.dll`, класс `RICHEDIT50W`) вместо устаревшего `RICHED20.DLL`.
- **Современный набор компонентов**: Visual Studio 2022 (`v143`), разметка `myAkelpad.vcxproj`,
  манифест с поддержкой Windows 10/11, Common Controls v6 и DPI-awareness.
- **Удалены устаревшие вещи**: проект VS2008 (`.vcproj`/`.suo`/`.user`), `windres`/`make.bat`,
  опасный `rewrite.bat` (подмена системного `notepad.exe`), старые сборки `Debug`/`Release`,
  ANSI-версия RichEdit, ручные кодовые страницы DOS-866/KOI8-R/UCS-2 и т.п.
  Для старых русских файлов без BOM остаётся совместимое чтение в Windows-1251/ANSI.

## Возможности редактора

- Открытие, сохранение, «Сохранить как», переоткрытие, недавние файлы, drag-and-drop.
- Для недавних файлов запоминаются позиция курсора и прокрутка.
- Отмена/повтор, буфер обмена, поиск и замена (с escape-последовательностями и заменой в выделении),
  переход к строке.
- Перенос по словам, сохранение отступов при Enter, табуляция/снятие отступа для выделенных строк.
- Прямоугольное (колоночное) выделение по всем строкам: удерживайте левый Alt и протяните мышью;
  работает копирование, вырезание и удаление выделенного прямоугольника.
- Выбор шрифта и ширины табуляции, печать и параметры страницы.
- Кодировки: UTF-8, UTF-8 с BOM, UTF-16 LE/BE, ANSI; переводы строк Windows/Unix.

## Сборка

Требуется Visual Studio 2022 с компонентами «Разработка классических приложений на C++»
и Windows SDK 10.

```powershell
MSBuild .\myAkelpad.sln /p:Configuration=Release /p:Platform=x64
```

Готовый исполняемый файл: `bin\x64\Release\myAkelpad.exe` (в корне также лежит собранная копия
`myAkelpad.exe`, она обновляется автоматически при сборке `Release|x64`). Поддерживаются
конфигурации `Debug`/`Release` для `Win32` и `x64`.

Гейт проверяет, что все активные копии `myAkelpad.exe` собраны из актуальных исходников
и корневая копия совпадает с `bin\x64\Release\myAkelpad.exe`:

```powershell
pwsh .\check-copies.ps1
# или через MSBuild
MSBuild .\myAkelpad.sln /t:CheckCopies /p:Configuration=Release /p:Platform=x64
```

## Структура исходников

| Файл | Назначение |
| --- | --- |
| `main.cpp` | точка входа, главное окно, меню, статусная строка, команды |
| `editor_core.cpp` | форматирование RichEdit через TOM, файловый ввод-вывод, настройки, подсветка |
| `editor_block.cpp` | прямоугольное (колоночное) выделение левым Alt |
| `editor_ui.cpp` | поиск/замена, диалоги, табуляция, печать, контекстное меню |
| `syntax_defs.cpp` | таблица языков и ключевых слов |
| `syntax_generic.cpp` | универсальный лексер (C-подобные, скриптовые, Pascal, Batch и др.) |
| `syntax_markup.cpp` | HTML/XML (включая встроенные JS/CSS) и CSS/SCSS |
| `syntax_data.cpp` | JSON, YAML, INI/TOML, Markdown |
| `syntax_lexer.cpp` | инфраструктура лексера, строки, числа, словари слов |
| `syntax.cpp` | светлая тема IDEA Light, определение языка |
| `akelpad.rc`, `resource.h` | русскоязычные меню, диалоги, акселераторы, иконка |
