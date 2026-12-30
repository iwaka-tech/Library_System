#include "searchkeys.h"

#include <QFileInfo>
#include <QMutexLocker>
#include <QSettings>

SearchKeysFile::SearchKeysFile(QString path, QString openAlexKey)
    : m_path(std::move(path))
    , m_openAlexKey(std::move(openAlexKey))
{
    m_keys.openAlexKey = m_openAlexKey;
}

SearchKeys SearchKeysFile::current() const
{
    QMutexLocker lock(&m_mutex);
    // Дата + размер: стига, за да се усети записване, а е по-евтино от
    // четене на файла при всяко търсене. Липсващ файл = размер 0.
    const QFileInfo info(m_path);
    if (!m_path.isEmpty() && (info.lastModified() != m_modified || info.size() != m_size)) {
        m_modified = info.lastModified();
        m_size = info.size();
        read();
    }
    return m_keys;
}

void SearchKeysFile::read() const
{
    const QSettings file(m_path, QSettings::IniFormat);
    const auto text = [&file](const char *name) { return file.value(QLatin1String(name)).toString().trimmed(); };
    SearchKeys keys;
    keys.scopusKey = text("scopus/api_key");
    keys.scopusToken = text("scopus/insttoken");
    keys.webOfScienceKey = text("wos/api_key");
    keys.proQuestEnabled = file.value(QStringLiteral("proquest/enabled"), true).toBool();
    keys.proQuestUser = text("proquest/username");
    keys.proQuestPassword = text("proquest/password");
    keys.pubMedKey = text("pubmed/api_key");
    keys.openAlexKey = text("openalex/api_key");
    if (keys.openAlexKey.isEmpty())
        keys.openAlexKey = m_openAlexKey;
    keys.openRouterKey = text("openrouter/api_key");
    keys.webSearchKey = text("web/api_key");
    keys.revision = m_keys.revision + 1;
    m_keys = keys;
}
