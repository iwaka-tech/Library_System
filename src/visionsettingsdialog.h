#pragma once

// Настройките на проверката с Google при сканиране: включена ли е, API
// ключът, месечният лимит и стъпките, с които се прави ключ.

#include "visionsettings.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class VisionClient;

class VisionSettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit VisionSettingsDialog(QWidget *parent = nullptr);

private:
    void testKey();
    void forgetKey();
    void save();
    QString typedOrSavedKey() const;
    void updateTexts();
    void showResult(const QString &text, bool good);

    VisionSettings m_settings; // както са записани
    VisionClient *m_test = nullptr;

    QCheckBox *m_enabled = nullptr;
    QLineEdit *m_key = nullptr;
    QPushButton *m_testButton = nullptr;
    QPushButton *m_forget = nullptr;
    QLabel *m_result = nullptr;
    QSpinBox *m_limit = nullptr;
    QLabel *m_usage = nullptr;
};
