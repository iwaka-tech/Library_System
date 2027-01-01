# Библиотечна информационна система

> **In English:** a desktop library management system built with C++17, Qt 6
> and SQLite. It manages a digital library of e-books (EPUB, PDF, MOBI, …) with
> metadata extraction, bulk import from a spreadsheet, webcam scanning with OCR
> that is checked page by page while you scan (Tesseract, cross-checked word by
> word with a neural network that runs offline on the same computer),
> configurable student profiles and reading statistics. A prototype web app for
> students (Svelte PWA with a C++ HTTP server on the same database) adds a PDF
> reader with on-device translation and speech, encrypted offline copies, notes
> with quotes, live search in scholarly databases, AI book summaries with their
> sources and questions to the library, signed or anonymous. Backed by
> 951 automated C++ test cases. The interface is in Bulgarian.
> [Download both programs for Windows 11](https://github.com/iwaka-tech/Library_System/releases/latest).

Десктоп приложение за библиотекаря на дигитална библиотека: електронни
издания, студентски профили и статистика за четенето. (Студентите ползват
отделно уеб приложение.) Курсов проект по дисциплината „Информационни системи“.

**[Изтеглете готовите програми за Windows 11](https://github.com/iwaka-tech/Library_System/releases/latest)**
– един ZIP с програмата на библиотекаря, студентското приложение и примерна
библиотека. Нищо не се инсталира.

![Таб „Материали“](docs/images/editions.png)

## Възможности

- **Материали (електронни издания):** EPUB, PDF, DOCX, DOC, TXT, ODT, MOBI,
  AZW3, FB2, CBZ, CBR. При качване заглавието, авторът и годината се четат от
  самия файл; проверява се, че съдържанието отговаря на формата и че файлът не
  е качен вече. Търсене, филтри, отваряне, управление на категориите.
- **Внасяне на много книги наведнъж:** таблица в Excel (CSV) + папка с
  файловете; преди внасяне се вижда кои редове са наред.
- **Сканиране на хартиени книги:** снимки с уеб камерата → PDF с разпознат
  текст (OCR), заглавие и автор от корицата. Всяка страница се чете, докато
  снимате следващата. Размазаната се хваща веднага. Прочетеното се проверява от
  изкуствен интелект (невронна мрежа), а където двата прочита се разминават,
  програмата пита. Всичко работи на компютъра, без интернет
  ([подробности](docs/ocr.md)).
- **Студенти:** библиотекарят задава полетата на профила (факултетен номер,
  специалност…), студентът ги попълва при първия вход.

- **Запитвания:** въпросите от „Питай библиотеката“ в приложението на
  студентите. Вижда се кой пита (име и факултет) или че въпросът е анонимен, а
  отговорът излиза от името на библиотеката.

- **Статистика:** кои издания, автори и категории се четат най-много и кога
  (по дни от седмицата и часове), за период и по факултет, курс и форма на
  обучение; експорт в CSV. Не се пази кой студент какво чете. Данните идват от
  [студентското приложение](docs/student-app.md).

- **Архив:** при всяко стартиране данните се архивират сами (пазят се
  последните 7 архива); ръчен архив на друг диск заедно с файловете на
  книгите; възстановяване, което може да се върне назад
  ([подробности](docs/backup.md)).

- **Видео уроци:** бутон „▶ Покажи ми“ до всяка част и меню „Помощ → Видео
  уроци…“ ([кои видеа и къде](docs/tutorials.md)).

![Таб „Запитвания“](docs/images/inquiries.png)

![Таб „Статистика“](docs/images/statistics.png)

![Полета на студентския профил](docs/images/student_fields.png)

### Студентското приложение (прототип)

Уеб приложение (`web/`) и сървър (`server/`) върху същата база: вход с
университетски Google акаунт (@trakia-uni.bg, [настройка](docs/google-login.md)),
профил, едно търсене в книгите на библиотеката и на живо в OpenAlex, PubMed,
Scopus, Web of Science и ProQuest, четец с избор на размера на шрифта, превод и
бележки, „Мои книги“ за четене без интернет, кратко резюме на всяка книга от ИИ и
„Питай библиотеката“ – с име или анонимно ([подробности](docs/student-app.md)).
Самата програма на библиотекаря засега е без вход.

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

C++17 · Qt 6 (Widgets, SQL, Network, Multimedia, Print Support, Test; Core Private за ZIP) · SQLite · CMake · Tesseract OCR · ONNX Runtime с невронната мрежа PP-OCRv5 за кирилица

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

### Готова папка (без Qt Creator)

Готова [се изтегля от GitHub](https://github.com/iwaka-tech/Library_System/releases/latest).
От кода се прави така:

```powershell
cmake --install build/release --prefix "C:/Библиотека"
```

Прави папка с двете програми – „Библиотекари“ и „Студенти“ – и с всичко, което им
трябва. Работят с общи данни и тръгват с двойно щракване, и на друг компютър с
Windows 11 ([как се прави и как работи](docs/gotova-papka.md)).

## Първи стъпки

1. **Материали → Качи файлове…** (или плъзнете файловете в таблицата):
   заглавието и авторът се попълват от самите книги.
2. **Материали → Внеси списък…:** много книги наведнъж – следвайте
   стъпките 1–4 в прозореца.
3. **Студенти → Полета на профила…:** какво попълват студентите (факултет,
   курс…).
4. **Запитвания:** изберете въпрос, напишете отговора и натиснете „Отговори“.
   Колко въпроса чакат, пише в името на таба.
5. **Статистика:** най-четените издания и кога се чете (след като
   студентското приложение започне да изпраща данни).

## Тестове

```
ctest --test-dir build/release --output-on-failure
```

40 комплекта с 951 тестови случая (unit и интеграционни). Покритието на
логиката е около 92 %. Подробности: [docs/testing.md](docs/testing.md).

## Структура

```
src/     код: librarycore (логика и база данни) + прозорците
server/  HTTP сървърът за студентското приложение
package/ готовата папка с двете програми
web/     студентското уеб приложение (Svelte + TypeScript)
sql/     схема на базата данни
tests/   автоматични тестове (Qt Test)
docs/    изисквания, тестване, диаграми
models/  невронната мрежа, която проверява сканирания текст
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

- [docs/student-app.md](docs/student-app.md) – студентското уеб приложение и сървърът: пускане, API, тестове

- [Задание](docs/zadanie.md)
- [Изисквания и бизнес правила](docs/requirements.md)
- [Тестване](docs/testing.md)
- [Вход с Google (за студентското приложение)](docs/google-login.md)
- [Сканиране и OCR](docs/ocr.md)
- [Видео уроци](docs/tutorials.md)
- [Архив и възстановяване](docs/backup.md)
- [Готовата папка](docs/gotova-papka.md)
- Диаграми (PlantUML): [Use Case](docs/diagrams/use-case.puml), [ER](docs/diagrams/er.puml)

## Предстои

- Студентско приложение: вход с Google (чака ИТ отдела), ключове за Scopus и Web of Science, EPUB, HTTPS на сървъра на университета (прототипът е в `server/` и `web/`)
- Качване на снимки от телефон чрез QR код
