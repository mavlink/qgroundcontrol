#pragma once

class QMetaMethod;
struct QMetaObject;

// Signals whose queued calls the application merges: only the newest one with the same sender and receiver stays in the
// event queue. For the main thread.
namespace QGC {

/// Applies to every object of the class that declares the signal, derived classes included. Connect at most one queued
/// slot per receiver: calls of different slots can't be told apart, so one would replace the other.
void addCompressedSignal(const QMetaMethod& signal);

/// @param metaObject Class of the sender
/// @param signalIndex Index among the signals of the class and its base classes, as in QMetaCallEvent::signalId()
bool isCompressedSignal(const QMetaObject* metaObject, int signalIndex);

}  // namespace QGC
