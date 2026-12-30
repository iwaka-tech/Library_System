#include "bulgarian.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QTranslator>

void useBulgarianQt()
{
    auto *translator = new QTranslator(QCoreApplication::instance());
    if (translator->load(QStringLiteral("qt_bg"), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(translator);
}
