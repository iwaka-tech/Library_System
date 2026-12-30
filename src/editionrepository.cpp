#include "editionrepository.h"

#include "ebookmetadata.h"
#include "editionsummary.h"
#include "isbn.h"
#include "sqlutil.h"

#include <QDate>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>

#include <algorithm>

using SqlUtil::dateFromSql;
using SqlUtil::nullIfEmpty;
using SqlUtil::nullIfZero;
using SqlUtil::setError;

namespace {

const QString kColumns = QStringLiteral(
    "SELECT e.id, e.title, e.author, e.category_id, e.year, e.isbn, e.publisher, e.language,"
    " e.description, e.file_name, e.format, e.file_size, e.sha256, e.added_on");

Edition fromQuery(const QSqlQuery &q)
{
    Edition e;
    e.id = q.value(0).toInt();
    e.title = q.value(1).toString();
    e.author = q.value(2).toString();
    e.categoryId = q.value(3).toInt();
    e.year = q.value(4).toInt();
    e.isbn = q.value(5).toString();
    e.publisher = q.value(6).toString();
    e.language = q.value(7).toString();
    e.description = q.value(8).toString();
    e.fileName = q.value(9).toString();
    e.format = q.value(10).toString();
    e.fileSize = q.value(11).toLongLong();
    e.sha256 = q.value(12).toString();
    e.addedOn = dateFromSql(q.value(13));
    return e;
}

void bindData(QSqlQuery &q, const Edition &e)
{
    q.addBindValue(e.title.simplified());
    q.addBindValue(nullIfEmpty(e.author.simplified()));
    q.addBindValue(nullIfZero(e.categoryId));
    q.addBindValue(nullIfZero(e.year));
    q.addBindValue(nullIfEmpty(Isbn::normalize(e.isbn)));
    q.addBindValue(nullIfEmpty(e.publisher.simplified()));
    q.addBindValue(nullIfEmpty(e.language.simplified()));
    q.addBindValue(nullIfEmpty(e.description.trimmed()));
}

} // namespace

EditionRepository::EditionRepository(FileStore store)
    : m_store(std::move(store))
{
}

bool EditionRepository::validate(const Edition &e, QString *errorMessage)
{
    if (e.title.trimmed().isEmpty()) {
        setError(errorMessage, QStringLiteral("Въведете заглавие."));
        return false;
    }
    if (e.title.size() > 300 || e.author.size() > 300) {
        setError(errorMessage, QStringLiteral("Заглавието и авторът трябва да са до 300 знака."));
        return false;
    }
    if (!EditionFormat::allCodes().contains(e.format)) {
        setError(errorMessage, QStringLiteral("Непозволен формат на файла: „%1“.").arg(e.format));
        return false;
    }
    if (e.year != 0 && (e.year < 1450 || e.year > QDate::currentDate().year())) {
        setError(errorMessage, QStringLiteral("Годината трябва да е между 1450 и %1.").arg(QDate::currentDate().year()));
        return false;
    }
    if (!e.isbn.trimmed().isEmpty() && !Isbn::isValid(e.isbn)) {
        setError(errorMessage, QStringLiteral("ISBN/ISSN „%1“ не е валиден (грешна контролна цифра?).").arg(e.isbn));
        return false;
    }
    return true;
}

std::optional<Edition> EditionRepository::prepareFromFile(const QString &filePath, QString *errorMessage) const
{
    const QFileInfo info(filePath);
    Edition e;
    e.format = EditionFormat::fromFileName(info.fileName());
    if (e.format.isEmpty()) {
        setError(errorMessage, QStringLiteral("Файлът „%1“ не е от позволените формати:\n%2")
                                   .arg(info.fileName(), EditionFormat::allCodes().join(QStringLiteral(", ")).toUpper()));
        return std::nullopt;
    }
    if (!EditionFormat::contentMatches(e.format, filePath, errorMessage))
        return std::nullopt;

    e.sha256 = FileStore::sha256Of(filePath, errorMessage);
    if (e.sha256.isEmpty())
        return std::nullopt;
    if (const auto existing = findBySha256(e.sha256)) {
        setError(errorMessage, QStringLiteral("Този файл вече е качен като „%1“.").arg(existing->title));
        return std::nullopt;
    }
    e.fileName = info.fileName();
    e.fileSize = info.size();

    const EBookMetadata m = EBookMetadataReader::read(filePath, e.format);
    e.title = m.title.left(300);
    e.author = m.author.left(300);
    e.year = m.year;
    e.isbn = m.isbn;
    e.publisher = m.publisher;
    e.language = m.language;
    e.description = m.description;
    return e;
}

QList<EditionListItem> EditionRepository::search(const EditionFilter &filter, QString *errorMessage) const
{
    QString sql = kColumns + QStringLiteral(", c.name FROM e_editions e"
                                            " LEFT JOIN categories c ON c.id = e.category_id WHERE 1 = 1");
    QVariantList values;
    if (filter.categoryId > 0) {
        sql += QStringLiteral(" AND e.category_id = ?");
        values << filter.categoryId;
    }
    if (!filter.format.isEmpty()) {
        sql += QStringLiteral(" AND e.format = ?");
        values << filter.format;
    }
    QSqlQuery q;
    q.prepare(sql);
    for (const QVariant &v : values)
        q.addBindValue(v);
    QList<EditionListItem> result;
    if (!q.exec()) {
        setError(errorMessage, q.lastError().text());
        return result;
    }
    // Текстът се търси в C++: SQLite сравнява без значение от главни/малки
    // букви само за латиницата, а заглавията са и на кирилица.
    const QString text = filter.text.trimmed();
    while (q.next()) {
        const Edition e = fromQuery(q);
        if (!text.isEmpty()
            && !(e.title.contains(text, Qt::CaseInsensitive) || e.author.contains(text, Qt::CaseInsensitive)
                 || e.isbn.contains(Isbn::normalize(text), Qt::CaseInsensitive)
                 || e.publisher.contains(text, Qt::CaseInsensitive)
                 || e.fileName.contains(text, Qt::CaseInsensitive)))
            continue;
        result.append({e, q.value(14).toString()});
    }
    std::sort(result.begin(), result.end(), [](const EditionListItem &a, const EditionListItem &b) {
        return QString::localeAwareCompare(a.edition.title, b.edition.title) < 0;
    });
    return result;
}

std::optional<Edition> EditionRepository::findById(int id) const
{
    QSqlQuery q;
    q.prepare(kColumns + QStringLiteral(" FROM e_editions e WHERE e.id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return fromQuery(q);
    return std::nullopt;
}

std::optional<Edition> EditionRepository::findBySha256(const QString &sha256) const
{
    QSqlQuery q;
    q.prepare(kColumns + QStringLiteral(" FROM e_editions e WHERE e.sha256 = ?"));
    q.addBindValue(sha256);
    if (q.exec() && q.next())
        return fromQuery(q);
    return std::nullopt;
}

bool EditionRepository::insert(Edition &edition, const QString &sourcePath, QString *errorMessage) const
{
    if (!validate(edition, errorMessage))
        return false;
    // Отпечатъкът се изчислява отново: файлът може да е променен, откакто
    // е подготвен (а и така insert() не разчита на подадена отвън стойност).
    const QString sha = FileStore::sha256Of(sourcePath, errorMessage);
    if (sha.isEmpty())
        return false;
    if (const auto existing = findBySha256(sha)) {
        setError(errorMessage, QStringLiteral("Този файл вече е качен като „%1“.").arg(existing->title));
        return false;
    }
    if (!EditionFormat::contentMatches(edition.format, sourcePath, errorMessage))
        return false;
    if (!m_store.store(sourcePath, sha, edition.format, errorMessage))
        return false;

    QSqlQuery q;
    q.prepare(QStringLiteral(
        "INSERT INTO e_editions (title, author, category_id, year, isbn, publisher, language, description,"
        " file_name, format, file_size, sha256) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)"));
    bindData(q, edition);
    q.addBindValue(QFileInfo(edition.fileName.isEmpty() ? sourcePath : edition.fileName).fileName());
    q.addBindValue(edition.format);
    q.addBindValue(QFileInfo(sourcePath).size());
    q.addBindValue(sha);
    if (!q.exec()) {
        m_store.remove(sha, edition.format);
        setError(errorMessage, QStringLiteral("Изданието не е записано:\n%1").arg(q.lastError().text()));
        return false;
    }
    edition.id = q.lastInsertId().toInt();
    edition.sha256 = sha;
    edition.fileSize = QFileInfo(sourcePath).size();
    return true;
}

bool EditionRepository::update(const Edition &edition, QString *errorMessage) const
{
    if (!validate(edition, errorMessage))
        return false;
    const auto before = findById(edition.id);
    QSqlQuery q;
    q.prepare(QStringLiteral("UPDATE e_editions SET title = ?, author = ?, category_id = ?, year = ?, isbn = ?,"
                             " publisher = ?, language = ?, description = ? WHERE id = ?"));
    bindData(q, edition);
    q.addBindValue(edition.id);
    if (!q.exec()) {
        setError(errorMessage, QStringLiteral("Изданието не е записано:\n%1").arg(q.lastError().text()));
        return false;
    }
    if (q.numRowsAffected() == 0) {
        setError(errorMessage, QStringLiteral("Изданието вече не съществува."));
        return false;
    }
    // Сменено заглавие, автор или ISBN: резюмето от ИИ може да е било за друга
    // книга. Следващият студент, който го поиска, получава ново.
    const auto after = findById(edition.id);
    if (before && after
        && (before->title != after->title || before->author != after->author || before->isbn != after->isbn))
        return EditionSummaryRepository().remove(edition.id, errorMessage);
    return true;
}

bool EditionRepository::remove(int id, QString *errorMessage) const
{
    const auto edition = findById(id);
    if (!edition) {
        setError(errorMessage, QStringLiteral("Изданието вече не съществува."));
        return false;
    }
    QSqlQuery q;
    q.prepare(QStringLiteral("DELETE FROM e_editions WHERE id = ?"));
    q.addBindValue(id);
    if (!q.exec()) {
        setError(errorMessage, QStringLiteral("Изданието не е изтрито:\n%1").arg(q.lastError().text()));
        return false;
    }
    // Първо базата, после файлът: ако изтриването на файла не успее,
    // остава ненужен файл, но не и запис без файл.
    m_store.remove(edition->sha256, edition->format);
    return true;
}

QString EditionRepository::filePath(const Edition &edition) const
{
    return m_store.pathFor(edition.sha256, edition.format);
}

bool EditionRepository::verifyFile(const Edition &edition, QString *errorMessage) const
{
    const QString path = filePath(edition);
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        setError(errorMessage, QStringLiteral("Файлът на „%1“ липсва в хранилището.").arg(edition.title));
        return false;
    }
    if (FileStore::sha256Of(path) != edition.sha256) {
        setError(errorMessage, QStringLiteral("Файлът на „%1“ е променен или повреден (отпечатъкът не съвпада).")
                                   .arg(edition.title));
        return false;
    }
    return true;
}
