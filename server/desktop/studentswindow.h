#pragma once

#include <QUrl>
#include <QWidget>

// Малкият прозорец на програмата „Студенти“. Самото приложение е в браузъра,
// а тук се вижда, че работи, и оттук се спира: сървърът живее, докато
// прозорецът е отворен.
class StudentsWindow : public QWidget
{
    Q_OBJECT

public:
    explicit StudentsWindow(QUrl address, bool trialLogin, QWidget *parent = nullptr);

    void openInBrowser();

private:
    const QUrl m_address;
};
