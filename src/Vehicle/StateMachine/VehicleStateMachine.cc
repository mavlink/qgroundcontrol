#include "VehicleStateMachine.h"

#include <utility>

VehicleStateMachine::VehicleStateMachine(const QString& machineName, VehicleStateContext context, QObject* parent, RuntimeScheduler* scheduler)
    : QGCStateMachine(machineName, parent, scheduler)
    , _context(std::move(context))
{
    if (_context.owner) {
        connect(_context.owner, &QObject::destroyed, this, [this]() {
            _vehicle = nullptr;
            _context = {};
        });
    }
}
