#include "database.h"

#include "datafolder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

namespace {

const QString kSqliteDriver = QStringLiteral("QSQLITE");
const QString kSchemaResource = QStringLiteral(":/sql/schema.sql");

// Записва съобщението, само ако извикващият е подал къде да го запишем.
void setError(QString *errorMessage, const QString &text)
{
    if (errorMessage)
        *errorMessage = text;
}

} // namespace

QString Database::defaultFilePath()
{
    return DataFolder::file(QStringLiteral("library.db"));
}

bool Database::open(const QString &filePath, QString *errorMessage)
{
    close(); // ако вече има отворена връзка, започваме начисто

    if (!QSqlDatabase::isDriverAvailable(kSqliteDriver)) {
        setError(errorMessage, QStringLiteral("Липсва драйверът за SQLite (QSQLITE)."));
        return false;
    }

    // SQLite създава файла сам, но не и папката, в която е той.
    if (filePath != QLatin1String(":memory:"))
        QDir().mkpath(QFileInfo(filePath).absolutePath());

    bool ok = false;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(kSqliteDriver);
        db.setDatabaseName(filePath);
        if (!db.open()) {
            setError(errorMessage, QStringLiteral("Базата не може да бъде отворена:\n%1")
                                       .arg(db.lastError().text()));
        } else {
            // В SQLite проверката на външните ключове е ИЗКЛЮЧЕНА по подразбиране
            // и настройката важи само за текущата връзка - затова се включва тук,
            // при всяко отваряне, а не веднъж в schema.sql.
            QSqlQuery pragma(db);
            if (!pragma.exec(QStringLiteral("PRAGMA foreign_keys = ON")))
                setError(errorMessage, QStringLiteral("Не може да се включи проверката на външните ключове:\n%1")
                                           .arg(pragma.lastError().text()));
            else
                ok = upgrade(db, errorMessage);
        }
    } // db и pragma се унищожават тук: чак тогава close() може да премахне
      // връзката, без Qt да предупреди, че тя "още се използва".

    if (!ok)
        close(); // при грешка не оставяме наполовина отворена връзка
    return ok;
}

void Database::close()
{
    if (!QSqlDatabase::contains()) // няма връзка по подразбиране
        return;

    QString name;
    {
        // Обектът db трябва да е унищожен ПРЕДИ removeDatabase(),
        // иначе Qt предупреждава, че връзката още се използва.
        QSqlDatabase db = QSqlDatabase::database();
        name = db.connectionName();
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
}

QStringList Database::splitSqlScript(const QString &script)
{
    // 1) Махаме коментарите "-- ..." до края на реда. Иначе точка и
    //    запетая вътре в коментар би разделила заявката на грешно място.
    //    (Ограничение: "--" вътре в текст в кавички също би се отрязало;
    //    в нашата схема няма такъв случай.)
    QStringList lines = script.split(QLatin1Char('\n'));
    for (QString &line : lines) {
        const qsizetype commentStart = line.indexOf(QLatin1String("--"));
        if (commentStart >= 0)
            line.truncate(commentStart);
    }

    // 2) Разделяме по ";" и пропускаме празните парчета.
    QStringList statements;
    const QStringList parts = lines.join(QLatin1Char('\n')).split(QLatin1Char(';'));
    for (const QString &part : parts) {
        const QString statement = part.trimmed();
        if (!statement.isEmpty())
            statements.append(statement);
    }
    return statements;
}

bool Database::upgrade(const QSqlDatabase &db, QString *errorMessage)
{
    return createSchema(db, errorMessage) && addMissingColumns(db, errorMessage) && migrateData(db, errorMessage);
}

bool Database::createSchema(QSqlDatabase db, QString *errorMessage)
{
    // Началните данни на всяка таблица се добавят само когато таблицата
    // е НОВА. Иначе изтрит или преименуван от потребителя ред би се
    // появявал отново при всяко стартиране. (Таблица, добавена в по-нова
    // версия, получава началните си данни и в стара база.)
    struct Seed
    {
        QString table;
        QString resource;
    };
    const QList<Seed> seeds = {
        {QStringLiteral("categories"), QStringLiteral(":/sql/seed.sql")},
        {QStringLiteral("e_resources"), QStringLiteral(":/sql/seed_resources.sql")},
        {QStringLiteral("student_fields"), QStringLiteral(":/sql/seed_student_fields.sql")},
    };
    const QStringList existingTables = db.tables();
    QStringList scripts{kSchemaResource};
    for (const Seed &seed : seeds) {
        if (!existingTables.contains(seed.table))
            scripts << seed.resource;
    }

    QStringList statements;
    for (const QString &script : scripts) {
        QFile file(script);
        if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
            setError(errorMessage, QStringLiteral("Липсва ресурсът %1.").arg(script));
            return false;
        }
        statements << splitSqlScript(QString::fromUtf8(file.readAll()));
    }

    // Всички заявки в една транзакция: или се създава цялата схема,
    // или нищо (няма да остане база с половината таблици).
    db.transaction();
    QSqlQuery query(db);
    for (const QString &statement : statements) {
        if (!query.exec(statement)) {
            setError(errorMessage, QStringLiteral("Грешка при създаване на таблиците:\n%1\n\nЗаявка:\n%2")
                                       .arg(query.lastError().text(), statement));
            db.rollback();
            return false;
        }
    }
    if (!db.commit()) {
        setError(errorMessage, QStringLiteral("Схемата не може да бъде записана:\n%1")
                                   .arg(db.lastError().text()));
        return false;
    }
    return true;
}

// Еднократни промени по ДАННИТЕ (не по таблиците) в по-стари бази.
//
// SQLite пази в заглавието на файла едно число - user_version (по
// подразбиране 0). Ползваме го като "номер на последната приложена
// промяна": всяка промяна се изпълнява само веднъж. Ако библиотекарят
// после я отмени (напр. махне опция), тя НЕ се връща при следващо пускане.
bool Database::migrateData(QSqlDatabase db, QString *errorMessage)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA user_version")) || !q.next()) {
        setError(errorMessage, q.lastError().text());
        return false;
    }
    const int version = q.value(0).toInt();

    if (version < 1) {
        // 1: нов факултет (създаден през 2025 г.) в списъка "Факултет" на
        // профила - само ако го няма (новите бази го имат от началните данни).
        const QString faculty = QStringLiteral("Факултет „Дигитални и зелени технологии“");
        QSqlQuery read(db);
        read.exec(QStringLiteral("SELECT id, options FROM student_fields WHERE kind = 'choice' AND label = 'Факултет'"));
        while (read.next()) {
            QStringList options = read.value(1).toString().split(QLatin1Char('\n'));
            if (options.contains(faculty))
                continue;
            options.append(faculty);
            QSqlQuery update(db);
            update.prepare(QStringLiteral("UPDATE student_fields SET options = ? WHERE id = ?"));
            update.addBindValue(options.join(QLatin1Char('\n')));
            update.addBindValue(read.value(0));
            if (!update.exec()) {
                setError(errorMessage, update.lastError().text());
                return false;
            }
        }
        if (!q.exec(QStringLiteral("PRAGMA user_version = 1"))) {
            setError(errorMessage, q.lastError().text());
            return false;
        }
    }
    if (version < 3) {
        QStringList steps;
        // 2: статистиката на четенето става анонимна. Сесиите губят връзката
        // си със студента; преписва се само групата му (факултет, курс...),
        // а началото се закръгля до час. Нова база вече е такава.
        if (hasColumn(db, QStringLiteral("reading_sessions"), QStringLiteral("student_email"))) {
            steps << QStringLiteral("INSERT INTO reading_session_groups (session_id, field_id, value)"
                                    " SELECT r.id, v.field_id, v.value FROM reading_sessions r"
                                    " JOIN student_values v ON v.student_email = r.student_email"
                                    " JOIN student_fields f ON f.id = v.field_id AND f.kind = 'choice'")
                  << QStringLiteral("UPDATE reading_sessions SET started_at ="
                                    " COALESCE(strftime('%Y-%m-%dT%H:00:00', started_at), started_at)")
                  << QStringLiteral("ALTER TABLE reading_sessions DROP COLUMN student_email");
        }
        // 3: номерът на изтрит въпрос вече не се дава на следващия (защо - вж.
        // inquiries в schema.sql). SQLite не може да добави AUTOINCREMENT към
        // готова таблица, затова въпросите се преместват в нова. Съобщенията
        // се пазят настрани: DROP TABLE би ги изтрил заедно с въпросите.
        if (reusesInquiryNumbers(db)) {
            steps << QStringLiteral("CREATE TEMP TABLE kept_messages AS SELECT * FROM inquiry_messages")
                  << QStringLiteral("DELETE FROM inquiry_messages")
                  << QStringLiteral("CREATE TABLE new_inquiries (id INTEGER PRIMARY KEY AUTOINCREMENT,"
                                    " student_email TEXT REFERENCES students(email) ON DELETE CASCADE,"
                                    " key_hash TEXT UNIQUE CHECK (length(key_hash) = 64),"
                                    " about TEXT CHECK (length(about) <= 300),"
                                    " answered_to INTEGER NOT NULL DEFAULT 0,"
                                    " seen_to INTEGER NOT NULL DEFAULT 0,"
                                    " CHECK ((student_email IS NULL) <> (key_hash IS NULL)))")
                  << QStringLiteral("INSERT INTO new_inquiries SELECT * FROM inquiries")
                  << QStringLiteral("DROP TABLE inquiries")
                  << QStringLiteral("ALTER TABLE new_inquiries RENAME TO inquiries")
                  << QStringLiteral("CREATE INDEX idx_inquiries_student ON inquiries(student_email)")
                  << QStringLiteral("INSERT INTO inquiry_messages SELECT * FROM kept_messages")
                  << QStringLiteral("DROP TABLE kept_messages");
        }
        steps << QStringLiteral("PRAGMA user_version = 3");
        // В SQLite и ALTER TABLE, и user_version се връщат с ROLLBACK: при
        // грешка базата остава каквато е била и промяната се пробва пак.
        db.transaction();
        for (const QString &step : std::as_const(steps)) {
            if (!q.exec(step)) {
                setError(errorMessage, QStringLiteral("Базата не може да бъде обновена:\n%1\n\nЗаявка:\n%2")
                                           .arg(q.lastError().text(), step));
                db.rollback();
                return false;
            }
        }
        if (!db.commit()) {
            setError(errorMessage, db.lastError().text());
            return false;
        }
    }
    // При нова промяна тук: увеличете и Database::DataVersion.
    return true;
}

// Обновяване на база, създадена с по-стара версия на програмата.
//
// "CREATE TABLE IF NOT EXISTS" прескача таблица, която вече съществува -
// дори ако в schema.sql междувременно сме добавили нови колони. Затова
// тук проверяваме всяка по-нова колона и ако липсва, я добавяме с
// ALTER TABLE. Така потребителят не губи въведените данни.
//
// Определенията трябва да съвпадат с тези в schema.sql.
bool Database::addMissingColumns(const QSqlDatabase &db, QString *errorMessage)
{
    struct NewColumn
    {
        QString table;
        QString column;
        QString definition;
    };
    const QList<NewColumn> newColumns = {
        {QStringLiteral("materials"), QStringLiteral("isbn"), QStringLiteral("TEXT")},
        {QStringLiteral("materials"), QStringLiteral("status"),
         QStringLiteral("TEXT NOT NULL DEFAULT 'active'"
                        " CHECK (status IN ('active', 'lost', 'written_off'))")},
        {QStringLiteral("readers"), QStringLiteral("anonymized_on"), QStringLiteral("TEXT")},
        {QStringLiteral("loans"), QStringLiteral("renewal_count"),
         QStringLiteral("INTEGER NOT NULL DEFAULT 0 CHECK (renewal_count >= 0)")},
        {QStringLiteral("reading_sessions"), QStringLiteral("client_id"), QStringLiteral("TEXT")},
    };

    for (const NewColumn &c : newColumns) {
        if (hasColumn(db, c.table, c.column))
            continue;
        // Имената на таблици и колони не могат да се подават с bindValue.
        // Тук са постоянни низове от кода (не от потребителя), затова е безопасно.
        QSqlQuery query(db);
        const QString sql = QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                                .arg(c.table, c.column, c.definition);
        if (!query.exec(sql)) {
            setError(errorMessage, QStringLiteral("Базата не може да бъде обновена:\n%1\n\nЗаявка:\n%2")
                                       .arg(query.lastError().text(), sql));
            return false;
        }
    }
    // ALTER TABLE не може да добави UNIQUE колона - уникалността идва от
    // индекса. (В SQLite няколко NULL стойности в уникален индекс са позволени
    // - старите сесии без client_id не пречат.)
    QSqlQuery index(db);
    if (!index.exec(QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS ux_reading_sessions_client"
                                   " ON reading_sessions(client_id)"))) {
        setError(errorMessage, QStringLiteral("Базата не може да бъде обновена:\n%1").arg(index.lastError().text()));
        return false;
    }
    return true;
}

// Таблицата с въпросите от първата ѝ версия - без AUTOINCREMENT.
bool Database::reusesInquiryNumbers(const QSqlDatabase &db)
{
    QSqlQuery query(db); // sqlite_master пази CREATE заявката на всяка таблица
    return query.exec(QStringLiteral("SELECT 1 FROM sqlite_master WHERE name = 'inquiries'"
                                     " AND sql NOT LIKE '%AUTOINCREMENT%'"))
           && query.next();
}

bool Database::hasColumn(const QSqlDatabase &db, const QString &table, const QString &column)
{
    // PRAGMA table_info връща по един ред за всяка колона; полето "name" е името ѝ.
    QSqlQuery query(db);
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    while (query.next()) {
        if (query.value(QStringLiteral("name")).toString() == column)
            return true;
    }
    return false;
}
