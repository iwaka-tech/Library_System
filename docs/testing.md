# Тестване

Автоматичните тестове са написани с **Qt Test**. Всеки файл `tests/tst_*.cpp`
е отделна малка програма („тестов комплект“). Общо: **11 комплекта, 212
тестови случая**. Qt Test отчита 234, защото брои и служебните
`initTestCase`/`cleanupTestCase` във всеки комплект. Тестовете покриват
**94,7 %** от редовете на логиката (`librarycore`).

## 1. Как се пускат

**От Qt Creator:** отворете проекта, после *Tools → Tests → Run All Tests*
(или панела *Test Results*). Qt Creator сам намира тестовете от
`CMakeLists.txt`.

**От командния ред** (след компилиране):

```
cd build/<папка на компилацията>
ctest --output-on-failure
```

`ctest` пуска всички комплекти и сам добавя папката `bin` на Qt към `PATH`
(вж. `add_library_test` в `CMakeLists.txt`). Не е нужно нищо да се
настройва ръчно.

## 2. Нива на тестване

| Ниво | Какво се проверява | Комплекти |
|------|--------------------|-----------|
| **Unit** (без база данни) | Една функция или клас сам по себе си: изчисления, проверки, форматиране | `tst_isbn`, `tst_loanrules`, `tst_models`, `tst_reportexport`, `tst_datetableitem`, както и `validate_*` тестовете в repository комплектите |
| **Интеграционни** (код + истинска SQLite база) | Repository и service класовете заедно с базата: SQL заявки, ограничения (UNIQUE, CHECK, FOREIGN KEY), транзакции | `tst_database`, `tst_categoryrepository`, `tst_materialrepository`, `tst_readerrepository`, `tst_loanservice`, `tst_reportservice` |
| **Ръчни / системни** (през интерфейса) | Цели сценарии така, както ги прави библиотекарят | Списъкът в раздел 6 |

Интеграционните тестове използват база **в паметта** (`":memory:"`). Всеки
тест получава нова празна база в `init()`, а `cleanup()` я затваря. Затова:
- тестовете не зависят един от друг;
- никога не пипат истинската база на потребителя;
- са бързи: всички 11 комплекта минават за няколко секунди.

## 3. Комплектите

| Комплект | Ниво | Случаи | Какво проверява |
|----------|------|-------:|-----------------|
| `tst_isbn` | unit | 19 | Нормализиране и контролна цифра на ISBN-10, ISBN-13 и ISSN |
| `tst_loanrules` | unit | 14 | Срок по вид материал, срок през края на месец/година, просрочие (граници) |
| `tst_models` | unit | 25 | Текстове за видове и статуси, `Reader`, `Loan`, `SqlUtil` (NULL, дати) |
| `tst_reportexport` | unit | 17 | CSV (кавички, `;`, BOM, CSV injection), HTML за печат (екраниране) |
| `tst_datetableitem` | unit | 4 | Дата в таблица: формат `дд.ММ.гггг` и хронологично подреждане |
| `tst_database` | интегр. | 9 | Създаване и обновяване на схемата, външни ключове, грешен файл |
| `tst_categoryrepository` | интегр. | 3 | Началните категории и подреждането им |
| `tst_materialrepository` | интегр. | 35 | Проверки, запис, редакция, изтриване, отписване, търсене, SQL injection |
| `tst_readerrepository` | интегр. | 44 | Проверки, запис, анонимизиране, търсене, подреждане |
| `tst_loanservice` | интегр. | 29 | Заемане, връщане, подновяване, лимити, търсене, повредена база |
| `tst_reportservice` | интегр. | 13 | Четирите справки: филтри, подреждане, просрочие, повредена база |

## 4. Проследимост: изисквания → тестове

Всяко изискване от `requirements.md` има поне един тест. Изключение са
тези, които още не са реализирани.

| Изискване | Тестове |
|-----------|---------|
| ФИ-1 материали | `tst_materialrepository`: `insert*`, `update*`, `remove*`, `validate_*` |
| ФИ-2 категории | `tst_categoryrepository` (управлението на категории предстои) |
| ФИ-3 читатели | `tst_readerrepository`: `insert*`, `update*`, `remove*`, `validate_*` |
| ФИ-4 заемане и срок | `tst_loanservice`: `lend_bookGetsThirtyDays`, `lend_magazineGetsSevenDays`; `tst_loanrules`: `dueDate` |
| ФИ-5 връщане и просрочие | `tst_loanservice`: `return_*`; `tst_loanrules`: `overdueDays` |
| ФИ-6 търсене със статус | `tst_materialrepository`: `search*` |
| ФИ-7…ФИ-10 справки | `tst_reportservice` |
| ФИ-11 архив | — (стъпка 8) |
| ФИ-12 отписване | `tst_materialrepository`: `writeOff*`, `cannotWriteOffBorrowedMaterial`, `restore*`; `tst_reportservice`: `byCategory_excludesWrittenOff` |
| ФИ-13 анонимизиране | `tst_readerrepository`: `anonymize*`; `tst_loanservice`: `lend_rejectsAnonymizedReader` |
| ФИ-14 подновяване | `tst_loanservice`: `renew_*` |
| ФИ-15 бързо заемане | `findByInventoryNoTrimsInput`, `findByReaderNoTrimsInput` + ръчни сценарии 4–5 |
| ФИ-16 CSV / PDF | `tst_reportexport` + ръчни сценарии 11–12 |
| БП-1 зает не се заема | `tst_database`: `cannotLoanBorrowedMaterial`; `tst_loanservice`: `lend_rejectsBorrowedMaterial`, `return_allowsLendingAgain` |
| БП-2 дата на връщане | `return_beforeLoanDateIsRejected`, `return_inFutureIsRejected`, `returnWithInvalidDateIsRejected` |
| БП-3 срокове | `tst_loanrules`: `loanPeriodDays`, `dueDate` |
| БП-4 просрочие | `tst_loanrules`: `overdueDays`; `return_lateGivesOverdueDays`; `counts` |
| БП-5 изтриване с история | `removeWithLoansIsRejected` (материали и читатели) |
| БП-6 уникални номера | `insertRejectsDuplicate*`, `updateRejectsDuplicate*` |
| БП-7 задължителни полета | `validate_requiredFields`, `validate_rejectsEmptyInventoryNo`, `validate_rejectsBlankTitle` |
| БП-8 отписан материал | `lend_rejectsWrittenOffMaterial`, `cannotWriteOffBorrowedMaterial` |
| БП-9 лимит 5 | `lend_respectsLimit` |
| БП-10 блокиране при просрочие | `lend_rejectsReaderWithOverdue`, `lend_allowedOnDueDay` |
| БП-11 подновяване | `renew_extendsFromToday`, `renew_atMostTwice`, `renew_overdueIsRejected`, `renew_onDueDayIsAllowed` |
| БП-12 ISBN | `tst_isbn`; `validate_*Isbn*` |
| БП-13 анонимизиране | `anonymizeWithActiveLoanIsRejected`, `anonymizedReaderCannotBeEdited`, `lend_rejectsAnonymizedReader` |
| БП-14 архиви | — (стъпка 8) |
| НФИ-3 SQL injection | `sqlInjectionIsStoredAsPlainText` |
| НФИ-4 невалидни данни | `validate_*`, `validate_rejectsFutureRegistration`; в интерфейса – календар с граници |

## 5. Как са избрани случаите

**Гранични стойности.** Грешките „с едно“ стават точно на границите,
затова те са тествани изрично:
- в деня на срока заемането **не е** просрочено, а на следващия ден е
  (`overdueDays`, `lend_allowedOnDueDay`, `renew_onDueDayIsAllowed`,
  `overdue_dueTodayIsNotOverdue`);
- 5-ото заемане минава, 6-ото не (`lend_respectsLimit`);
- 2 подновявания минават, 3-тото не (`renew_atMostTwice`);
- срок през края на месеца, на годината и през 29 февруари (`dueDate`).

**Негативни сценарии.** Освен „правилния път“ се проверява и какво става
при грешка:
- грешни входни данни: празни полета, невалиден ISBN, телефон, имейл,
  бъдеща дата;
- несъществуващ запис (id 999), повторно връщане, дублиран номер;
- **повредена база**: тестовете `damagedDatabase*` изтриват таблицата
  `loans` и проверяват, че програмата връща съобщение за грешка, а не се
  срива;
- **грешен файл** вместо база: `openRejectsFileThatIsNotADatabase`. Този
  тест откри и поправихме малка грешка в `Database::open`: при неуспех
  връзката се затваряше, докато още се използваше.

**„Пътуване във времето“.** `LoanService` и `ReportService` получават „днес“
като параметър, вместо сами да викат `QDate::currentDate()`. Затова
тестът може да заеме книга на дата T и да провери какво става на T+30 и
T+31, без да чака месец.

**Data-driven тестове.** Когато една проверка се повтаря с много
стойности (ISBN, телефони, срокове), стойностите са в таблица
(`_data()` + `QFETCH`). Всеки ред е отделен случай с име.

**Проверка, че тестът наистина хваща грешка.** За важните тестове
нарочно развалихме кода и проверихме, че тестът пада. Например при
старото подреждане на върнатите заемания `search_order` пада. След това
върнахме правилния код.

## 6. Ръчни сценарии (през интерфейса)

Интерфейсът (табовете и диалозите) не е покрит от автоматични тестове.
Логиката, която той вика, е тествана. Сценариите по-долу проверяват
самия интерфейс. Изпълняват се ръчно преди предаване, а колоната
„✓“ се попълва.

| № | Стъпки | Очакван резултат | ✓ |
|--:|--------|------------------|:-:|
| 1 | Материали → Добави, без заглавие → ОК | Съобщение, че заглавието е задължително; прозорецът остава отворен | |
| 2 | Добави материал с ISBN `978-954-000-000-0` | Съобщение за невалиден ISBN | |
| 3 | Добави втори материал със същия инв. № | Съобщение за дублиран номер | |
| 4 | Заемания: читател `R-00001` + Enter, инв. № + Enter | Зелено съобщение със срок след 30 дни (книга); курсорът остава за следващата книга | |
| 5 | Опит да се заеме същата книга от друг читател | Червено съобщение с датата, на която ще се освободи | |
| 6 | Шесто заемане за един читател | Отказ: лимитът е 5 | |
| 7 | „Върни с дата…“: опит за дата преди заемането | Календарът не позволява такава дата | |
| 8 | „Поднови“ трети път | Отказ: най-много 2 подновявания | |
| 9 | Изтриване на читател със заемания | Отказ с предложение за „Анонимизирай“ | |
| 10 | Анонимизиране на читател с невърнати книги | Отказ | |
| 11 | Справки → Просрочени → Експорт в CSV → отваряне в Excel | Колоните са разделени правилно, кирилицата се чете | |
| 12 | Справки → Запази като PDF при много редове | PDF на хоризонтален лист, заглавният ред се повтаря на всяка страница, страниците са номерирани | |
| 13 | Отписване на зает материал | Отказ: първо трябва да се върне | |
| 14 | Читатели: смяна на езика на Windows на английски | Датите остават във формат `дд.ММ.гггг` | |

## 7. Покритие на кода

Покритието показва кои редове от кода се изпълняват поне веднъж от
тестовете. Измерено е с `gcov` (идва с компилатора MinGW):

| Файл | Преди | След |
|------|------:|-----:|
| `categoryrepository.cpp` | 0 % | 77 % |
| `database.cpp` | 70 % | 86 % |
| `material.cpp` | 68 % | 100 % |
| `materialrepository.cpp` | 86 % | 94 % |
| `readerrepository.cpp` | 88 % | 95 % |
| `loanservice.cpp` | 91 % | 96 % |
| `reportservice.cpp` | 96 % | 99 % |
| `reportexport.cpp` | 93 % | 93 % |
| `isbn.cpp`, `loanrules.cpp` | 98–100 % | 98–100 % |
| **Общо `librarycore`** | **86,8 %** | **94,7 %** |

Непокритите редове са почти само клоните „SQL заявката се провали
по средата на операцията“ (напр. дискът се напълни между две заявки).
Такава ситуация не може да се предизвика надеждно в тест. 100 % покритие
не е цел само по себе си: важното е всяко бизнес правило и всяка граница
да са проверени (раздел 4 и 5).

Как се измерва (по желание):

```
cmake -S . -B build/coverage -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_FLAGS="--coverage -O0" -DCMAKE_EXE_LINKER_FLAGS="--coverage"
cmake --build build/coverage
cd build/coverage && ctest
gcov -n -o CMakeFiles/librarycore.dir/src/loanservice.cpp.gcda ../../src/loanservice.cpp
```

## 8. Как да добавите нов тест

1. В класа на комплекта, под `private slots:`, добавете ред
   `void имеНаТеста();`.
2. Напишете функцията: подгответе данни → извикайте кода → проверете с
   `QVERIFY(условие)` или `QCOMPARE(получено, очаквано)`.
3. За нов комплект: създайте `tests/tst_нещо.cpp` (по образец на
   `tst_loanrules.cpp`) и добавете `add_library_test(tst_нещо)` в
   `CMakeLists.txt`.
