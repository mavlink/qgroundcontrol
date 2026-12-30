#include "QGCMath.h"

int main()
{
    return QGC::fuzzyCompare(1.0, 1.05, 0.1) && !QGC::fuzzyCompare(1.0, 1.2, 0.1) ? 0 : 1;
}
