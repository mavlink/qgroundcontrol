#pragma once

#include <functional>

#include "QGCState.h"

class FunctionState : public QGCState
{
    Q_OBJECT
    Q_DISABLE_COPY(FunctionState)

public:
    FunctionState(const QString& stateName, QState* parentState, std::function<void()>);

private:
    std::function<void()> _function;
};
