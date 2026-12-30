#include "MonotonicClock.h"

int main()
{
    const auto now = MonotonicClock::nowUs();
    return now > 0 && MonotonicClock::fresh(now, now, std::chrono::microseconds(1)) ? 0 : 1;
}
