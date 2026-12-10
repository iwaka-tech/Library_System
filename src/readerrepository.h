#pragma once

#include "reader.h"

#include <QList>
#include <QString>

#include <optional>

struct ReaderFilter
{
    // Търси се в име, фамилия, читателски номер, телефон и имейл.
    QString text;
    // Анонимизираните читатели по подразбиране не се показват -
    // с тях вече няма какво да се прави, освен статистика.
    bool includeAnonymized = false;
};

// Ред от резултата при търсене: читателят + броя на заеманията му.
struct ReaderListItem
{
    Reader reader;
    int activeLoans = 0;  // невърнати материали
    int overdueLoans = 0; // от тях - с изтекъл срок
};

// Слой за достъп до данните за таблицата readers.
class ReaderRepository
{
public:
    // Проверка на данните преди запис (БП-7): задължителни полета,
    // формат на имейл и телефон, дата на регистрация.
    static bool validate(const Reader &reader, QString *errorMessage);

    QList<ReaderListItem> search(const ReaderFilter &filter, QString *errorMessage = nullptr) const;
    std::optional<Reader> findById(int id) const;
    std::optional<Reader> findByReaderNo(const QString &readerNo) const;

    // Предлага следващ свободен читателски номер: R-00001, R-00002, ...
    QString suggestReaderNo() const;

    bool insert(Reader &reader, QString *errorMessage) const;
    bool update(const Reader &reader, QString *errorMessage) const;

    // Изтриване - само за читател без нито едно заемане (БП-5).
    bool remove(int id, QString *errorMessage) const;

    // Анонимизиране (ФИ-13, БП-13): заменя личните данни, пази заеманията.
    // Не е позволено, ако читателят има невърнати материали. Необратимо.
    bool anonymize(int id, QString *errorMessage) const;

    int activeLoanCount(int readerId) const;

private:
    bool readerNoTaken(const QString &readerNo, int exceptId) const;
};
