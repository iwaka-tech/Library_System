# Библиотечна информационна система

> **In English:** a desktop library management system built with C++17, Qt 6
> and SQLite. It manages a digital library of e-books (EPUB, PDF, MOBI, …) with
> metadata extraction, CSV catalog import, webcam scanning with OCR (Tesseract)
> and Google sign-in for university accounts, and is backed by 386 automated
> test cases. The interface is in Bulgarian.

Десктоп приложение за дигитална библиотека: електронни издания, бази данни,
студентски профили. Курсов проект по дисциплината „Информационни системи“.

![Таб „Материали“](docs/images/editions.png)

## Възможности

- **Материали (електронни издания):** EPUB, PDF, DOCX, DOC, TXT, ODT, MOBI,
  AZW3, FB2, CBZ, CBR. При качване заглавието, авторът и годината се четат от
  самия файл; проверява се, че съдържанието отговаря на формата и че файлът не
  е качен вече. Търсене, филтри, отваряне, управление на категориите.
- **Внасяне от CSV:** цял каталог наведнъж, с преглед преди внасяне и шаблон.
- **Сканиране на хартиени книги:** снимки с уеб камерата → PDF с разпознат
  текст (OCR), заглавие и автор от корицата ([настройка](docs/ocr.md)).
- **Студенти:** библиотекарят задава полетата на профила (факултетен номер,
  специалност…), студентът ги попълва при първия вход.

![Полета на студентския профил](docs/images/student_fields.png)
- **Вход с университетски Google акаунт (@trakia-uni.bg):** библиотекарите
  имат пълен достъп, а студентите виждат каталога и базите данни
  ([настройка](docs/google-login.md)).
- **Бази данни:** Web of Science, Scopus и ProQuest Central Premium с описание
  и връзка към сайта; списъкът се поддържа от библиотекаря.
### Основни правила

| Правило | Стойност |
|---|---|
| Срок за заемане | книга 30 дни, списание 7, друго 14 |
| Едновременни заемания | най-много 5 на читател |
| Просрочени материали | няма нови заемания, докато не се върнат |
| Подновяване | до 2 пъти, само преди срокът да изтече |

Пълният списък е в [docs/requirements.md](docs/requirements.md).

### Физически фонд, заемания и справки (скрити по подразбиране)

Засега системата е дигитална библиотека, затова частта за хартиените
екземпляри – „Физически фонд“ (с проверка на ISBN/ISSN и отписване),
„Читатели“, „Заемания“ (бързо заемане по номер, срокове, подновяване),
„Справки“ (CSV, печат, PDF) и „Моите заемания“ – по подразбиране
**не се показва**. Кодът, базата и тестовете им са запазени.
За да ги включите, създайте файла `%APPDATA%\LibrarySystem\settings.ini` със
съдържание:

```ini
[features]
loans=true
```

и стартирайте програмата отново.

## Технологии

C++17 · Qt 6 (Widgets, SQL, Network, Multimedia, Print Support, Test; Core Private за ZIP) · SQLite · CMake · Tesseract OCR (по желание)

## Стартиране

Нужни са Qt 6 с компилатор MinGW 64-bit и CMake 3.22 или по-нов.
Проектът е разработен и проверен с Qt 6.12 под Windows 11.

### С Qt Creator

1. Изтеглете проекта:
   ```
   git clone https://github.com/iwaka-tech/Library_System.git
   ```
2. В Qt Creator изберете **File → Open File or Project…** и отворете `CMakeLists.txt`.
3. Изберете комплект (kit) **Desktop Qt 6 MinGW 64-bit**.
4. Натиснете **Run** (Ctrl+R).

### От командния ред (PowerShell)

Пътищата са за Qt 6.12; променете ги според вашата версия.

```powershell
$env:PATH = "C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;C:\Qt\Tools\CMake_64\bin;C:\Qt\6.12.0\mingw_64\bin;$env:PATH"
cmake -S . -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:/Qt/6.12.0/mingw_64
cmake --build build/release
.\build\release\LibrarySystem.exe
```

Базата данни се създава сама при първото стартиране в
`%APPDATA%\LibrarySystem\library.db`.

## Първи стъпки

0. **Вход:** с настроен Google вход ([docs/google-login.md](docs/google-login.md))
   първият влязъл става библиотекар. Без настройка изберете „Продължи без
   вход (локален режим)“.
1. **Материали → Добави:** въведете книга с инвентарен номер, напр. `INV-0001`.
2. **Читатели → Нов читател:** номерът (`R-00001`) се предлага автоматично.
3. **Заемания** (ако са включени, вж. по-горе): въведете номера на читателя и Enter, после инвентарния номер и Enter.
4. **Връщане:** въведете инвентарния номер в полето „Връщане“ и Enter.
5. **Справки:** изберете справка и я запишете в CSV или PDF.

## Тестове

```
ctest --test-dir build/release --output-on-failure
```

18 комплекта с 386 тестови случая (unit и интеграционни). Покритието на
логиката е около 95 %. Подробности: [docs/testing.md](docs/testing.md).

## Структура

```
src/     код: librarycore (логика и база данни) + прозорците
sql/     схема на базата данни
tests/   автоматични тестове (Qt Test)
docs/    изисквания, тестване, диаграми
```

Логиката е отделена от интерфейса в библиотеката `librarycore`, която се
ползва и от приложението, и от тестовете:

```
Прозорци (табове, диалози)
        ↓
Services (LoanService, ReportService)   ← бизнес правила
        ↓
Repositories (Material, Reader, Category)   ← SQL заявки
        ↓
SQLite
```

Всички стойности в SQL заявките се подават като параметри (защита от SQL injection).

## Документация

- [Задание](docs/zadanie.md)
- [Изисквания и бизнес правила](docs/requirements.md)
- [Тестване](docs/testing.md)
- [Вход с Google](docs/google-login.md)
- [Сканиране и OCR](docs/ocr.md)
- Диаграми (PlantUML): [Use Case](docs/diagrams/use-case.puml), [ER](docs/diagrams/er.puml)

## Предстои

- Онлайн сървър: качване на снимки от телефон чрез QR код, студентско приложение
- Автоматичен архив и възстановяване на базата
- Готов за инсталиране пакет за Windows
