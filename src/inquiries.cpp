#include "inquiries.h"

#include "secretkey.h"
#include "sqlutil.h"
#include "studentrepository.h"

#include <QHash>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace {

bool fail(QString *errorMessage, const QString &text)
{
    SqlUtil::setError(errorMessage, text);
    return false;
}

bool failSql(QString *errorMessage, const QSqlQuery &q)
{
    return fail(errorMessage, QStringLiteral("Въпросът не може да бъде записан: %1").arg(q.lastError().text()));
}

bool validateText(const QString &text, QString *errorMessage)
{
    if (text.trimmed().isEmpty())
        return fail(errorMessage, QStringLiteral("Напишете нещо."));
    if (text.trimmed().size() > InquiryRepository::MaxTextLength)
        return fail(errorMessage, QStringLiteral("Текстът е до %1 знака.").arg(InquiryRepository::MaxTextLength));
    return true;
}

// Част от WHERE + стойностите за въпросителните в нея. Текстът на условието
// идва само от този файл, а всичко от потребителя - през bindValue.
struct Condition
{
    QString sql;
    QVariantList values;
};

Condition ownedBy(const InquiryOwner &owner)
{
    // По една въпросителна за всеки ключ: IN (?, ?, ?). Празен списък в
    // SQLite е позволен и не съвпада с нищо.
    QStringList marks;
    QVariantList values{owner.email.trimmed().toLower()};
    for (const QString &key : owner.keys) {
        marks << QStringLiteral("?");
        values << SecretKey::hash(key);
    }
    return {QStringLiteral("(i.student_email = ? OR i.key_hash IN (%1))").arg(marks.join(QStringLiteral(", "))), values};
}

Condition both(int id, const Condition &other)
{
    return {QStringLiteral("i.id = ? AND ") + other.sql, QVariantList{id} + other.values};
}

void bindAll(QSqlQuery &q, const QVariantList &values)
{
    for (const QVariant &v : values)
        q.addBindValue(v);
}

// Факултетът не е отделна колона, а поле от профила, което библиотекарят
// може да преименува или махне. 0 = няма такова поле.
int facultyFieldId()
{
    for (const StudentField &f : StudentRepository().fields())
        if (f.kind == FieldKind::Choice && f.label.startsWith(QStringLiteral("Факултет"), Qt::CaseInsensitive))
            return f.id;
    return 0;
}

std::optional<QList<Inquiry>> load(const Condition &condition, QString *errorMessage)
{
    QList<Inquiry> list;
    QHash<int, qsizetype> index; // номер на въпрос -> мястото му в списъка
    QSqlQuery q;
    // LEFT JOIN: анонимният въпрос няма студент, но пак трябва да се покаже.
    q.prepare(QStringLiteral("SELECT i.id, i.about, s.email, s.name, v.value,"
                             " EXISTS (SELECT 1 FROM inquiry_messages m WHERE m.inquiry_id = i.id"
                             "         AND m.author = 'student' AND m.id > i.answered_to),"
                             " EXISTS (SELECT 1 FROM inquiry_messages m WHERE m.inquiry_id = i.id"
                             "         AND m.author = 'library' AND m.id > i.seen_to)"
                             " FROM inquiries i"
                             " LEFT JOIN students s ON s.email = i.student_email"
                             " LEFT JOIN student_values v ON v.student_email = i.student_email AND v.field_id = ?"
                             " WHERE %1 ORDER BY i.id").arg(condition.sql));
    q.addBindValue(facultyFieldId());
    bindAll(q, condition.values);
    if (!q.exec()) {
        fail(errorMessage, QStringLiteral("Въпросите не могат да бъдат прочетени: %1").arg(q.lastError().text()));
        return std::nullopt;
    }
    while (q.next()) {
        Inquiry i;
        i.id = q.value(0).toInt();
        i.about = q.value(1).toString();
        i.anonymous = q.value(2).isNull();
        if (!i.anonymous)
            i.student = {q.value(3).toString().isEmpty() ? q.value(2).toString() : q.value(3).toString(),
                         q.value(4).toString()};
        i.waiting = q.value(5).toBool();
        i.unread = q.value(6).toBool();
        index.insert(i.id, list.size());
        list.append(i);
    }

    // Всички съобщения с една заявка, а не по една за всеки въпрос.
    q.prepare(QStringLiteral("SELECT m.inquiry_id, m.id, m.author, m.body, m.sent_on"
                             " FROM inquiry_messages m JOIN inquiries i ON i.id = m.inquiry_id"
                             " WHERE %1 ORDER BY m.id").arg(condition.sql));
    bindAll(q, condition.values);
    if (!q.exec()) {
        fail(errorMessage, QStringLiteral("Въпросите не могат да бъдат прочетени: %1").arg(q.lastError().text()));
        return std::nullopt;
    }
    while (q.next()) {
        const auto it = index.constFind(q.value(0).toInt());
        if (it != index.constEnd())
            list[*it].messages.append({q.value(1).toInt(), q.value(2).toString() == QLatin1String("library"),
                                       q.value(3).toString(), SqlUtil::dateFromSql(q.value(4))});
    }
    return list;
}

// Няколко заявки, които се записват заедно или изобщо не се записват.
template <typename Work>
bool inTransaction(QString *errorMessage, Work work)
{
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction())
        return fail(errorMessage, QStringLiteral("Въпросът не може да бъде записан: %1").arg(db.lastError().text()));
    if (!work()) {
        db.rollback();
        return false;
    }
    if (!db.commit()) {
        const QString error = db.lastError().text();
        db.rollback();
        return fail(errorMessage, QStringLiteral("Въпросът не може да бъде записан: %1").arg(error));
    }
    return true;
}

// Добавя съобщение към въпрос, който отговаря на условието. Проверката и
// записът са в една заявка - между тях никой не може да изтрие въпроса.
// false и празна грешка = няма такъв.
bool addMessage(const Condition &condition, const char *author, const QString &text, QString *errorMessage)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO inquiry_messages (inquiry_id, author, body)"
                             " SELECT i.id, ?, ? FROM inquiries i WHERE %1").arg(condition.sql));
    q.addBindValue(QString::fromLatin1(author));
    q.addBindValue(text.trimmed());
    bindAll(q, condition.values);
    if (!q.exec())
        return failSql(errorMessage, q);
    return q.numRowsAffected() == 1 || fail(errorMessage, QString());
}

// Премества отметката докъде е стигнал студентът (seen_to) или библиотеката
// (answered_to). MAX: закъсняла заявка не може да я върне назад.
bool advance(const char *column, const Condition &condition, int messageId, QString *errorMessage)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE inquiries AS i SET %1 = MAX(%1, ?) WHERE %2")
                  .arg(QString::fromLatin1(column), condition.sql));
    q.addBindValue(messageId);
    bindAll(q, condition.values);
    if (!q.exec())
        return failSql(errorMessage, q);
    return q.numRowsAffected() == 1 || fail(errorMessage, QString());
}

bool removeWhere(const Condition &condition, QString *errorMessage)
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM inquiries AS i WHERE ") + condition.sql); // съобщенията - CASCADE
    bindAll(q, condition.values);
    if (!q.exec())
        return fail(errorMessage, QStringLiteral("Въпросът не е изтрит: %1").arg(q.lastError().text()));
    return q.numRowsAffected() == 1 || fail(errorMessage, QString());
}

// Общото за двата вида въпроси: точно едно от email и keyHash е празно.
int insertInquiry(const QString &email, const QString &keyHash, const QString &about, const QString &text,
                  QString *errorMessage)
{
    if (!validateText(text, errorMessage))
        return 0;
    const QString subject = about.simplified(); // на един ред - показва се в таблица
    if (subject.size() > InquiryRepository::MaxAboutLength) {
        fail(errorMessage, QStringLiteral("„Относно“ е до %1 знака.").arg(InquiryRepository::MaxAboutLength));
        return 0;
    }
    int id = 0;
    const bool ok = inTransaction(errorMessage, [&] {
        QSqlQuery q;
        q.prepare(QStringLiteral("INSERT INTO inquiries (student_email, key_hash, about) VALUES (?, ?, ?)"));
        q.addBindValue(SqlUtil::nullIfEmpty(email.toLower()));
        q.addBindValue(SqlUtil::nullIfEmpty(keyHash));
        q.addBindValue(SqlUtil::nullIfEmpty(subject));
        if (!q.exec())
            return failSql(errorMessage, q);
        id = q.lastInsertId().toInt();
        return addMessage({QStringLiteral("i.id = ?"), {id}}, "student", text, errorMessage);
    });
    return ok ? id : 0;
}

const QString kGone = QStringLiteral("Въпросът вече е изтрит.");

} // namespace

StudentIdentity InquiryRepository::identity(const QString &email) const
{
    const auto student = StudentRepository().student(email.trimmed().toLower());
    if (!student)
        return {};
    return {student->name.isEmpty() ? student->email : student->name, student->values.value(facultyFieldId())};
}

int InquiryRepository::ask(const QString &email, const QString &about, const QString &text, QString *errorMessage) const
{
    if (email.trimmed().isEmpty()) {
        fail(errorMessage, QStringLiteral("Липсва студентът, който пита."));
        return 0;
    }
    return insertInquiry(email, {}, about, text, errorMessage);
}

int InquiryRepository::askAnonymously(const QString &about, const QString &text, QString *key, QString *errorMessage) const
{
    *key = SecretKey::create();
    const int id = insertInquiry({}, SecretKey::hash(*key), about, text, errorMessage);
    if (id == 0)
        key->clear();
    return id;
}

std::optional<QList<Inquiry>> InquiryRepository::own(const InquiryOwner &owner, QString *errorMessage) const
{
    return load(ownedBy(owner), errorMessage);
}

QStringList InquiryRepository::liveKeys(const QStringList &keys) const
{
    QStringList live;
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT 1 FROM inquiries WHERE key_hash = ?"));
    for (const QString &key : keys) {
        q.addBindValue(SecretKey::hash(key));
        if (q.exec() && q.next())
            live << key;
        q.finish();
    }
    return live;
}

bool InquiryRepository::write(const InquiryOwner &owner, int id, const QString &text, QString *errorMessage) const
{
    return validateText(text, errorMessage) && addMessage(both(id, ownedBy(owner)), "student", text, errorMessage);
}

bool InquiryRepository::markSeen(const InquiryOwner &owner, int id, int messageId, QString *errorMessage) const
{
    return advance("seen_to", both(id, ownedBy(owner)), messageId, errorMessage);
}

bool InquiryRepository::removeOwn(const InquiryOwner &owner, int id, QString *errorMessage) const
{
    return removeWhere(both(id, ownedBy(owner)), errorMessage);
}

std::optional<QList<Inquiry>> InquiryRepository::all(QString *errorMessage) const
{
    return load({QStringLiteral("1"), {}}, errorMessage);
}

int InquiryRepository::waitingCount() const
{
    QSqlQuery q(QStringLiteral("SELECT COUNT(*) FROM inquiries i WHERE EXISTS (SELECT 1 FROM inquiry_messages m"
                               " WHERE m.inquiry_id = i.id AND m.author = 'student' AND m.id > i.answered_to)"));
    return q.next() ? q.value(0).toInt() : 0;
}

bool InquiryRepository::reply(int id, const QString &text, int messageId, QString *errorMessage) const
{
    if (!validateText(text, errorMessage))
        return false;
    const Condition one{QStringLiteral("i.id = ?"), {id}};
    QString error;
    const bool ok = inTransaction(&error, [&] {
        return addMessage(one, "library", text, &error) && advance("answered_to", one, messageId, &error);
    });
    // Студентът може да изтрие въпроса си, докато библиотекарят пише.
    return ok || fail(errorMessage, error.isEmpty() ? kGone : error);
}

bool InquiryRepository::closeWithoutReply(int id, int messageId, QString *errorMessage) const
{
    QString error;
    return advance("answered_to", {QStringLiteral("i.id = ?"), {id}}, messageId, &error)
           || fail(errorMessage, error.isEmpty() ? kGone : error);
}

bool InquiryRepository::remove(int id, QString *errorMessage) const
{
    QString error;
    return removeWhere({QStringLiteral("i.id = ?"), {id}}, &error) || error.isEmpty() || fail(errorMessage, error);
}
