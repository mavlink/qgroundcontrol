#include "CompressedSignals.h"

#include <QtCore/QMap>
#include <QtCore/QMetaMethod>
#include <QtCore/QSet>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(CompressedSignalsLog, "Utilities.CompressedSignals")

namespace {

QMap<const QMetaObject*, QSet<int>> s_signals;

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

void removeCompressedSignal(const QMetaMethod& signal)
{
    const int signalIndex = signalIndexOf(signal);
    const auto it = s_signals.find(signal.enclosingMetaObject());
    if (signalIndex == -1 || it == s_signals.end()) {
        return;
    }
    it->remove(signalIndex);
    if (it->isEmpty()) {
        s_signals.erase(it);
    }
}

bool isCompressedSignal(const QMetaObject* metaObject, int signalIndex)
{
    const auto it = s_signals.constFind(metaObject);
    return it != s_signals.cend() && it->contains(signalIndex);
}

}  // namespace QGC
