#include "HealthAndArmingCheckReport.h"

int main()
{
    HealthAndArmingCheckReport report;
    return report.problemsForCurrentMode() && !report.hasWarningsOrErrors() ? 0 : 1;
}
