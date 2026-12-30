#include "QGCStateMachine.h"

#include <QtCore/QCoreApplication>

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QGCStateMachine machine(QStringLiteral("Consumer"));
    auto* const state = new FunctionState(QStringLiteral("Quit"), &machine, []() { QCoreApplication::exit(0); });
    machine.setInitialState(state);
    machine.start();
    return app.exec();
}
