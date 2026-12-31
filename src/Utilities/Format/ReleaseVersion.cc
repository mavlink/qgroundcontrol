#include "ReleaseVersion.h"

#include <QtCore/QRegularExpression>

namespace ReleaseVersion {

QVersionNumber fromNumber(QStringView number)
{
    static const QRegularExpression pattern(QStringLiteral("^(\\d+)\\.(\\d+)\\.(\\d+)"));
    const QRegularExpressionMatch match = pattern.matchView(number);
    if (!match.hasMatch()) {
        return {};
    }

    return QVersionNumber(match.capturedView(1).toInt(), match.capturedView(2).toInt(), match.capturedView(3).toInt());
}

QVersionNumber fromTag(QStringView tag)
{
    tag = tag.trimmed();
    return tag.startsWith(u'v') ? fromNumber(tag.sliced(1)) : QVersionNumber();
}

bool isUnseen(const QVersionNumber& latest, const QVersionNumber& seen)
{
    return !latest.isNull() && (seen.isNull() || latest > seen);
}

}  // namespace ReleaseVersion
