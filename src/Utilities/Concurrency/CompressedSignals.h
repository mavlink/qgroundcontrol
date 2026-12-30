#pragma once

class QMetaMethod;
struct QMetaObject;

// Signals whose queued calls the application merges: only the newest one with the same sender and receiver stays in the
// event queue. For the main thread.
namespace QGC {

void addCompressedSignal(const QMetaMethod& signal);
void removeCompressedSignal(const QMetaMethod& signal);

/// @param signalIndex Index among the signals of the class and its base classes, as in QMetaCallEvent::signalId()
bool isCompressedSignal(const QMetaObject* metaObject, int signalIndex);

}  // namespace QGC
