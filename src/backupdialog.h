#pragma once

#include "backup.h"

#include <QDialog>

class QCheckBox;
class QPushButton;
class QTableWidget;

// Прозорец "Архив": ръчен архив в избрана папка, списък с автоматичните
// архиви и възстановяване. Самата работа е в класа Backup.
class BackupDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BackupDialog(Backup backup, QWidget *parent = nullptr);

signals:
    // Данните в базата са сменени - отвореният таб трябва да се презареди.
    void restored();

private:
    void refresh();
    void createManual();
    void chooseFileToRestore();
    void restoreFrom(const QString &path);
    QString selectedPath() const;

    Backup m_backup;
    QCheckBox *m_includeFiles = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_restoreSelected = nullptr;
};

namespace BackupUi {
// При стартиране с повредена база: предлага последния здрав архив или
// избор на друг (напр. от флашка).
// true = данните са възстановени и базата е отворена.
bool offerRecovery(const Backup &backup, const QString &databasePath, const QString &problem);
} // namespace BackupUi
