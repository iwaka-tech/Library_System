#pragma once

#include "edition.h"
#include "filestore.h"

#include <QList>
#include <QString>

#include <optional>

struct EditionFilter
{
    QString text;        // заглавие, автор, ISBN, издател, име на файла
    int categoryId = 0;  // 0 = всички
    QString format;      // празен = всички
};

struct EditionListItem
{
    Edition edition;
    QString categoryName;
};

// Електронните издания: таблицата e_editions + файловете им (FileStore).
class EditionRepository
{
public:
    explicit EditionRepository(FileStore store = FileStore(FileStore::defaultRoot()));

    // Задължително заглавие, допустим формат, година в граници,
    // валиден ISBN (ако е въведен).
    static bool validate(const Edition &edition, QString *errorMessage);

    // Подготвя издание от файл, без да записва нищо: проверява формата и
    // съдържанието, изчислява отпечатъка, чете заглавие/автор от файла.
    std::optional<Edition> prepareFromFile(const QString &filePath, QString *errorMessage) const;

    QList<EditionListItem> search(const EditionFilter &filter, QString *errorMessage = nullptr) const;
    std::optional<Edition> findById(int id) const;
    std::optional<Edition> findBySha256(const QString &sha256) const;

    // Копира файла в хранилището и записва реда. Ако записът в базата
    // не успее, копираният файл се изтрива - не остават "сираци".
    bool insert(Edition &edition, const QString &sourcePath, QString *errorMessage) const;

    // Променя данните (не и файла).
    bool update(const Edition &edition, QString *errorMessage) const;

    // Изтрива реда и файла.
    bool remove(int id, QString *errorMessage) const;

    // Пътят до файла в хранилището + проверка, че е там и не е променен.
    QString filePath(const Edition &edition) const;
    bool verifyFile(const Edition &edition, QString *errorMessage) const;

private:
    FileStore m_store;
};
