#include "QGCFileHelper.h"

int main()
{
    return QGCFileHelper::joinPath(QStringLiteral("a"), QStringLiteral("b")) == QStringLiteral("a/b") ? 0 : 1;
}
