#include "backup.h"

#include "database.h"
#include "filestore.h"
#include "sqlutil.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUuid>

#include <algorithm>

using SqlUtil::setError;

namespace {

const QString kTimeFormat = QStringLiteral("yyyy-MM-dd_HH-mm-ss");
const QString kFilesFolder = QStringLiteral("files");

QString prefixOf(BackupInfo::Kind kind)
{
    switch (kind) {
    case BackupInfo::Automatic:
        return QStringLiteral("auto-");
    case BackupInfo::BeforeRestore:
        return QStringLiteral("before-restore-");
    case BackupInfo::Manual:
        break;
    }
    return QStringLiteral("library-");
}

// Отделна връзка към друг файл на база. Затваря се сама в деструктора
// (RAII) - и при грешка, и при ранен return. Заявките към нея трябва да са
// унищожени преди това, затова се създава ПРЕДИ тях.
class FileConnection
{
public:
    explicit FileConnection(const QString &path)
        : m_name(QStringLiteral("backup-") + QUuid::createUuid().toString(QUuid::WithoutBraces))
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_name);
        db.setDatabaseName(path);
        db.open();
    }
    ~FileConnection()
    {
        QSqlDatabase::database(m_name, false).close();
        QSqlDatabase::removeDatabase(m_name);
    }
    FileConnection(const FileConnection &) = delete;
    FileConnection &operator=(const FileConnection &) = delete;

    QSqlDatabase db() const { return QSqlDatabase::database(m_name, false); }

private:
    QString m_name;
};

// Една заявка без резултат. Заявката се унищожава веднага - SQLite не
// позволява VACUUM и DETACH, докато друга заявка още е отворена.
bool run(const QSqlDatabase &db, const QString &sql, QString *errorMessage, const QVariant &value = {})
{
    QSqlQuery q(db);
    bool ok = q.prepare(sql);
    if (ok && value.isValid())
        q.addBindValue(value);
    ok = ok && q.exec();
    if (!ok)
        setError(errorMessage, q.lastError().databaseText());
    return ok;
}

int intValue(const QSqlDatabase &db, const QString &sql)
{
    QSqlQuery q(db);
    return q.exec(sql) && q.next() ? q.value(0).toInt() : 0;
}

// Имената не могат да се подават с bindValue - ограждаме ги в кавички.
QString quoted(QString name)
{
    return QLatin1Char('"') + name.replace(QLatin1Char('"'), QLatin1String("\"\"")) + QLatin1Char('"');
}

QStringList columnsOf(const QSqlDatabase &db, const QString &table)
{
    QStringList columns;
    QSqlQuery q(db);
    q.exec(QStringLiteral("PRAGMA table_info(%1)").arg(quoted(table)));
    while (q.next())
        columns << q.value(1).toString(); // 1 = името на колоната
    return columns;
}

// Здрава ли е базата: SQLite проверява всяка страница и всеки индекс.
bool checkIntegrity(const QSqlDatabase &db, QString *errorMessage)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("PRAGMA integrity_check")) || !q.next()) {
        setError(errorMessage, QStringLiteral("Файлът не е база данни или е повреден.\n%1").arg(q.lastError().databaseText()));
        return false;
    }
    if (q.value(0).toString() != QLatin1String("ok")) {
        setError(errorMessage, QStringLiteral("Базата е повредена:\n%1").arg(q.value(0).toString()));
        return false;
    }
    return true;
}

// Свободно име: ако в същата секунда вече има архив, взима следващата.
QString freePath(const QString &folder, const QString &prefix, QDateTime now)
{
    for (;; now = now.addSecs(1)) {
        const QString path = QDir(folder).filePath(prefix + now.toString(kTimeFormat) + QStringLiteral(".db"));
        if (!QFileInfo::exists(path))
            return path;
    }
}

// Копие на базата в partPath. VACUUM INTO прави снимка към един момент, дори
// сървърът да пише в същата база. Просто копиране на файла не е безопасно:
// може да хване запис наполовина.
bool copyDatabase(const QSqlDatabase &db, const QString &partPath, QString *errorMessage)
{
    QFile::remove(partPath); // останало от прекъснат архив
    QString error;
    bool ok = run(db, QStringLiteral("VACUUM INTO ?"), &error, partPath);
    if (ok) {
        // Архив, който не е проверен, не е архив.
        FileConnection copy(partPath);
        ok = checkIntegrity(copy.db(), &error);
    }
    if (!ok) {
        QFile::remove(partPath);
        setError(errorMessage, QStringLiteral("Архивът не може да бъде създаден:\n%1").arg(error));
    }
    return ok;
}

// Прекъснат архив остава с разширение .part и никога не се взима за готов.
bool finish(const QString &partPath, const QString &path, QString *errorMessage)
{
    if (QFile::rename(partPath, path))
        return true;
    QFile::remove(partPath);
    setError(errorMessage, QStringLiteral("Архивът не може да бъде записан:\n%1").arg(QDir::toNativeSeparators(path)));
    return false;
}

bool makeFolder(const QString &folder, QString *errorMessage)
{
    if (QDir().mkpath(folder))
        return true;
    setError(errorMessage, QStringLiteral("Папката не може да бъде създадена:\n%1").arg(QDir::toNativeSeparators(folder)));
    return false;
}

// Работно копие на архива в tempDir, проверено и обновено до текущата версия
// на таблиците. Така самият архив не се променя, дори да е от стара версия.
// Връща пътя до копието; празен при грешка.
QString prepareCopy(const QString &path, const QTemporaryDir &tempDir, QString *errorMessage)
{
    const QString copy = tempDir.filePath(QStringLiteral("restore.db"));
    QFile source(path);
    if (!tempDir.isValid() || !source.copy(copy)) {
        setError(errorMessage, QStringLiteral("Архивът не може да бъде прочетен:\n%1").arg(source.errorString()));
        return {};
    }
    // Архив от диск само за четене дава копие само за четене.
    QFile::setPermissions(copy, QFile::ReadOwner | QFile::WriteOwner);

    FileConnection file(copy);
    if (!checkIntegrity(file.db(), errorMessage))
        return {};
    const QStringList tables = file.db().tables();
    for (const char *table : {"categories", "materials", "readers", "loans"}) {
        if (!tables.contains(QLatin1String(table))) {
            setError(errorMessage, QStringLiteral("Този файл не е архив на библиотечната система."));
            return {};
        }
    }
    const QString newer = QStringLiteral("Архивът е направен с по-нова версия на програмата.\n"
                                         "Обновете програмата и опитайте отново.");
    if (intValue(file.db(), QStringLiteral("PRAGMA user_version")) > Database::DataVersion) {
        setError(errorMessage, newer);
        return {};
    }
    if (!Database::upgrade(file.db(), errorMessage))
        return {};
    // Таблица или колона, която не познаваме, би се загубила мълчаливо -
    // затова отказваме.
    const QSqlDatabase current = QSqlDatabase::database();
    if (current.isOpen()) {
        const QStringList copyTables = file.db().tables();
        for (const QString &table : copyTables) {
            const QStringList known = columnsOf(current, table);
            const QStringList columns = columnsOf(file.db(), table);
            for (const QString &column : columns) {
                if (!known.contains(column)) {
                    setError(errorMessage, newer);
                    return {};
                }
            }
        }
    }
    return copy;
}

struct StoredFile
{
    QString sha256;
    QString format;
};

std::optional<QList<StoredFile>> filesOf(const QSqlDatabase &db, QString *errorMessage)
{
    QSqlQuery q(db);
    if (!q.exec(QStringLiteral("SELECT sha256, format FROM e_editions ORDER BY id"))) {
        setError(errorMessage, q.lastError().databaseText());
        return std::nullopt;
    }
    QList<StoredFile> files;
    while (q.next())
        files.append({q.value(0).toString(), q.value(1).toString()});
    return files;
}

// Копира от from в to файловете, които още ги няма там.
bool copyFiles(const QList<StoredFile> &files, const FileStore &from, const FileStore &to,
               const Backup::Progress &progress, int *copied, int *missing, QString *errorMessage)
{
    const int total = int(files.size());
    for (int i = 0; i < total; ++i) {
        if (progress && !progress(i, total)) {
            setError(errorMessage, QStringLiteral("Отказано от потребителя."));
            return false;
        }
        const StoredFile &f = files.at(i);
        const QString target = to.pathFor(f.sha256, f.format);
        if (!target.isEmpty() && QFileInfo::exists(target))
            continue;
        const QString source = from.pathFor(f.sha256, f.format);
        // Името е отпечатъкът на съдържанието - така се познава повреден файл.
        if (source.isEmpty() || !QFileInfo::exists(source) || FileStore::sha256Of(source) != f.sha256) {
            ++*missing;
            continue;
        }
        if (!to.store(source, f.sha256, f.format, errorMessage))
            return false;
        ++*copied;
    }
    if (progress)
        progress(total, total);
    return true;
}

// Пълни таблиците на отворената база от прикачената (ATTACH) "restored".
// Вика се вътре в транзакция.
bool replaceTables(const QSqlDatabase &db, QString *errorMessage)
{
    const QStringList tables = db.tables();
    for (const QString &table : tables) {
        const QString name = quoted(table);
        if (!run(db, QStringLiteral("DELETE FROM main.%1").arg(name), errorMessage))
            return false;
        // Старите влизания на студентите не се връщат: иначе би оживяла
        // сесия, от която студентът вече е излязъл. Просто влизат отново.
        if (table == QLatin1String("api_sessions"))
            continue;
        // Колоните се изброяват по име: в обновена база (ALTER TABLE) редът
        // им е различен от този в нова база и "SELECT *" би ги разместил.
        QStringList columns;
        const QStringList names = columnsOf(db, table);
        for (const QString &column : names)
            columns << quoted(column);
        const QString list = columns.join(QLatin1String(", "));
        if (!run(db, QStringLiteral("INSERT INTO main.%1 (%2) SELECT %2 FROM restored.%1").arg(name, list), errorMessage))
            return false;
    }
    // Проверката на външните ключове беше изключена - правим я накрая.
    QSqlQuery check(db);
    if (!check.exec(QStringLiteral("PRAGMA main.foreign_key_check"))) {
        setError(errorMessage, check.lastError().databaseText());
        return false;
    }
    if (check.next()) {
        setError(errorMessage, QStringLiteral("В архива има записи, които сочат към липсващи данни (таблица %1).")
                                   .arg(check.value(0).toString()));
        return false;
    }
    return true;
}

} // namespace

Backup::Backup(QString folder, QString filesRoot)
    : m_folder(std::move(folder))
    , m_filesRoot(std::move(filesRoot))
{
}

QString Backup::defaultFolder()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("backups"));
}

bool Backup::createAutomatic(const QString &databasePath, QString *errorMessage, const QDateTime &now) const
{
    if (!QFileInfo::exists(databasePath))
        return true;
    if (!makeFolder(m_folder, errorMessage))
        return false;

    const QString path = freePath(m_folder, prefixOf(BackupInfo::Automatic), now);
    const QString part = path + QStringLiteral(".part");
    {
        FileConnection source(databasePath);
        if (!copyDatabase(source.db(), part, errorMessage))
            return false; // старите архиви не се пипат - може да са единствените здрави
    }

    // Програмата е пускана, но нищо не е променено: еднакъв архив само би
    // изместил някой по-стар и полезен.
    const QList<BackupInfo> existing = list();
    for (const BackupInfo &b : existing) {
        if (b.kind != BackupInfo::Automatic)
            continue;
        if (FileStore::sha256Of(b.path) == FileStore::sha256Of(part)) {
            QFile::remove(part);
            return true;
        }
        break; // сравняваме само с най-новия
    }
    if (!finish(part, path, errorMessage))
        return false;
    removeOld(BackupInfo::Automatic);
    return true;
}

std::optional<ManualBackup> Backup::createManual(const QString &targetFolder, bool includeFiles, QString *errorMessage,
                                                 const Progress &progress, const QDateTime &now) const
{
    if (!makeFolder(targetFolder, errorMessage))
        return std::nullopt;
    ManualBackup result;
    result.path = freePath(targetFolder, prefixOf(BackupInfo::Manual), now);
    const QString part = result.path + QStringLiteral(".part");
    if (!copyDatabase(QSqlDatabase::database(), part, errorMessage))
        return std::nullopt;

    if (includeFiles) {
        // Списъкът е от копието, а не от живата база - така архивът и
        // файловете му са от един и същ момент.
        std::optional<QList<StoredFile>> files;
        {
            FileConnection copy(part);
            files = filesOf(copy.db(), errorMessage);
        }
        const FileStore target(QDir(targetFolder).filePath(kFilesFolder));
        if (!files
            || !copyFiles(*files, FileStore(m_filesRoot), target, progress, &result.filesCopied, &result.filesMissing,
                          errorMessage)) {
            QFile::remove(part);
            return std::nullopt;
        }
    }
    // Чак сега архивът получава истинското си име: има ли .db файл, той е пълен.
    if (!finish(part, result.path, errorMessage))
        return std::nullopt;
    return result;
}

QList<BackupInfo> Backup::list() const
{
    // Само имена, които ние сме дали - чужд файл в папката не се показва и
    // (по-важното) не може да бъде изтрит от removeOld().
    static const QRegularExpression pattern(
        QStringLiteral("^(auto|before-restore)-(\\d{4}-\\d{2}-\\d{2}_\\d{2}-\\d{2}-\\d{2})\\.db$"));
    QList<BackupInfo> result;
    const QFileInfoList files = QDir(m_folder).entryInfoList({QStringLiteral("*.db")}, QDir::Files);
    for (const QFileInfo &file : files) {
        const QRegularExpressionMatch match = pattern.match(file.fileName());
        const QDateTime created = QDateTime::fromString(match.captured(2), kTimeFormat);
        if (!match.hasMatch() || !created.isValid())
            continue;
        BackupInfo info;
        info.path = file.absoluteFilePath();
        info.kind = match.captured(1) == QLatin1String("auto") ? BackupInfo::Automatic : BackupInfo::BeforeRestore;
        info.createdAt = created;
        info.size = file.size();
        result.append(info);
    }
    std::sort(result.begin(), result.end(),
              [](const BackupInfo &a, const BackupInfo &b) { return a.createdAt > b.createdAt; });
    return result;
}

std::optional<BackupInfo> Backup::bestForRecovery() const
{
    // "Преди възстановяване" са данни, от които библиотекарят нарочно се е
    // отказал - затова са чак втори избор, дори да са по-нови.
    const QList<BackupInfo> all = list();
    for (const BackupInfo::Kind kind : {BackupInfo::Automatic, BackupInfo::BeforeRestore}) {
        for (const BackupInfo &b : all) {
            if (b.kind == kind && inspect(b.path, nullptr))
                return b;
        }
    }
    return std::nullopt;
}

void Backup::removeOld(BackupInfo::Kind kind) const
{
    int kept = 0;
    const QList<BackupInfo> all = list();
    for (const BackupInfo &b : all) {
        if (b.kind == kind && ++kept > MaxAutomatic)
            QFile::remove(b.path);
    }
}

std::optional<BackupSummary> Backup::inspect(const QString &path, QString *errorMessage)
{
    const QTemporaryDir temp;
    const QString copy = prepareCopy(path, temp, errorMessage);
    if (copy.isEmpty())
        return std::nullopt;
    FileConnection file(copy);
    BackupSummary summary;
    summary.editions = intValue(file.db(), QStringLiteral("SELECT COUNT(*) FROM e_editions"));
    summary.students = intValue(file.db(), QStringLiteral("SELECT COUNT(*) FROM students"));
    summary.readingSessions = intValue(file.db(), QStringLiteral("SELECT COUNT(*) FROM reading_sessions"));
    return summary;
}

bool Backup::isHealthy(const QString &databasePath, QString *errorMessage)
{
    FileConnection file(databasePath);
    return checkIntegrity(file.db(), errorMessage);
}

std::optional<RestoreResult> Backup::restore(const QString &path, QString *errorMessage, const Progress &progress,
                                             const QDateTime &now) const
{
    return restoreData(path, /*keepCurrent=*/true, errorMessage, progress, now);
}

std::optional<RestoreResult> Backup::restoreData(const QString &path, bool keepCurrent, QString *errorMessage,
                                                 const Progress &progress, const QDateTime &now) const
{
    const QSqlDatabase db = QSqlDatabase::database();
    if (QFileInfo(path) == QFileInfo(db.databaseName())) {
        setError(errorMessage, QStringLiteral("Това е самата база на програмата, а не неин архив."));
        return std::nullopt;
    }

    // 1) Проверено и обновено копие на архива.
    const QTemporaryDir temp;
    const QString copy = prepareCopy(path, temp, errorMessage);
    if (copy.isEmpty())
        return std::nullopt;

    // 2) Архив на сегашните данни - възстановяването може да се върне назад.
    RestoreResult result;
    if (keepCurrent) {
        if (!makeFolder(m_folder, errorMessage))
            return std::nullopt;
        result.safetyBackupPath = freePath(m_folder, prefixOf(BackupInfo::BeforeRestore), now);
        const QString part = result.safetyBackupPath + QStringLiteral(".part");
        if (!copyDatabase(db, part, errorMessage) || !finish(part, result.safetyBackupPath, errorMessage))
            return std::nullopt;
        removeOld(BackupInfo::BeforeRestore);
    }

    // 3) Файловете на книгите - преди базата. Ако нещо прекъсне тук, остава
    //    само някой излишен файл, а не книга в каталога без файл.
    std::optional<QList<StoredFile>> files;
    {
        FileConnection file(copy);
        files = filesOf(file.db(), errorMessage);
    }
    const FileStore from(QFileInfo(path).dir().filePath(kFilesFolder));
    if (!files
        || !copyFiles(*files, from, FileStore(m_filesRoot), progress, &result.filesCopied, &result.filesMissing,
                      errorMessage))
        return std::nullopt;

    // 4) Данните. Не подменяме файла library.db: ако сървърът работи, той го
    //    държи отворен и Windows не би позволил. Вместо това сменяме
    //    съдържанието на таблиците в ЕДНА транзакция - сървърът вижда или
    //    всичко старо, или всичко ново.
    //
    //    Външните ключове се изключват за малко, защото иначе триенето на
    //    категория с книги се отказва веднага (ON DELETE RESTRICT). PRAGMA-та
    //    не действа вътре в транзакция, затова е преди BEGIN.
    if (!run(db, QStringLiteral("PRAGMA foreign_keys = OFF"), errorMessage))
        return std::nullopt;
    bool ok = run(db, QStringLiteral("ATTACH DATABASE ? AS restored"), errorMessage, copy);
    if (ok) {
        // IMMEDIATE: взима правото за запис веднага, а не чак при първия DELETE.
        ok = run(db, QStringLiteral("BEGIN IMMEDIATE"), errorMessage);
        if (ok) {
            ok = replaceTables(db, errorMessage) && run(db, QStringLiteral("COMMIT"), errorMessage);
            if (!ok)
                run(db, QStringLiteral("ROLLBACK"), nullptr);
        }
        run(db, QStringLiteral("DETACH DATABASE restored"), nullptr);
    }
    run(db, QStringLiteral("PRAGMA foreign_keys = ON"), nullptr);
    if (!ok)
        return std::nullopt;
    return result;
}

std::optional<RestoreResult> Backup::recover(const QString &databasePath, const QString &backupPath,
                                             QString *errorMessage, const QDateTime &now) const
{
    Database::close();
    // Помощните файлове на SQLite вървят с базата: останал стар дневник би
    // бил приложен върху новата база и би я повредил.
    const QStringList suffixes{QString(), QStringLiteral("-journal"), QStringLiteral("-wal"), QStringLiteral("-shm")};
    auto moveAll = [&suffixes](const QString &from, const QString &to) {
        for (const QString &suffix : suffixes) {
            if (QFileInfo::exists(from + suffix))
                QFile::rename(from + suffix, to + suffix);
        }
    };

    const QFileInfo file(databasePath);
    const QString damaged = freePath(file.absolutePath(), file.completeBaseName() + QStringLiteral("-damaged-"), now);
    // Първо самата база: ако сървърът я държи, не местим нищо.
    if (!QFile::rename(databasePath, damaged)) {
        setError(errorMessage, QStringLiteral("Повредената база не може да бъде преместена. Ако сървърът работи, "
                                              "спрете го и опитайте отново."));
        return std::nullopt;
    }
    moveAll(databasePath, damaged);

    std::optional<RestoreResult> result;
    if (Database::open(databasePath, errorMessage))
        result = restoreData(backupPath, /*keepCurrent=*/false, errorMessage, {}, now);
    if (!result) {
        // Връщаме всичко, както беше - иначе следващото стартиране би
        // отворило празна база, все едно няма проблем.
        Database::close();
        for (const QString &suffix : suffixes)
            QFile::remove(databasePath + suffix);
        moveAll(damaged, databasePath);
        return std::nullopt;
    }
    result->safetyBackupPath = damaged;
    return result;
}
