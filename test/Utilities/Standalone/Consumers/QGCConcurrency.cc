#include <QtCore/QCoreApplication>
#include <QtCore/QThreadPool>

#include "BackgroundJob.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    BackgroundJob::start(&app, QThreadPool::globalInstance(), [](BackgroundJob::Control&) { return 42; }, [](int result) { QCoreApplication::exit(result == 42 ? 0 : 1); });
    return app.exec();
}
