#include "CompressedSignals.h"

#include <QtCore/QHash>
#include <QtCore/QMetaMethod>
#include <QtCore/QSet>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(CompressedSignalsLog, "Utilities.CompressedSignals")

namespace {

QHash<const QMetaObject*, QSet<int>> s_signals;

int signalIndexOf(const QMetaMethod& method)
{
    if (method.methodType() != QMetaMethod::Signal) {
        qCWarning(CompressedSignalsLog) << "Not a signal:" << method.methodSignature();
        return -1;
    }

    int index = -1;
    const QMetaObject* const metaObject = method.enclosingMetaObject();
    for (int i = 0; i <= method.methodIndex(); i++) {
        if (metaObject->method(i).methodType() == QMetaMethod::Signal) {
            index++;
        }
    }
    return index;
}

}  // namespace

namespace QGC {

void addCompressedSignal(const QMetaMethod& signal)
{
    const int signalIndex = signalIndexOf(signal);
    if (signalIndex != -1) {
        s_signals[signal.enclosingMetaObject()].insert(signalIndex);
    }
}

bool isCompressedSignal(const QMetaObject* metaObject, int signalIndex)
{
    // A signal is registered with the class that declares it, and the sender can be of a derived class
    for (; metaObject; metaObject = metaObject->superClass()) {
        const auto it = s_signals.constFind(metaObject);
        if (it != s_signals.cend() && it->contains(signalIndex)) {
            return true;
        }
    }
    return false;
}

}  // namespace QGC
