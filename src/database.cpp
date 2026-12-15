#include "database.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>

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
    // AppDataLocation зависи от QCoreApplication::applicationName(),
    // което се задава в main.cpp.
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    return QDir(dir).filePath(QStringLiteral("library.db"));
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
                ok = createSchema(errorMessage) && addMissingColumns(errorMessage);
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

bool Database::createSchema(QString *errorMessage)
{
    QSqlDatabase db = QSqlDatabase::database();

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

// Обновяване на база, създадена с по-стара версия на програмата.
//
// "CREATE TABLE IF NOT EXISTS" прескача таблица, която вече съществува -
// дори ако в schema.sql междувременно сме добавили нови колони. Затова
// тук проверяваме всяка по-нова колона и ако липсва, я добавяме с
// ALTER TABLE. Така потребителят не губи въведените данни.
//
// Определенията трябва да съвпадат с тези в schema.sql.
bool Database::addMissingColumns(QString *errorMessage)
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
    };

    for (const NewColumn &c : newColumns) {
        if (hasColumn(c.table, c.column))
            continue;
        // Имената на таблици и колони не могат да се подават с bindValue.
        // Тук са постоянни низове от кода (не от потребителя), затова е безопасно.
        QSqlQuery query;
        const QString sql = QStringLiteral("ALTER TABLE %1 ADD COLUMN %2 %3")
                                .arg(c.table, c.column, c.definition);
        if (!query.exec(sql)) {
            setError(errorMessage, QStringLiteral("Базата не може да бъде обновена:\n%1\n\nЗаявка:\n%2")
                                       .arg(query.lastError().text(), sql));
            return false;
        }
    }
    return true;
}

bool Database::hasColumn(const QString &table, const QString &column)
{
    // PRAGMA table_info връща по един ред за всяка колона; полето "name" е името ѝ.
    QSqlQuery query;
    if (!query.exec(QStringLiteral("PRAGMA table_info(%1)").arg(table)))
        return false;
    while (query.next()) {
        if (query.value(QStringLiteral("name")).toString() == column)
            return true;
    }
    return false;
}
