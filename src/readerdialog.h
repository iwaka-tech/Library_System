#pragma once

#include "reader.h"
#include "readerrepository.h"

#include <QDialog>

class QDateEdit;
class QLineEdit;

// Прозорец за регистрация на нов или редакция на съществуващ читател.
// Работи като MaterialDialog: записва при "Запази" и при грешка остава отворен.
class ReaderDialog : public QDialog
{
    Q_OBJECT

public:
    // reader.id == 0 -> нов читател (с предложен свободен номер).
    explicit ReaderDialog(const Reader &reader, QWidget *parent = nullptr);

public slots:
    void accept() override;

private:
    Reader readerFromFields() const;

    Reader m_reader;
    ReaderRepository m_repository;

    QLineEdit *m_readerNoEdit = nullptr;
    QLineEdit *m_firstNameEdit = nullptr;
    QLineEdit *m_lastNameEdit = nullptr;
    QLineEdit *m_phoneEdit = nullptr;
    QLineEdit *m_emailEdit = nullptr;
    QDateEdit *m_registeredOnEdit = nullptr;
};
