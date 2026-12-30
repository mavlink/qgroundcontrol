#include "QGCFormat.h"

#include <QtCore/QLocale>
#include <QtCore/QString>

int main()
{
    QLocale::setDefault(QLocale::c());
    return QGC::bigSizeToString(1536) == QStringLiteral("1.5KB") ? 0 : 1;
}
