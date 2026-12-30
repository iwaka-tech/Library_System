-- =====================================================================
-- Схема на базата данни: Библиотечна информационна система (SQLite)
-- =====================================================================
--
-- Общи решения:
--
-- 1) Датите се пазят като TEXT във формат 'YYYY-MM-DD' (ISO 8601).
--    SQLite няма отделен тип за дата. При този формат сравнението на
--    низове съвпада с хронологичния ред: '2026-01-31' < '2026-02-01'.
--    В C++ това е QDate::toString(Qt::ISODate).
--
-- 2) "INTEGER PRIMARY KEY" в SQLite автоматично получава следващата
--    свободна стойност при INSERT - не е нужно да подаваме id.
--
-- 3) Външните ключове (FOREIGN KEY) в SQLite са ИЗКЛЮЧЕНИ по подразбиране.
--    Програмата трябва да изпълни "PRAGMA foreign_keys = ON;" веднага след
--    отваряне на всяка връзка към базата. Без това REFERENCES не се проверява.
--
-- 4) NOT NULL не пречи на празен низ ''. Затова за задължителните текстови
--    полета има и CHECK (trim(поле) <> '').
--
-- 5) ON DELETE RESTRICT: базата отказва изтриване на ред, към който сочат
--    други редове. Така не може да се изтрие категория с материали или
--    материал/читател с история на заемания (бизнес правило БП-5).
-- =====================================================================


-- ---------------------------------------------------------------------
-- Категории (жанр / тема) на материалите. Пример, написан изцяло.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS categories (
    id   INTEGER PRIMARY KEY,
    name TEXT    NOT NULL UNIQUE CHECK (trim(name) <> '')
);


-- ---------------------------------------------------------------------
-- Библиотечни материали. Всеки ред е ЕДИН физически екземпляр с
-- инвентарен номер. Пример, написан изцяло.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS materials (
    id           INTEGER PRIMARY KEY,
    inventory_no TEXT    NOT NULL UNIQUE CHECK (trim(inventory_no) <> ''),

    -- В базата пазим кратък код, а на екрана показваме превод
    -- ("Книга", "Списание", "Друго"). Текстът в интерфейса може да се
    -- промени, без да се променят данните.
    type         TEXT    NOT NULL CHECK (type IN ('book', 'magazine', 'other')),

    title        TEXT    NOT NULL CHECK (trim(title) <> ''),
    author       TEXT,                       -- списанията често нямат автор

    -- Може да е NULL (материал без категория). RESTRICT: не може да се
    -- изтрие категория, докато има материали в нея.
    category_id  INTEGER REFERENCES categories(id) ON DELETE RESTRICT,

    -- Широк допустим диапазон. По-точната проверка (не в бъдещето) се
    -- прави в програмата, защото CHECK не може да използва текущата дата.
    year         INTEGER CHECK (year IS NULL OR year BETWEEN 1450 AND 2100),

    location     TEXT,                       -- напр. "Зала 2, рафт Б-4"

    -- ISBN (книги) или ISSN (списания), без тирета. НЕ е UNIQUE: всеки ред
    -- е един екземпляр, а няколко екземпляра от едно издание имат един и
    -- същ ISBN. Контролната цифра се проверява в програмата (БП-12).
    isbn         TEXT,

    -- Физическото състояние на екземпляра (ФИ-12, БП-8). Различно е от
    -- "зает/свободен": заетостта се изчислява от loans, а това е факт,
    -- който библиотекарят въвежда - книгата е изгубена или бракувана.
    status       TEXT    NOT NULL DEFAULT 'active'
                         CHECK (status IN ('active', 'lost', 'written_off'))
);

-- ВАЖНО: при добавяне на нова колона в съществуваща таблица тя трябва да
-- се добави и в Database::addMissingColumns() (src/database.cpp) - иначе
-- базите, създадени с по-стара версия на програмата, няма да я получат.


-- ---------------------------------------------------------------------
-- Читатели.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS readers (
    id            INTEGER PRIMARY KEY,
    reader_no     TEXT    NOT NULL UNIQUE CHECK (trim(reader_no) <> ''),
    first_name    TEXT    NOT NULL CHECK (trim(first_name) <> ''),
    last_name     TEXT    NOT NULL CHECK (trim(last_name) <> ''),

    -- TEXT, а не INTEGER: число губи водещата нула ("0888..." -> 888...)
    -- и не може да съдържа "+359" или интервали. Телефонът е идентификатор,
    -- а не количество - с него не се смята.
    phone         TEXT,
    email         TEXT,

    -- Ако програмата не подаде дата, базата слага днешната.
    -- Скобите около date(...) са задължителни за DEFAULT с израз.
    registered_on TEXT    NOT NULL DEFAULT (date('now', 'localtime')),

    -- Дата на анонимизиране (ФИ-13, БП-13). NULL = обикновен читател.
    -- При анонимизиране личните данни се заменят, но редът остава,
    -- за да не се губят заеманията (статистика).
    anonymized_on TEXT
);


-- ---------------------------------------------------------------------
-- Заемания. Всеки ред е едно заемане: кой читател, кой материал, кога.
-- Това е таблицата, която свързва materials и readers (връзка много-към-
-- много през времето: един читател заема много материали, един материал
-- се заема от много читатели - но не едновременно, вж. БП-1 по-долу).
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS loans (
    id          INTEGER PRIMARY KEY,
    material_id INTEGER NOT NULL REFERENCES materials(id) ON DELETE RESTRICT,
    reader_id   INTEGER NOT NULL REFERENCES readers(id)   ON DELETE RESTRICT,
    loan_date   TEXT    NOT NULL,
    due_date    TEXT    NOT NULL,
    return_date TEXT,              -- NULL = материалът още не е върнат

    -- Колко пъти е подновен срокът (ФИ-14). Горната граница (БП-11) е в
    -- програмата (LoanRules::MaxRenewals), за да може да се промени
    -- без промяна на базата.
    renewal_count INTEGER NOT NULL DEFAULT 0 CHECK (renewal_count >= 0),

    -- Проверки, които засягат няколко колони, се пишат след колоните.
    -- Сравнението на низове работи, защото датите са 'YYYY-MM-DD'.
    CHECK (due_date >= loan_date),
    CHECK (return_date IS NULL OR return_date >= loan_date)
);


-- ---------------------------------------------------------------------
-- Бизнес правило БП-1: материал, който е зает, не може да бъде зает отново.
--
-- Защо НЕ е UNIQUE (material_id)? Тогава всеки материал би могъл да има
-- само ЕДИН ред в loans за цялото си съществуване - след първото връщане
-- никой не би могъл да го заеме пак.
--
-- Частичен уникален индекс: уникалността важи само за редовете, които
-- отговарят на WHERE. Тук: сред НЕВЪРНАТИТЕ заемания (return_date IS NULL)
-- всеки material_id може да се среща най-много веднъж. Върнатите заемания
-- (история) не участват в проверката.
--
-- Програмата също проверява това преди INSERT и показва ясно съобщение,
-- но индексът е последната защита - работи дори при грешка в кода.
-- ---------------------------------------------------------------------
CREATE UNIQUE INDEX IF NOT EXISTS ux_loans_active_material
    ON loans(material_id)
    WHERE return_date IS NULL;


-- ---------------------------------------------------------------------
-- Индекси за по-бързо търсене и справки.
-- ---------------------------------------------------------------------
CREATE INDEX IF NOT EXISTS ix_materials_title    ON materials(title);
CREATE INDEX IF NOT EXISTS ix_materials_author   ON materials(author);
CREATE INDEX IF NOT EXISTS ix_materials_category ON materials(category_id);
CREATE INDEX IF NOT EXISTS ix_loans_material     ON loans(material_id); -- история на материал
CREATE INDEX IF NOT EXISTS ix_loans_reader       ON loans(reader_id);  -- история на читател
CREATE INDEX IF NOT EXISTS ix_loans_due_date     ON loans(due_date);   -- справка "просрочени"


-- ---------------------------------------------------------------------
-- Библиотекари: университетските имейли с пълен достъп до програмата.
-- Всеки друг потребител с имейл @trakia-uni.bg влиза като читател.
-- COLLATE NOCASE: "Ivan@trakia-uni.bg" и "ivan@trakia-uni.bg" са един имейл.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS librarians (
    email    TEXT PRIMARY KEY COLLATE NOCASE CHECK (trim(email) <> ''),
    added_on TEXT NOT NULL DEFAULT (date('now', 'localtime'))
);


-- ---------------------------------------------------------------------
-- Електронни ресурси (бази данни като Web of Science и Scopus).
-- Програмата само ги описва и отваря сайта им в браузъра. Само https://
-- адреси, за да не може да се отвори локален файл или друга програма.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS e_resources (
    id          INTEGER PRIMARY KEY,
    name        TEXT NOT NULL UNIQUE CHECK (trim(name) <> ''),
    url         TEXT NOT NULL CHECK (url LIKE 'https://%'),
    description TEXT
);


-- ---------------------------------------------------------------------
-- Електронни издания (дигиталната библиотека). Отделно от materials
-- (физическите екземпляри), защото нямат инвентарен номер, рафт и
-- заемане, а имат файл.
--
-- Файлът се пази в папка на диска под името на SHA-256 отпечатъка си
-- (вж. src/filestore.h); в базата е само описанието му.
-- UNIQUE(sha256): един и същ файл не може да се качи два пъти.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS e_editions (
    id          INTEGER PRIMARY KEY,
    title       TEXT    NOT NULL CHECK (trim(title) <> ''),
    author      TEXT,
    category_id INTEGER REFERENCES categories(id) ON DELETE RESTRICT,
    year        INTEGER CHECK (year IS NULL OR year BETWEEN 1450 AND 2100),
    isbn        TEXT,
    publisher   TEXT,
    language    TEXT,
    description TEXT,
    file_name   TEXT    NOT NULL CHECK (trim(file_name) <> ''),
    format      TEXT    NOT NULL CHECK (format IN ('epub', 'pdf', 'docx', 'doc', 'txt', 'odt',
                                                   'mobi', 'azw3', 'fb2', 'cbz', 'cbr')),
    file_size   INTEGER NOT NULL CHECK (file_size > 0),
    sha256      TEXT    NOT NULL UNIQUE CHECK (length(sha256) = 64),
    added_on    TEXT    NOT NULL DEFAULT (date('now', 'localtime'))
);
CREATE INDEX IF NOT EXISTS ix_e_editions_category ON e_editions(category_id);

-- Кратко резюме на книгата от ИИ - бутонът „Резюме“ в приложението на
-- студентите. Прави го сървърът, когато някой го поиска за пръв път, а после
-- го виждат всички. Кой го е поискал, не се записва.
CREATE TABLE IF NOT EXISTS edition_summaries (
    edition_id INTEGER PRIMARY KEY REFERENCES e_editions(id) ON DELETE CASCADE,
    body       TEXT NOT NULL CHECK (trim(body) <> ''),
    model      TEXT NOT NULL,                       -- кой модел го е написал
    created_on TEXT NOT NULL DEFAULT (date('now', 'localtime'))
);

-- По какво е написано - показва се под резюмето, за да може да се провери.
CREATE TABLE IF NOT EXISTS edition_summary_sources (
    edition_id INTEGER NOT NULL REFERENCES edition_summaries(edition_id) ON DELETE CASCADE,
    position   INTEGER NOT NULL,
    name       TEXT    NOT NULL CHECK (trim(name) <> ''),
    url        TEXT,                                -- NULL = описанието в каталога
    PRIMARY KEY (edition_id, position)
);


-- ---------------------------------------------------------------------
-- Профил на студента. Кои полета има профилът, решава библиотекарят
-- (student_fields), а студентът ги попълва при първи вход.
-- Схемата "поле - стойност" (EAV) позволява да се добавя ново поле,
-- без да се променя структурата на таблиците.
-- ---------------------------------------------------------------------
CREATE TABLE IF NOT EXISTS student_fields (
    id       INTEGER PRIMARY KEY,
    label    TEXT    NOT NULL UNIQUE CHECK (trim(label) <> ''),
    kind     TEXT    NOT NULL CHECK (kind IN ('text', 'number', 'choice', 'phone', 'date')),
    options  TEXT,                                  -- за 'choice': по един избор на ред
    required INTEGER NOT NULL DEFAULT 0 CHECK (required IN (0, 1)),
    position INTEGER NOT NULL DEFAULT 0             -- ред във формата
);

CREATE TABLE IF NOT EXISTS students (
    email        TEXT PRIMARY KEY COLLATE NOCASE CHECK (trim(email) <> ''),
    name         TEXT,                              -- от Google акаунта
    first_login  TEXT NOT NULL DEFAULT (datetime('now', 'localtime')),
    last_login   TEXT NOT NULL DEFAULT (datetime('now', 'localtime'))
);

-- CASCADE: изтрием ли поле или студент, стойностите му изчезват с него.
CREATE TABLE IF NOT EXISTS student_values (
    student_email TEXT    NOT NULL REFERENCES students(email) ON DELETE CASCADE,
    field_id      INTEGER NOT NULL REFERENCES student_fields(id) ON DELETE CASCADE,
    value         TEXT    NOT NULL,
    PRIMARY KEY (student_email, field_id)
);

-- Четене: една сесия = някой отвори издание и чете известно време.
-- Записите идват от студентското приложение; библиотекарят ги вижда
-- в таб "Статистика". Нарочно НЯМА колона за студента: броят се
-- заглавията, авторите и категориите, а не кой какво чете.
CREATE TABLE IF NOT EXISTS reading_sessions (
    id            INTEGER PRIMARY KEY,
    edition_id    INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,
    started_at    TEXT    NOT NULL,                 -- местно време до час: гггг-ММ-ддTчч:00:00
    minutes       INTEGER NOT NULL DEFAULT 0 CHECK (minutes >= 0 AND minutes <= 1440),
    -- Уникален номер, който дава телефонът/браузърът. Ако изпрати сесията
    -- повторно (напр. след офлайн четене), тя не се брои втори път.
    -- Уникалният индекс се създава в Database::addMissingColumns.
    client_id     TEXT
);
CREATE INDEX IF NOT EXISTS idx_reading_sessions_started ON reading_sessions(started_at);

-- Групата на читателя в момента на четенето (факултет, курс, форма...) -
-- само полетата "избор от списък", за филтрите в "Статистика". Стойностите
-- са ПРЕПИСАНИ от профила, а не свързани с него: така филтрите работят,
-- без сесията да сочи към човек.
CREATE TABLE IF NOT EXISTS reading_session_groups (
    session_id INTEGER NOT NULL REFERENCES reading_sessions(id) ON DELETE CASCADE,
    field_id   INTEGER NOT NULL REFERENCES student_fields(id) ON DELETE CASCADE,
    value      TEXT    NOT NULL,
    PRIMARY KEY (session_id, field_id)
);

-- Докъде е стигнал студентът в изданието (страница при PDF, място при EPUB).
CREATE TABLE IF NOT EXISTS reading_progress (
    student_email TEXT    NOT NULL REFERENCES students(email) ON DELETE CASCADE,
    edition_id    INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,
    position      TEXT    NOT NULL CHECK (length(position) <= 200),
    updated_at    TEXT    NOT NULL DEFAULT (datetime('now', 'localtime')),
    PRIMARY KEY (student_email, edition_id)
);

-- Отметки на студента. Първичният ключ пази да няма две на едно място.
CREATE TABLE IF NOT EXISTS bookmarks (
    student_email TEXT    NOT NULL REFERENCES students(email) ON DELETE CASCADE,
    edition_id    INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,
    position      TEXT    NOT NULL CHECK (trim(position) <> '' AND length(position) <= 200),
    note          TEXT    CHECK (note IS NULL OR length(note) <= 300),
    created_at    TEXT    NOT NULL DEFAULT (datetime('now', 'localtime')),
    PRIMARY KEY (student_email, edition_id, position)
);

-- Бележки на студента към издание. Цитатите от книгата са отделна таблица,
-- защото са много към една бележка (1:N); в текста се сочат с номер: [1].
CREATE TABLE IF NOT EXISTS notes (
    id            INTEGER PRIMARY KEY,
    student_email TEXT    NOT NULL REFERENCES students(email) ON DELETE CASCADE,
    edition_id    INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,
    body          TEXT    NOT NULL CHECK (length(body) <= 20000),
    created_at    TEXT    NOT NULL DEFAULT (datetime('now', 'localtime')),
    updated_at    TEXT    NOT NULL DEFAULT (datetime('now', 'localtime'))
);
CREATE INDEX IF NOT EXISTS idx_notes_student_edition ON notes(student_email, edition_id);

CREATE TABLE IF NOT EXISTS note_quotes (
    note_id      INTEGER NOT NULL REFERENCES notes(id) ON DELETE CASCADE,
    number       INTEGER NOT NULL CHECK (number >= 1),
    position     TEXT    NOT NULL CHECK (trim(position) <> '' AND length(position) <= 200),
    start_offset INTEGER NOT NULL DEFAULT 0 CHECK (start_offset >= 0),
    quote        TEXT    NOT NULL CHECK (trim(quote) <> '' AND length(quote) <= 2000),
    PRIMARY KEY (note_id, number)
);

-- „Питай библиотеката“: един ред = един разговор между студент и библиотеката.
-- Студентът избира как да пита:
--  - с името си: student_email сочи към профила му, а името и факултетът се
--    четат оттам. Изтрие ли профила си, изчезват и тези въпроси (CASCADE);
--  - анонимно: student_email е NULL и тук няма нищо за него. Браузърът му
--    получава случаен ключ, а в базата остава само SHA-256 на ключа, колкото
--    същият браузър да може да прочете отговора.
CREATE TABLE IF NOT EXISTS inquiries (
    -- AUTOINCREMENT: номерът на изтрит въпрос не се дава на следващия. Иначе
    -- отговор, който библиотекарят пише в момента, би отишъл при друг студент.
    id            INTEGER PRIMARY KEY AUTOINCREMENT,
    student_email TEXT    REFERENCES students(email) ON DELETE CASCADE,
    key_hash      TEXT    UNIQUE CHECK (length(key_hash) = 64),
    about         TEXT    CHECK (length(about) <= 300), -- за коя книга или статия е
    -- Докъде е стигнал всеки (номер на съобщение). По-ново съобщение от
    -- другата страна значи "чака отговор" или "има нов отговор".
    answered_to   INTEGER NOT NULL DEFAULT 0,       -- библиотеката
    seen_to       INTEGER NOT NULL DEFAULT 0,       -- студентът
    -- Точно едно от двете: или с име, или анонимен.
    CHECK ((student_email IS NULL) <> (key_hash IS NULL))
);
CREATE INDEX IF NOT EXISTS idx_inquiries_student ON inquiries(student_email);

-- Само дата, без час: по точния час анонимният въпрос би могъл да се свърже
-- с влизането на студента (students.last_login).
CREATE TABLE IF NOT EXISTS inquiry_messages (
    id         INTEGER PRIMARY KEY,
    inquiry_id INTEGER NOT NULL REFERENCES inquiries(id) ON DELETE CASCADE,
    author     TEXT    NOT NULL CHECK (author IN ('student', 'library')),
    body       TEXT    NOT NULL CHECK (trim(body) <> '' AND length(body) <= 4000),
    sent_on    TEXT    NOT NULL DEFAULT (date('now', 'localtime'))
);
CREATE INDEX IF NOT EXISTS idx_inquiry_messages_inquiry ON inquiry_messages(inquiry_id);

-- Сесии за вход в сървъра (уеб приложението). Пази се само SHA-256 на
-- токена - ако някой открадне базата, не може да влезе от чуждо име.
CREATE TABLE IF NOT EXISTS api_sessions (
    token_hash  TEXT PRIMARY KEY CHECK (length(token_hash) = 64),
    email       TEXT NOT NULL COLLATE NOCASE,
    name        TEXT,
    role        TEXT NOT NULL CHECK (role IN ('student', 'librarian')),
    created_at  TEXT NOT NULL DEFAULT (datetime('now', 'localtime')),
    expires_at  TEXT NOT NULL
);
