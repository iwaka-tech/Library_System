#include "backupdialog.h"

#include "tutorialdialog.h"

#include <QCheckBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

namespace {

const QString kDateTime = QStringLiteral("dd.MM.yyyy HH:mm");
const QString kLastFolder = QStringLiteral("backup/last_folder");

// Същият settings.ini, в който са и другите настройки на програмата.
QString settingsPath()
{
    return QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)).filePath(QStringLiteral("settings.ini"));
}

QString lastFolder()
{
    return QSettings(settingsPath(), QSettings::IniFormat).value(kLastFolder).toString();
}

// "1 книга", "3 книги"
QString counted(int n, const QString &one, const QString &many)
{
    return QStringLiteral("%1 %2").arg(n).arg(n == 1 ? one : many);
}

QString books(int n)
{
    return counted(n, QStringLiteral("книга"), QStringLiteral("книги"));
}

QString describe(const BackupSummary &s)
{
    return QStringLiteral("%1, %2 и %3")
        .arg(books(s.editions), counted(s.students, QStringLiteral("студент"), QStringLiteral("студенти")),
             counted(s.readingSessions, QStringLiteral("четене"), QStringLiteral("четения")));
}

// Прозорец с напредъка. Показва се чак ако копирането трае над половин
// секунда. Модален е: докато се копира, данните не бива да се променят.
class ProgressWindow
{
public:
    ProgressWindow(const QString &text, QWidget *parent)
        : m_dialog(text, QStringLiteral("Откажи"), 0, 100, parent)
    {
        m_dialog.setWindowTitle(QStringLiteral("Архив"));
        m_dialog.setWindowModality(Qt::WindowModal);
        m_dialog.setMinimumDuration(500);
    }
    Backup::Progress callback()
    {
        return [this](int done, int total) {
            m_dialog.setMaximum(qMax(1, total));
            m_dialog.setValue(total > 0 ? done : 1); // обработва и натискането на "Откажи"
            return !m_dialog.wasCanceled();
        };
    }

private:
    QProgressDialog m_dialog;
};

} // namespace

BackupDialog::BackupDialog(Backup backup, QWidget *parent)
    : QDialog(parent)
    , m_backup(std::move(backup))
{
    setWindowTitle(QStringLiteral("Архив"));
    resize(680, 560);

    // --- Ръчен архив
    auto *manualBox = new QGroupBox(QStringLiteral("Направи архив сега"));
    auto *manualText = new QLabel(QStringLiteral(
        "Изберете папка на <b>друг диск или USB флашка</b> - ако компютърът се повреди, "
        "само такъв архив остава."));
    manualText->setWordWrap(true);
    m_includeFiles = new QCheckBox(QStringLiteral("Включи и файловете на книгите (копират се само новите)"));
    m_includeFiles->setChecked(true);
    auto *create = new QPushButton(QStringLiteral("Архивирай в папка…"));
    auto *manualRow = new QHBoxLayout;
    manualRow->addWidget(m_includeFiles, 1);
    manualRow->addWidget(create);
    auto *manualLayout = new QVBoxLayout(manualBox);
    manualLayout->addWidget(manualText);
    manualLayout->addLayout(manualRow);

    // --- Автоматични архиви и възстановяване
    auto *autoBox = new QGroupBox(QStringLiteral("Възстановяване"));
    auto *autoText = new QLabel(QStringLiteral(
        "При всяко стартиране програмата сама прави архив на данните, ако нещо е променено, и пази "
        "последните %1. Файловете на книгите не влизат в тези архиви.").arg(Backup::MaxAutomatic));
    autoText->setWordWrap(true);
    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels({QStringLiteral("Направен на"), QStringLiteral("Вид"), QStringLiteral("Размер")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_restoreSelected = new QPushButton(QStringLiteral("Възстанови избрания…"));
    auto *fromFile = new QPushButton(QStringLiteral("Възстанови от файл…"));
    auto *openFolder = new QPushButton(QStringLiteral("Отвори папката"));
    auto *autoRow = new QHBoxLayout;
    autoRow->addWidget(m_restoreSelected);
    autoRow->addWidget(fromFile);
    autoRow->addStretch();
    autoRow->addWidget(openFolder);
    auto *autoLayout = new QVBoxLayout(autoBox);
    autoLayout->addWidget(autoText);
    autoLayout->addWidget(m_table, 1);
    autoLayout->addLayout(autoRow);

    auto *close = new QPushButton(QStringLiteral("Затвори"));
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(TutorialUi::showMeButton(QStringLiteral("backup")));
    bottom->addStretch();
    bottom->addWidget(close);
    // Enter да не задейства случайно възстановяване.
    for (QPushButton *b : {create, m_restoreSelected, fromFile, openFolder, close})
        b->setAutoDefault(false);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(manualBox);
    layout->addWidget(autoBox, 1);
    layout->addLayout(bottom);

    connect(create, &QPushButton::clicked, this, &BackupDialog::createManual);
    connect(m_restoreSelected, &QPushButton::clicked, this, [this] { restoreFrom(selectedPath()); });
    connect(fromFile, &QPushButton::clicked, this, &BackupDialog::chooseFileToRestore);
    connect(openFolder, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_backup.folder());
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_backup.folder()));
    });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_table, &QTableWidget::itemSelectionChanged, this,
            [this] { m_restoreSelected->setEnabled(!selectedPath().isEmpty()); });
    refresh();
}

void BackupDialog::refresh()
{
    const QList<BackupInfo> backups = m_backup.list();
    m_table->setRowCount(int(backups.size()));
    for (int row = 0; row < backups.size(); ++row) {
        const BackupInfo &b = backups.at(row);
        auto *date = new QTableWidgetItem(b.createdAt.toString(kDateTime));
        date->setData(Qt::UserRole, b.path);
        m_table->setItem(row, 0, date);
        m_table->setItem(row, 1, new QTableWidgetItem(b.kind == BackupInfo::Automatic
                                                          ? QStringLiteral("автоматичен")
                                                          : QStringLiteral("преди възстановяване")));
        m_table->setItem(row, 2, new QTableWidgetItem(QStringLiteral("%1 KB").arg(qMax<qint64>(1, b.size / 1024))));
    }
    m_table->resizeColumnToContents(0);
    m_table->clearSelection();
    m_restoreSelected->setEnabled(false);
}

QString BackupDialog::selectedPath() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    return items.isEmpty() ? QString() : m_table->item(items.first()->row(), 0)->data(Qt::UserRole).toString();
}

void BackupDialog::createManual()
{
    const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Къде да се запази архивът"),
                                                             lastFolder());
    if (folder.isEmpty())
        return;
    QString error;
    std::optional<ManualBackup> result;
    {
        ProgressWindow progress(QStringLiteral("Копиране на файловете на книгите…"), this);
        result = m_backup.createManual(folder, m_includeFiles->isChecked(), &error, progress.callback());
    }
    if (!result) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    QSettings(settingsPath(), QSettings::IniFormat).setValue(kLastFolder, folder);
    QString text = QStringLiteral("Архивът е готов:\n%1").arg(QDir::toNativeSeparators(result->path));
    if (m_includeFiles->isChecked())
        text += QStringLiteral("\n\nНови файлове на книги: %1.").arg(result->filesCopied);
    if (result->filesMissing > 0)
        text += QStringLiteral("\n\nВнимание: файлът на %1 липсва или е повреден и не влезе в архива.")
                    .arg(books(result->filesMissing));
    QMessageBox::information(this, windowTitle(), text);
}

void BackupDialog::chooseFileToRestore()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Изберете архив"), lastFolder(),
                                                      QStringLiteral("Архив (*.db)"));
    if (!path.isEmpty())
        restoreFrom(path);
}

void BackupDialog::restoreFrom(const QString &path)
{
    if (path.isEmpty())
        return;
    QString error;
    const std::optional<BackupSummary> summary = Backup::inspect(path, &error);
    if (!summary) {
        QMessageBox::warning(this, windowTitle(), error);
        return;
    }
    // Показваме какво има вътре: "0 книги" веднага издава грешен архив.
    QMessageBox question(QMessageBox::Warning, windowTitle(),
                         QStringLiteral("В архива има %1.\n\n"
                                        "Всички сегашни данни ще бъдат заменени с тези от архива. "
                                        "Преди това програмата ще запази сегашните в списъка като "
                                        "„преди възстановяване“, за да може да се върнете към тях.\n\n"
                                        "Студентите ще трябва да влязат отново.").arg(describe(*summary)),
                         QMessageBox::NoButton, this);
    QPushButton *yes = question.addButton(QStringLiteral("Възстанови"), QMessageBox::AcceptRole);
    QPushButton *no = question.addButton(QStringLiteral("Откажи"), QMessageBox::RejectRole);
    question.setDefaultButton(no);
    question.exec();
    if (question.clickedButton() != yes)
        return;

    std::optional<RestoreResult> result;
    {
        ProgressWindow progress(QStringLiteral("Връщане на файловете на книгите…"), this);
        result = m_backup.restore(path, &error, progress.callback());
    }
    refresh();
    if (!result) {
        QMessageBox::warning(this, windowTitle(),
                             QStringLiteral("Възстановяването не успя. Данните не са променени.\n\n%1").arg(error));
        return;
    }
    emit restored();
    QString text = QStringLiteral("Данните са възстановени.");
    if (result->filesCopied > 0)
        text += QStringLiteral("\n\nВърнати файлове на книги: %1.").arg(result->filesCopied);
    if (result->filesMissing > 0)
        text += QStringLiteral("\n\nВнимание: липсва файлът на %1. Ако имате архив с файловете на "
                               "книгите, възстановете от него.").arg(books(result->filesMissing));
    QMessageBox::information(this, windowTitle(), text);
}

// --- BackupUi ---------------------------------------------------------------

bool BackupUi::offerRecovery(const Backup &backup, const QString &databasePath, const QString &problem)
{
    const QString title = QStringLiteral("Проблем с базата данни");
    std::optional<BackupInfo> best = backup.bestForRecovery();
    QString path = best ? best->path : QString();
    // Повтаря се, докато библиотекарят избере здрав архив или се откаже.
    for (;;) {
        QString error;
        const std::optional<BackupSummary> summary = path.isEmpty() ? std::nullopt : Backup::inspect(path, &error);
        QString text = problem + QStringLiteral("\n\n");
        if (summary) {
            const QString name = best && best->path == path
                                     ? QStringLiteral("Последният здрав архив е от %1").arg(best->createdAt.toString(kDateTime))
                                     : QStringLiteral("Избраният архив е %1").arg(QDir::toNativeSeparators(path));
            text += QStringLiteral("%1 (%2). Да се възстановят ли данните от него?\n\n"
                                   "Сегашният файл няма да бъде изтрит.").arg(name, describe(*summary));
        } else if (path.isEmpty()) {
            text += QStringLiteral("Няма автоматичен архив, от който да се възстанови. Ако имате ръчен архив "
                                   "(напр. на флашка), изберете него.");
        } else {
            text += QStringLiteral("Избраният файл не става за възстановяване:\n%1").arg(error);
        }

        QMessageBox question(QMessageBox::Critical, title, text);
        QPushButton *yes = summary ? question.addButton(QStringLiteral("Възстанови"), QMessageBox::AcceptRole) : nullptr;
        QPushButton *other = question.addButton(QStringLiteral("Избери друг архив…"), QMessageBox::ActionRole);
        QPushButton *no = question.addButton(QStringLiteral("Не сега"), QMessageBox::RejectRole);
        question.setDefaultButton(no);
        question.exec();
        if (question.clickedButton() == other) {
            const QString chosen = QFileDialog::getOpenFileName(nullptr, QStringLiteral("Изберете архив"),
                                                                backup.folder(), QStringLiteral("Архив (*.db)"));
            if (!chosen.isEmpty())
                path = chosen;
            continue;
        }
        if (!yes || question.clickedButton() != yes)
            return false;

        const std::optional<RestoreResult> result = backup.recover(databasePath, path, &error);
        if (!result) {
            QMessageBox::critical(nullptr, title, error);
            return false;
        }
        text = QStringLiteral("Данните са възстановени.\n\nСтарият файл е запазен тук:\n%1")
                   .arg(QDir::toNativeSeparators(result->safetyBackupPath));
        if (result->filesMissing > 0)
            text += QStringLiteral("\n\nВнимание: липсва файлът на %1.").arg(books(result->filesMissing));
        QMessageBox::information(nullptr, title, text);
        return true;
    }
}
