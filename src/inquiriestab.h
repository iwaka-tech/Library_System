#pragma once

#include "inquiries.h"

#include <QHash>
#include <QWidget>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;
class QTextBrowser;

// Табът "Запитвания" (библиотекар): въпросите от „Питай библиотеката“.
// Списък с въпросите, а под него разговорът с избрания студент и отговорът.
class InquiriesTab : public QWidget
{
    Q_OBJECT

public:
    // Създава се празен: данните идват с refresh(), след като някой вече
    // слуша сигнала waitingChanged.
    explicit InquiriesTab(QWidget *parent = nullptr);

public slots:
    void refresh();
    // Вика се от таймер, защото въпросите идват през сървъра, а не от тази програма.
    void checkForNew();

signals:
    // Колко въпроса чакат отговор - показва се в името на таба.
    void waitingChanged(int count);

private:
    const Inquiry *selected() const; // nullptr, ако няма избран
    void showSelected();
    void updateButtons();
    void reply();
    void closeWithoutReply();
    void removeSelected();

    InquiryRepository m_repository;
    QList<Inquiry> m_inquiries;   // каквото е в таблицата, ред по ред
    int m_id = 0;                 // въпросът, чийто разговор е на екрана...
    int m_lastMessageId = 0;      // ...и последното съобщение в него
    QHash<int, QString> m_drafts; // започнатите отговори на другите въпроси
    QComboBox *m_filter = nullptr;
    QTableWidget *m_table = nullptr;
    QTextBrowser *m_conversation = nullptr;
    QPlainTextEdit *m_text = nullptr;
    QLabel *m_info = nullptr;
    QPushButton *m_remove = nullptr;
    QPushButton *m_noReply = nullptr;
    QPushButton *m_reply = nullptr;
};
