#include "EdgeTriggeredCounter.h"

int main()
{
    QGC::EdgeTriggeredCounter counter(2);
    return !counter.record() && counter.record() && !counter.record() ? 0 : 1;
}
