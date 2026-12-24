#pragma once

// Архивиране и възстановяване на базата данни (ФИ-11, БП-14).
//
// Архивът е обикновен SQLite файл (.db) - цялостно копие на базата към
// даден момент. Има три вида:
//   auto-…            прави се сам при всяко стартиране; пазят се последните 7;
//   before-restore-…  прави се сам преди възстановяване, за да може човек
//                     да се върне, ако е избрал грешен архив; пак до 7;
//   library-…         ръчен архив в избрана от библиотекаря папка (по
//                     възможност на друг диск), по желание с файловете на
//                     книгите в подпапка files/.
//
// Файловете на книгите се пазят под името на своя SHA-256 отпечатък (вж.
// filestore.h) и никога не се променят. Затова ръчният архив копира само
// новите: вторият архив в същата папка е бърз и не заема място два пъти.

#include <QDateTime>
#include <QList>
#include <QString>

#include <functional>
#include <optional>

struct BackupInfo
{
    enum Kind { Automatic, BeforeRestore, Manual };

    QString path;
    Kind kind = Manual;
    QDateTime createdAt; // от името на файла
    qint64 size = 0;
};

// Какво има в един архив - показва се преди възстановяване.
struct BackupSummary
{
    int editions = 0;
    int students = 0;
    int readingSessions = 0;
};

struct ManualBackup
{
    QString path;
    int filesCopied = 0;  // нови файлове (вече копираните се прескачат)
    int filesMissing = 0; // книги, чийто файл липсва и в самата програма
};

struct RestoreResult
{
    int filesCopied = 0;       // върнати файлове на книги
    int filesMissing = 0;      // книги в архива, чийто файл не е намерен никъде
    QString safetyBackupPath;  // данните отпреди възстановяването (архив или повреденият файл)
};

class Backup
{
public:
    static constexpr int MaxAutomatic = 7; // БП-14

    // Показва докъде е стигнало копирането на файловете. Връща false = откажи.
    using Progress = std::function<bool(int done, int total)>;

    // Работи с базата от ВЕЧЕ ОТВОРЕНАТА връзка (Database::open).
    //   folder    - папката на автоматичните архиви;
    //   filesRoot - папката с файловете на книгите.
    Backup(QString folder, QString filesRoot);

    // %APPDATA%/LibrarySystem/backups
    static QString defaultFolder();

    QString folder() const { return m_folder; }

    // Автоматичен архив на файла databasePath. Извиква се ПРЕДИ
    // Database::open, за да има копие и отпреди обновяване на таблиците.
    //  - няма файл (първо стартиране) -> нищо за архивиране, успех;
    //  - нищо не е променено от последния архив -> не прави втори еднакъв;
    //  - базата е повредена -> грешка, а старите (здрави) архиви остават.
    bool createAutomatic(const QString &databasePath, QString *errorMessage,
                         const QDateTime &now = QDateTime::currentDateTime()) const;

    // Ръчен архив в избрана папка. nullopt = грешка или отказ.
    std::optional<ManualBackup> createManual(const QString &targetFolder, bool includeFiles, QString *errorMessage,
                                             const Progress &progress = {},
                                             const QDateTime &now = QDateTime::currentDateTime()) const;

    // Архивите в папката за автоматични архиви, най-новият е първи.
    QList<BackupInfo> list() const;

    // Кой архив да се предложи, когато базата е повредена: най-новият
    // автоматичен, който наистина може да се прочете. nullopt = няма такъв.
    std::optional<BackupInfo> bestForRecovery() const;

    // Проверява архива и брои какво има в него. nullopt = не става за
    // възстановяване (причината е в errorMessage). Самият архив не се променя.
    static std::optional<BackupSummary> inspect(const QString &path, QString *errorMessage);

    // Заменя данните в отворената база с тези от архива. Или всичко, или
    // нищо: при грешка данните остават, каквито са били.
    std::optional<RestoreResult> restore(const QString &path, QString *errorMessage, const Progress &progress = {},
                                         const QDateTime &now = QDateTime::currentDateTime()) const;

    // Здрава ли е базата в този файл (integrity_check на SQLite).
    static bool isHealthy(const QString &databasePath, QString *errorMessage);

    // Базата е повредена и не може да се отвори: мести я настрана
    // (library.db -> library-damaged-….db, НЕ я изтрива), създава нова на
    // нейно място и връща данните от архива. След успех новата база е
    // отворена. При грешка старият файл се връща на мястото си.
    std::optional<RestoreResult> recover(const QString &databasePath, const QString &backupPath, QString *errorMessage,
                                         const QDateTime &now = QDateTime::currentDateTime()) const;

private:
    std::optional<RestoreResult> restoreData(const QString &path, bool keepCurrent, QString *errorMessage,
                                             const Progress &progress, const QDateTime &now) const;
    // Оставя само последните MaxAutomatic архива от дадения вид.
    void removeOld(BackupInfo::Kind kind) const;

    QString m_folder;
    QString m_filesRoot;
};
