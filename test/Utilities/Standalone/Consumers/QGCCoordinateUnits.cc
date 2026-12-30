#include "CoordinateUnits.h"

int main()
{
    return CoordinateUnits::degreesToE7(CoordinateUnits::degreesFromE7(473977420)) == 473977420 ? 0 : 1;
}
