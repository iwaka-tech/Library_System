#pragma once

#include "loanservice.h"

#include <QWidget>

class QComboBox;
class QCompleter;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

// Табът "Заемания" - работното място на гишето.
//
// Горе: бързо заемане и връщане по номер (ФИ-15). Номерът може да се
// напише, да се избере от подсказките или да се сканира - баркод
// скенерът "пише" номера и натиска Enter като клавиатура.
// Резултатът се показва в цветен ред, без прозорци за потвърждение,
// за да може следващата книга да се обслужи веднага.
//
// Долу: списък на заеманията с филтър, връщане с избрана дата и подновяване.
class LoansTab : public QWidget
{
    Q_OBJECT

public:
    explicit LoansTab(QWidget *parent = nullptr);

public slots:
    void refresh();

private slots:
    void updateReaderInfo();
    void quickLend();
    void quickReturn();
    void returnSelectedWithDate();
    void renewSelected();
    void refreshTable();
    void updateButtons();

private:
    enum class MessageKind { Success, Warning, Error };
    void showMessage(const QString &text, MessageKind kind);
    void refreshCompleters();
    int selectedLoanId() const;

    LoanService m_service;

    // Бързо заемане / връщане
    QLineEdit *m_readerEdit = nullptr;
    QLabel *m_readerInfo = nullptr;
    QLineEdit *m_lendMaterialEdit = nullptr;
    QLineEdit *m_returnMaterialEdit = nullptr;
    QCompleter *m_readerCompleter = nullptr;
    QCompleter *m_availableCompleter = nullptr;
    QCompleter *m_borrowedCompleter = nullptr;
    QLabel *m_messageLabel = nullptr;

    // Списък
    QLineEdit *m_searchEdit = nullptr;
    QComboBox *m_statusFilter = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_returnButton = nullptr;
    QPushButton *m_renewButton = nullptr;
};
