# Библиотечна информационна система

[![CI](https://github.com/iwaka-tech/Library_System/actions/workflows/ci.yml/badge.svg)](https://github.com/iwaka-tech/Library_System/actions/workflows/ci.yml) ![C++17](https://img.shields.io/badge/C%2B%2B-17-blue) ![Qt 6](https://img.shields.io/badge/Qt-6-41cd52) [![License: MIT](https://img.shields.io/badge/license-MIT-lightgrey)](LICENSE)

> **In English:** a desktop library management system built with C++17, Qt 6
> and SQLite. It covers the catalog, readers, loans and reports (CSV/PDF
> export), and is backed by 212 automated test cases. The interface is in Bulgarian.

Десктоп приложение за библиотекари: каталог на материалите, читатели,
заемане и връщане, справки. Курсов проект по дисциплината „Информационни
системи“.

![Таб „Заемания“](docs/images/loans.png)

## Възможности

- **Материали:** добавяне, редактиране, изтриване и търсене на книги,
  списания и др.; проверка на ISBN/ISSN; отписване на изгубени и бракувани.
- **Читатели:** регистрация, търсене и анонимизиране на личните данни.
- **Заемания:** бързо заемане и връщане по номер (подходящо и за баркод
  скенер), автоматичен срок, просрочие в дни и подновяване.
- **Справки:** по категория, по автор, читатели със заети материали и
  просрочени заемания; експорт в CSV, печат и PDF.

![Таб „Справки“](docs/images/report_category.png)

### Основни правила

| Правило | Стойност |
|---|---|
| Срок за заемане | книга 30 дни, списание 7, друго 14 |
| Едновременни заемания | най-много 5 на читател |
| Просрочени материали | няма нови заемания, докато не се върнат |
| Подновяване | до 2 пъти, само преди срокът да изтече |

Пълният списък е в [docs/requirements.md](docs/requirements.md).

## Технологии

C++17 · Qt 6 (Widgets, SQL, Print Support, Test) · SQLite · CMake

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

1. **Материали → Добави:** въведете книга с инвентарен номер, напр. `INV-0001`.
2. **Читатели → Нов читател:** номерът (`R-00001`) се предлага автоматично.
3. **Заемания:** въведете номера на читателя и Enter, после инвентарния номер и Enter.
4. **Връщане:** въведете инвентарния номер в полето „Връщане“ и Enter.
5. **Справки:** изберете справка и я запишете в CSV или PDF.

## Тестове

```
ctest --test-dir build/release --output-on-failure
```

11 комплекта с 212 тестови случая (unit и интеграционни). Покритието на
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
- Диаграми (PlantUML): [Use Case](docs/diagrams/use-case.puml), [ER](docs/diagrams/er.puml)

## Предстои

- Управление на категориите от интерфейса
- Автоматичен архив и възстановяване на базата
- Готов за инсталиране пакет за Windows
