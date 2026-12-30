#include "QGCCommandLineParser.h"

int main()
{
    char application[] = "consumer";
    char option[] = "--system-id";
    char value[] = "42";
    char* arguments[] = {application, option, value, nullptr};
    const auto result = QGCCommandLineParser::parse(3, arguments);
    return result.statusCode == QGCCommandLineParser::CommandLineParseResult::Status::Ok && result.systemId == 42u ? 0 : 1;
}
