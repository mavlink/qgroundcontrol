#include "SecureMemory.h"

int main()
{
    std::array<unsigned char, 2> secret{1, 2};
    QGC::secureZero(secret);
    return secret == std::array<unsigned char, 2>{} ? 0 : 1;
}
