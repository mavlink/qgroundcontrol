#include "QGCSqlHelper.h"

int main()
{
    return QGCSqlHelper::placeholders(3) == QStringLiteral("?,?,?") ? 0 : 1;
}
