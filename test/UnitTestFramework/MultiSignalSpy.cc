#include "MultiSignalSpy.h"

#include <QtCore/QMetaMethod>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(MultiSignalSpyLog, "Test.MultiSignalSpy")

namespace {

// Strip legacy SIGNAL() prefix and parameter list to yield a plain method name.
// Input examples: "2isCurrentItemChanged(bool)" or "isCurrentItemChanged" -> "isCurrentItemChanged"
QString normalizeSignalName(const char* signalName)
{
    QString name = QString::fromLatin1(signalName);

    // Strip Qt signal encoding prefix ("2" for signals)
    if (!name.isEmpty() && name[0].isDigit()) {
        name = name.mid(1);
    }

    // Strip parameter list if present
    const int parenIndex = name.indexOf(QLatin1Char('('));
    if (parenIndex > 0) {
        name = name.left(parenIndex);
    }

    return name;
}

}  // namespace

MultiSignalSpy::MultiSignalSpy(QObject* parent)
    : QObject(parent)
{}

MultiSignalSpy::~MultiSignalSpy()
{
    _cleanup();
}

void MultiSignalSpy::_cleanup()
{
    _spies.clear();
    _signalNames.clear();
    _nameToIndex.clear();
    _signalEmitter = nullptr;
}

bool MultiSignalSpy::init(QObject* signalEmitter)
{
    if (!signalEmitter) {
        qCWarning(MultiSignalSpyLog) << "Null signalEmitter";
        return false;
    }

    _cleanup();
    _signalEmitter = signalEmitter;

    const QMetaObject* metaObject = signalEmitter->metaObject();

    for (int i = 0; i < metaObject->methodCount(); ++i) {
        const QMetaMethod method = metaObject->method(i);
        if (method.methodType() != QMetaMethod::Signal) {
            continue;
        }

        const QString signalName = QString::fromLatin1(method.name());

        // Skip QObject base signals
        if (signalName == QStringLiteral("destroyed") || signalName == QStringLiteral("objectNameChanged")) {
            continue;
        }

        // Skip duplicates from inheritance
        if (_nameToIndex.contains(signalName)) {
            continue;
        }

        if (_signalNames.size() >= kMaxSignals) {
            qCWarning(MultiSignalSpyLog) << "Too many signals (max" << kMaxSignals << ")";
            break;
        }

        auto spy = std::make_unique<QSignalSpy>(_signalEmitter, method);

        if (!spy->isValid()) {
            qCWarning(MultiSignalSpyLog) << "Invalid signal:" << signalName;
            _cleanup();
            return false;
        }

        _nameToIndex[signalName] = static_cast<int>(_signalNames.size());
        _signalNames.append(signalName);
        _spies.push_back(std::move(spy));
    }

    if (_signalNames.isEmpty()) {
        qCWarning(MultiSignalSpyLog) << "No signals found";
        _cleanup();
        return false;
    }

    return true;
}

bool MultiSignalSpy::init(QObject* signalEmitter, const QStringList& signalNames)
{
    if (!signalEmitter) {
        qCWarning(MultiSignalSpyLog) << "Null signalEmitter";
        return false;
    }

    if (signalNames.isEmpty()) {
        qCWarning(MultiSignalSpyLog) << "Empty signal list";
        return false;
    }

    if (signalNames.size() > kMaxSignals) {
        qCWarning(MultiSignalSpyLog) << "Too many signals (max" << kMaxSignals << ")";
        return false;
    }

    _cleanup();
    _signalEmitter = signalEmitter;

    const QMetaObject* metaObject = signalEmitter->metaObject();

    // Build lookup map for O(1) signal resolution
    QHash<QString, int> signalMethodMap;
    for (int i = 0; i < metaObject->methodCount(); ++i) {
        const QMetaMethod method = metaObject->method(i);
        if (method.methodType() == QMetaMethod::Signal) {
            signalMethodMap[QString::fromLatin1(method.name())] = i;
        }
    }

    for (const QString& signalName : signalNames) {
        const auto it = signalMethodMap.constFind(signalName);
        if (it == signalMethodMap.constEnd()) {
            qCWarning(MultiSignalSpyLog) << "Signal not found:" << signalName;
            _cleanup();
            return false;
        }

        const QMetaMethod method = metaObject->method(it.value());
        auto spy = std::make_unique<QSignalSpy>(_signalEmitter, method);

        if (!spy->isValid()) {
            qCWarning(MultiSignalSpyLog) << "Invalid signal:" << signalName;
            _cleanup();
            return false;
        }

        _nameToIndex[signalName] = static_cast<int>(_signalNames.size());
        _signalNames.append(signalName);
        _spies.push_back(std::move(spy));
    }

    return true;
}

int MultiSignalSpy::_indexForSignal(const char* signalName) const
{
    // Normalize to handle both "isCurrentItemChanged" and "2isCurrentItemChanged(bool)"
    const QString normalizedName = normalizeSignalName(signalName);
    const auto it = _nameToIndex.constFind(normalizedName);
    if (it == _nameToIndex.constEnd()) {
        qCWarning(MultiSignalSpyLog) << "Signal not monitored:" << signalName;
        return -1;
    }
    return it.value();
}

QList<int> MultiSignalSpy::_indicesForSignals(const QList<const char*>& signalNames) const
{
    QList<int> indices;
    indices.reserve(signalNames.size());
    for (const char* name : signalNames) {
        const int index = _indexForSignal(name);
        if (index < 0) {
            return {};
        }
        indices.append(index);
    }
    return indices;
}

bool MultiSignalSpy::_emittedWorker(const QList<int>& indices, bool multipleAllowed) const
{
    if (indices.isEmpty()) {
        return false;
    }

    for (const int index : indices) {
        const int signalCount = _spies[index]->count();
        if (multipleAllowed) {
            if (signalCount == 0) {
                return false;
            }
        } else {
            if (signalCount != 1) {
                return false;
            }
        }
    }
    return true;
}

bool MultiSignalSpy::_onlyEmittedWorker(const QList<int>& indices, bool multipleAllowed) const
{
    if (indices.isEmpty()) {
        return false;
    }

    for (size_t i = 0; i < _spies.size(); ++i) {
        const int signalCount = _spies[i]->count();
        const bool expected = indices.contains(static_cast<int>(i));

        if (expected) {
            if (multipleAllowed) {
                if (signalCount == 0) {
                    return false;
                }
            } else {
                if (signalCount != 1) {
                    return false;
                }
            }
        } else {
            if (signalCount != 0) {
                return false;
            }
        }
    }
    return true;
}

bool MultiSignalSpy::emittedOnce(const QList<const char*>& signalNames) const
{
    return _emittedWorker(_indicesForSignals(signalNames), false);
}

bool MultiSignalSpy::emitted(const QList<const char*>& signalNames) const
{
    return _emittedWorker(_indicesForSignals(signalNames), true);
}

bool MultiSignalSpy::onlyEmittedOnce(const QList<const char*>& signalNames) const
{
    return _onlyEmittedWorker(_indicesForSignals(signalNames), false);
}

bool MultiSignalSpy::onlyEmitted(const QList<const char*>& signalNames) const
{
    return _onlyEmittedWorker(_indicesForSignals(signalNames), true);
}

bool MultiSignalSpy::notEmitted(const QList<const char*>& signalNames) const
{
    const QList<int> indices = _indicesForSignals(signalNames);
    if (indices.isEmpty()) {
        return false;
    }

    for (const int index : indices) {
        if (_spies[index]->count() != 0) {
            return false;
        }
    }
    return true;
}

bool MultiSignalSpy::noneEmitted() const
{
    return !_spies.empty() && (totalEmissions() == 0);
}

void MultiSignalSpy::clearSignal(const char* signalName)
{
    const int index = _indexForSignal(signalName);
    if (index >= 0) {
        _spies[index]->clear();
    }
}

void MultiSignalSpy::clearAllSignals()
{
    for (auto& spy : _spies) {
        spy->clear();
    }
}

bool MultiSignalSpy::waitForSignal(const char* signalName, std::chrono::milliseconds timeout)
{
    const int index = _indexForSignal(signalName);
    if (index < 0) {
        return false;
    }

    QSignalSpy* s = _spies[index].get();
    if (s->count() > 0) {
        return true;
    }
    if (!_signalEmitter) {
        return false;
    }

    const QString normalizedName = normalizeSignalName(signalName);
    return UnitTest::waitForSignal(*s, timeout, normalizedName);
}

QSignalSpy* MultiSignalSpy::spy(const char* signalName) const
{
    const int index = _indexForSignal(signalName);
    if (index < 0) {
        return nullptr;
    }
    return _spies[index].get();
}

int MultiSignalSpy::count(const char* signalName) const
{
    const QSignalSpy* s = spy(signalName);
    return s ? s->count() : 0;
}

QVariant MultiSignalSpy::_argument(const char* signalName, int emission, int argIndex, QMetaType type) const
{
    const QSignalSpy* s = spy(signalName);
    if (!s) {
        return {};
    }

    const QVariant argument = s->value(emission).value(argIndex);
    if (!argument.canConvert(type)) {
        qCWarning(MultiSignalSpyLog).nospace() << "No " << type.name() << " argument " << argIndex << " in emission " << emission << " of " << signalName << ", emitted "
                                               << s->count() << " times";
        return {};
    }
    return argument;
}

bool MultiSignalSpy::hasSignal(const char* signalName) const
{
    const QString normalizedName = normalizeSignalName(signalName);
    return _nameToIndex.contains(normalizedName);
}

QString MultiSignalSpy::summary() const
{
    QStringList parts;
    for (int i = 0; i < static_cast<int>(_spies.size()); ++i) {
        const int c = _spies[i]->count();
        if (c > 0) {
            parts.append(QStringLiteral("%1=%2").arg(_signalNames[i]).arg(c));
        }
    }
    return parts.isEmpty() ? QStringLiteral("(no signals)") : parts.join(QStringLiteral(", "));
}

int MultiSignalSpy::totalEmissions() const
{
    int total = 0;
    for (const auto& spy : _spies) {
        total += spy->count();
    }
    return total;
}

int MultiSignalSpy::uniqueSignalsEmitted() const
{
    int unique = 0;
    for (const auto& spy : _spies) {
        if (spy->count() > 0) {
            ++unique;
        }
    }
    return unique;
}
