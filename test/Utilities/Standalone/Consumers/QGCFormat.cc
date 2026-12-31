#include "QGCFormat.h"

#include <QtCore/QLocale>
#include <QtCore/QString>

#include "ReleaseVersion.h"

int main()
{
    QLocale::setDefault(QLocale::c());
    if (QGC::bigSizeToString(1536) != QStringLiteral("1.5KB")) {
        return 1;
    }
    return ReleaseVersion::isUnseen(ReleaseVersion::fromTag(u"v5.1.0"), ReleaseVersion::fromNumber(u"5.0.0")) ? 0 : 1;
}
