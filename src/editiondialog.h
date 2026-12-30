#pragma once

#include "edition.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QSpinBox;

// Прозорец за данните на електронно издание. Файлът вече е избран -
// тук се проверяват и допълват заглавие, автор, категория и т.н.
class EditionDialog : public QDialog
{
    Q_OBJECT

public:
    explicit EditionDialog(const Edition &edition, QWidget *parent = nullptr);
    Edition edition() const { return m_edition; }
    // Библиотекарят е отметнал резюмето от ИИ за изтриване.
    bool removeSummary() const;

private:
    void accept() override;

    Edition m_edition;
    QLineEdit *m_title = nullptr;
    QLineEdit *m_author = nullptr;
    QComboBox *m_category = nullptr;
    QSpinBox *m_year = nullptr;
    QLineEdit *m_isbn = nullptr;
    QLineEdit *m_publisher = nullptr;
    QLineEdit *m_language = nullptr;
    QPlainTextEdit *m_description = nullptr;
    QCheckBox *m_removeSummary = nullptr; // само ако книгата има резюме
};
