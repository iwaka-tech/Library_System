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

-- Четене: една сесия = студент отвори издание и чете известно време.
-- Записите ще идват от студентското приложение; библиотекарят ги вижда
-- в таб "Статистика". CASCADE: изтрием ли студента (личните данни) или
-- изданието, изчезват и сесиите му.
CREATE TABLE IF NOT EXISTS reading_sessions (
    id            INTEGER PRIMARY KEY,
    student_email TEXT    NOT NULL REFERENCES students(email) ON DELETE CASCADE,
    edition_id    INTEGER NOT NULL REFERENCES e_editions(id) ON DELETE CASCADE,
    started_at    TEXT    NOT NULL,                 -- местно време, гггг-ММ-ддTчч:мм:сс
    minutes       INTEGER NOT NULL DEFAULT 0 CHECK (minutes >= 0 AND minutes <= 1440)
);
CREATE INDEX IF NOT EXISTS idx_reading_sessions_started ON reading_sessions(started_at);
