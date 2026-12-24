#pragma once

// „Питай библиотеката“ - въпросите на студентите и отговорите им
// (таблици inquiries и inquiry_messages).
//
// Всеки въпрос е малък разговор: студентът пита в уеб приложението,
// библиотекарят отговаря от таб „Запитвания“, а студентът вижда отговора от
// името на библиотеката.
//
// С име или анонимно - избира студентът, за всеки въпрос поотделно. За
// анонимния въпрос в базата няма НИЩО за студента: нито имейл, нито час.
// Вместо това браузърът му получава случаен ключ и с него чете отговора.

#include <QDate>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

struct InquiryMessage
{
    int id = 0;
    bool fromLibrary = false;
    QString text;
    QDate date;
};

// Какво вижда библиотекарят, когато студентът пита с името си.
struct StudentIdentity
{
    QString name;    // от Google акаунта; ако там няма име - имейлът
    QString faculty; // от профила; празно, ако библиотеката е махнала полето
};

struct Inquiry
{
    int id = 0;
    bool anonymous = false;
    StudentIdentity student;        // празно при анонимен въпрос
    QString about;                  // за коя книга или статия е; може да е празно
    bool waiting = false;           // чака отговор от библиотеката
    bool unread = false;            // има отговор, който студентът още не е видял
    QList<InquiryMessage> messages; // най-старото първо; поне едно

    int lastMessageId() const { return messages.isEmpty() ? 0 : messages.last().id; }
};

// Чии са въпросите: зададените с имейла + тези, чиито ключове са в браузъра.
struct InquiryOwner
{
    QString email;
    QStringList keys;
};

class InquiryRepository
{
public:
    static constexpr int MaxTextLength = 4000;
    static constexpr int MaxAboutLength = 300;

    // --- студентът ---

    // Как ще се подпише въпрос с име. Показва се, преди да е изпратен.
    StudentIdentity identity(const QString &email) const;

    // Нов въпрос с име. Връща номера му; 0 = грешка.
    int ask(const QString &email, const QString &about, const QString &text, QString *errorMessage) const;
    // Нов анонимен въпрос. Нарочно няма параметър за студента: каквото не е
    // подадено, не може и да се запише. *key получава ключа за отговора -
    // само сега, после никой не може да го възстанови.
    int askAnonymously(const QString &about, const QString &text, QString *key, QString *errorMessage) const;

    std::optional<QList<Inquiry>> own(const InquiryOwner &owner, QString *errorMessage) const;
    // Ключовете, чиито въпроси още съществуват.
    QStringList liveKeys(const QStringList &keys) const;

    // Следващите три връщат false с празна грешка, ако студентът няма такъв
    // въпрос: чуждият изглежда точно като несъществуващ.
    bool write(const InquiryOwner &owner, int id, const QString &text, QString *errorMessage) const;
    // messageId = последното съобщение, което студентът има на екрана.
    bool markSeen(const InquiryOwner &owner, int id, int messageId, QString *errorMessage) const;
    bool removeOwn(const InquiryOwner &owner, int id, QString *errorMessage) const;

    // --- библиотекарят ---

    std::optional<QList<Inquiry>> all(QString *errorMessage) const;
    int waitingCount() const;
    // messageId = последното съобщение, което библиотекарят има на екрана.
    // Ако студентът е писал още нещо, докато той отговаря, въпросът остава
    // чакащ - иначе новото би се загубило.
    bool reply(int id, const QString &text, int messageId, QString *errorMessage) const;
    // „Не е нужен отговор“ - напр. студентът е написал само „Благодаря!“.
    bool closeWithoutReply(int id, int messageId, QString *errorMessage) const;
    bool remove(int id, QString *errorMessage) const;
};
