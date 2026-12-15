#include "studentrepository.h"

#include "sqlutil.h"

#include <QDate>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>

using SqlUtil::nullIfEmpty;
using SqlUtil::setError;

QStringList FieldKind::allCodes()
{
    return {Text, Number, Choice, Phone, Date};
}

QString FieldKind::displayName(const QString &code)
{
    if (code == Text) return QStringLiteral("Текст");
    if (code == Number) return QStringLiteral("Число");
    if (code == Choice) return QStringLiteral("Избор от списък");
    if (code == Phone) return QStringLiteral("Телефон");
    if (code == Date) return QStringLiteral("Дата");
    return code;
}

namespace {

StudentField fieldFromQuery(const QSqlQuery &q)
{
    StudentField f;
    f.id = q.value(0).toInt();
    f.label = q.value(1).toString();
    f.kind = q.value(2).toString();
    f.options = q.value(3).toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    f.required = q.value(4).toBool();
    f.position = q.value(5).toInt();
    return f;
}

// Изчиства списъка с избори: без празни редове и интервали в краищата.
QStringList cleanOptions(const QStringList &options)
{
    QStringList result;
    for (const QString &o : options)
        if (!o.simplified().isEmpty())
            result << o.simplified();
    return result;
}

} // namespace

// --- полета -----------------------------------------------------------------

bool StudentRepository::validateField(const StudentField &field, QString *errorMessage)
{
    if (field.label.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете име на полето."));
        return false;
    }
    if (field.label.size() > 100) {
        setError(errorMessage, QStringLiteral("Името на полето трябва да е до 100 знака."));
        return false;
    }
    if (!FieldKind::allCodes().contains(field.kind)) {
        setError(errorMessage, QStringLiteral("Непознат вид поле: %1").arg(field.kind));
        return false;
    }
    if (field.kind == FieldKind::Choice) {
        const QStringList options = cleanOptions(field.options);
        if (options.size() < 2) {
            setError(errorMessage, QStringLiteral("Полето „избор от списък“ трябва да има поне 2 възможности (по една на ред)."));
            return false;
        }
        QSet<QString> seen;
        for (const QString &o : options) {
            if (seen.contains(o.toLower())) {
                setError(errorMessage, QStringLiteral("Възможността „%1“ се повтаря.").arg(o));
                return false;
            }
            seen.insert(o.toLower());
        }
    }
    return true;
}

QList<StudentField> StudentRepository::fields(QString *errorMessage) const
{
    QList<StudentField> result;
    QSqlQuery q;
    if (!q.exec(QStringLiteral("SELECT id, label, kind, options, required, position FROM student_fields"
                               " ORDER BY position, id"))) {
        setError(errorMessage, q.lastError().text());
        return result;
    }
    while (q.next())
        result << fieldFromQuery(q);
    return result;
}

bool StudentRepository::addField(StudentField &field, QString *errorMessage) const
{
    if (!validateField(field, errorMessage))
        return false;
    for (const StudentField &other : fields()) {
        if (other.label.compare(field.label.simplified(), Qt::CaseInsensitive) == 0) {
            setError(errorMessage, QStringLiteral("Вече има поле „%1“.").arg(other.label));
            return false;
        }
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("INSERT INTO student_fields (label, kind, options, required, position)"
                             " VALUES (?, ?, ?, ?, (SELECT COALESCE(MAX(position), 0) + 1 FROM student_fields))"));
    q.addBindValue(field.label.simplified());
    q.addBindValue(field.kind);
    q.addBindValue(field.kind == FieldKind::Choice ? QVariant(cleanOptions(field.options).join(QLatin1Char('\n')))
                                                   : QVariant(QMetaType::fromType<QString>()));
    q.addBindValue(field.required ? 1 : 0);
    if (!q.exec()) {
        setError(errorMessage, QStringLiteral("Полето не е добавено:\n%1").arg(q.lastError().text()));
        return false;
    }
    field.id = q.lastInsertId().toInt();
    return true;
}

bool StudentRepository::updateField(const StudentField &field, QString *errorMessage) const
{
    if (!validateField(field, errorMessage))
        return false;
    for (const StudentField &other : fields()) {
        if (other.id != field.id && other.label.compare(field.label.simplified(), Qt::CaseInsensitive) == 0) {
            setError(errorMessage, QStringLiteral("Вече има поле „%1“.").arg(other.label));
            return false;
        }
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE student_fields SET label = ?, kind = ?, options = ?, required = ? WHERE id = ?"));
    q.addBindValue(field.label.simplified());
    q.addBindValue(field.kind);
    q.addBindValue(field.kind == FieldKind::Choice ? QVariant(cleanOptions(field.options).join(QLatin1Char('\n')))
                                                   : QVariant(QMetaType::fromType<QString>()));
    q.addBindValue(field.required ? 1 : 0);
    q.addBindValue(field.id);
    if (!q.exec()) {
        setError(errorMessage, QStringLiteral("Полето не е записано:\n%1").arg(q.lastError().text()));
        return false;
    }
    if (q.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Полето вече не съществува."));
        return false;
    }
    return true;
}

bool StudentRepository::removeField(int id, QString *errorMessage) const
{
    // Стойностите на студентите се изтриват с полето (ON DELETE CASCADE).
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM student_fields WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec()) {
        setError(errorMessage, q.lastError().text());
        return false;
    }
    if (q.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Полето вече не съществува."));
        return false;
    }
    return true;
}

bool StudentRepository::moveField(int id, int delta, QString *errorMessage) const
{
    QList<StudentField> list = fields(errorMessage);
    int index = -1;
    for (int i = 0; i < list.size(); ++i)
        if (list[i].id == id)
            index = i;
    const int target = index + delta;
    if (index < 0 || target < 0 || target >= list.size())
        return false;
    list.swapItemsAt(index, target);
    // Преномерираме всички - така позициите остават 1, 2, 3… без дупки.
    QSqlDatabase db = QSqlDatabase::database();
    db.transaction();
    for (int i = 0; i < list.size(); ++i) {
        QSqlQuery q;
        q.prepare(QStringLiteral("UPDATE student_fields SET position = ? WHERE id = ?"));
        q.addBindValue(i + 1);
        q.addBindValue(list[i].id);
        if (!q.exec()) {
            db.rollback();
            setError(errorMessage, q.lastError().text());
            return false;
        }
    }
    return db.commit();
}

int StudentRepository::valueCount(int fieldId) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("SELECT COUNT(*) FROM student_values WHERE field_id = ?"));
    q.addBindValue(fieldId);
    return q.exec() && q.next() ? q.value(0).toInt() : 0;
}

// --- профил -----------------------------------------------------------------

bool StudentRepository::validateValue(const StudentField &field, const QString &rawValue, QString *errorMessage)
{
    const QString value = rawValue.trimmed();
    if (value.isEmpty()) {
        if (field.required) {
            setError(errorMessage, QStringLiteral("Попълнете „%1“.").arg(field.label));
            return false;
        }
        return true;
    }
    if (value.size() > 200) {
        setError(errorMessage, QStringLiteral("„%1“ е твърде дълго (до 200 знака).").arg(field.label));
        return false;
    }
    if (field.kind == FieldKind::Number) {
        static const QRegularExpression digits(QStringLiteral("^[0-9]+$"));
        if (!digits.match(value).hasMatch()) {
            setError(errorMessage, QStringLiteral("„%1“ трябва да съдържа само цифри.").arg(field.label));
            return false;
        }
    } else if (field.kind == FieldKind::Phone) {
        static const QRegularExpression phone(QStringLiteral("^\\+?[0-9][0-9 ()-]{5,19}$"));
        if (!phone.match(value).hasMatch()) {
            setError(errorMessage, QStringLiteral("„%1“ не е валиден телефон (напр. 0888 123 456 или +359…).").arg(field.label));
            return false;
        }
    } else if (field.kind == FieldKind::Date) {
        const QDate date = QDate::fromString(value, Qt::ISODate);
        if (!date.isValid() || date > QDate::currentDate() || date.year() < 1900) {
            setError(errorMessage, QStringLiteral("„%1“ не е валидна дата.").arg(field.label));
            return false;
        }
    } else if (field.kind == FieldKind::Choice) {
        if (!field.options.contains(value)) {
            setError(errorMessage, QStringLiteral("„%1“: изберете от списъка.").arg(field.label));
            return false;
        }
    }
    return true;
}

bool StudentRepository::validateProfile(const QList<StudentField> &fields, const QHash<int, QString> &values,
                                        QString *errorMessage)
{
    for (const StudentField &f : fields)
        if (!validateValue(f, values.value(f.id), errorMessage))
            return false;
    return true;
}

bool StudentRepository::recordLogin(const QString &email, const QString &name, QString *errorMessage) const
{
    // UPSERT: нов студент -> INSERT; вече съществуващ -> само обновяване на входа и името.
    QSqlQuery q;
    q.prepare(QStringLiteral(
        "INSERT INTO students (email, name) VALUES (?, ?)"
        " ON CONFLICT(email) DO UPDATE SET last_login = datetime('now', 'localtime'),"
        " name = COALESCE(excluded.name, students.name)"));
    q.addBindValue(email.trimmed().toLower());
    q.addBindValue(nullIfEmpty(name.trimmed()));
    if (!q.exec()) {
        setError(errorMessage, q.lastError().text());
        return false;
    }
    return true;
}

bool StudentRepository::saveProfile(const QString &email, const QHash<int, QString> &values,
                                    QString *errorMessage) const
{
    const QList<StudentField> all = fields(errorMessage);
    if (!validateProfile(all, values, errorMessage))
        return false;
    // Всичко или нищо: при грешка по средата не остава наполовина записан профил.
    QSqlDatabase db = QSqlDatabase::database();
    if (!db.transaction()) {
        setError(errorMessage, db.lastError().text());
        return false;
    }
    QSqlQuery del;
    del.prepare(QStringLiteral("DELETE FROM student_values WHERE student_email = ?"));
    del.addBindValue(email.trimmed().toLower());
    bool ok = del.exec();
    for (const StudentField &f : all) {
        const QString value = values.value(f.id).trimmed();
        if (!ok || value.isEmpty())
            continue;
        QSqlQuery ins;
        ins.prepare(QStringLiteral("INSERT INTO student_values (student_email, field_id, value) VALUES (?, ?, ?)"));
        ins.addBindValue(email.trimmed().toLower());
        ins.addBindValue(f.id);
        ins.addBindValue(value);
        ok = ins.exec();
        if (!ok)
            setError(errorMessage, ins.lastError().text());
    }
    if (!ok) {
        db.rollback();
        if (errorMessage && errorMessage->isEmpty())
            *errorMessage = del.lastError().text();
        return false;
    }
    return db.commit();
}

bool StudentRepository::isProfileComplete(const QString &email) const
{
    const auto s = student(email);
    return s && validateProfile(fields(), s->values, nullptr);
}

QList<Student> StudentRepository::students(QString *errorMessage) const
{
    QList<Student> result;
    QSqlQuery q;
    if (!q.exec(QStringLiteral("SELECT email, name, first_login, last_login FROM students ORDER BY email"))) {
        setError(errorMessage, q.lastError().text());
        return result;
    }
    QHash<QString, int> index;
    while (q.next()) {
        Student s;
        s.email = q.value(0).toString();
        s.name = q.value(1).toString();
        s.firstLogin = QDateTime::fromString(q.value(2).toString(), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        s.lastLogin = QDateTime::fromString(q.value(3).toString(), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        index.insert(s.email.toLower(), int(result.size()));
        result << s;
    }
    // Всички стойности с една заявка, вместо по една заявка за всеки студент.
    QSqlQuery v;
    if (v.exec(QStringLiteral("SELECT student_email, field_id, value FROM student_values"))) {
        while (v.next()) {
            const auto it = index.constFind(v.value(0).toString().toLower());
            if (it != index.constEnd())
                result[it.value()].values.insert(v.value(1).toInt(), v.value(2).toString());
        }
    }
    return result;
}

std::optional<Student> StudentRepository::student(const QString &email) const
{
    for (const Student &s : students())
        if (s.email.compare(email.trimmed(), Qt::CaseInsensitive) == 0)
            return s;
    return std::nullopt;
}

bool StudentRepository::removeStudent(const QString &email, QString *errorMessage) const
{
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM students WHERE email = ?"));
    q.addBindValue(email.trimmed());
    if (!q.exec()) {
        setError(errorMessage, q.lastError().text());
        return false;
    }
    if (q.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Студентът вече не съществува."));
        return false;
    }
    return true;
}
