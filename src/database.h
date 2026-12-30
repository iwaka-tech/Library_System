#pragma once

#include <QString>
#include <QStringList>

class QSqlDatabase;

// Отговаря за връзката със SQLite базата данни:
//   - отваря (или създава) файла на базата;
//   - включва проверката на външните ключове (PRAGMA foreign_keys);
//   - създава таблиците от schema.sql, ако още ги няма.
//
// Използва "връзката по подразбиране" на Qt (default connection). Затова
// останалите класове могат просто да пишат QSqlQuery query; без да
// подават обект за базата.
class Database
{
public:
    // Къде се пази базата, ако не е казано друго:
    // C:/Users/<потребител>/AppData/Roaming/LibrarySystem/library.db
    // (папката за данни на приложението - там винаги има право на запис,
    // за разлика от Program Files).
    static QString defaultFilePath();

    // Отваря базата във filePath. Специалната стойност ":memory:" създава
    // временна база в паметта - използва се в тестовете.
    // При грешка връща false и записва описание в errorMessage.
    static bool open(const QString &filePath, QString *errorMessage);

    // Затваря връзката (безопасно е да се извика и ако няма отворена).
    static void close();

    // Разделя SQL скрипт на отделни заявки. Нужно е, защото
    // QSqlQuery::exec() изпълнява само ЕДНА заявка наведнъж.
    // Публична е, за да може да се тества.
    static QStringList splitSqlScript(const QString &script);

    // Номерът на последната промяна по данните (вж. migrateData). База с
    // по-голям номер е създадена с по-нова версия на програмата.
    static constexpr int DataVersion = 3;

    // Довежда базата в тази връзка до текущата версия: създава липсващите
    // таблици, добавя новите колони и прави еднократните промени по данните.
    // open() я вика сама; отделна е, за да може и стар архив да се обнови,
    // преди да бъде възстановен (вж. backup.h).
    static bool upgrade(const QSqlDatabase &db, QString *errorMessage);

private:
    static bool createSchema(QSqlDatabase db, QString *errorMessage);
    static bool addMissingColumns(const QSqlDatabase &db, QString *errorMessage);
    static bool migrateData(QSqlDatabase db, QString *errorMessage);
    static bool hasColumn(const QSqlDatabase &db, const QString &table, const QString &column);
    static bool reusesInquiryNumbers(const QSqlDatabase &db);
};
