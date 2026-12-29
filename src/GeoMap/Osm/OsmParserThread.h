#pragma once

#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QObject>
#include <QtCore/QStringList>
#include <QtPositioning/QGeoCoordinate>

class QThread;

class OsmParserThread : public QObject
{
    Q_OBJECT

    friend class OsmParserThreadTest;

public:
    using Ring = QList<QGeoCoordinate>;  ///< Its last point is not the first one again

    /// Has a height or a number of levels
    struct BuildingType_t
    {
        QList<Ring> outlines;
        QList<Ring> holes;
        float height = 0;
        float levels = 0;
    };

    explicit OsmParserThread(QObject* parent = nullptr);
    ~OsmParserThread();

    void start(const QString& filePath);

    /// By the id of the way, or the negative id of the relation
    const QMap<qint64, BuildingType_t>& mapBuildings() const { return _mapBuildings; }

    /// Why the last file was not valid. Read it once fileParsed was received.
    QString errorString() const { return _errorString; }

signals:
    void fileParsed(bool isValid);
    void startThread(const QString& filePath);

private:
    void _parseOsmFile(const QString& filePath);

    QMap<qint64, BuildingType_t> _mapBuildings;
    QString _errorString;

    QThread* _workerThread = nullptr;

    // clang-format off
    const QStringList _singleStoreyBuildings = {
        QStringLiteral("bungalow"),
        QStringLiteral("shed"),
        QStringLiteral("kiosk"),
        QStringLiteral("cabin")
    };
    const QStringList _doubleStoreyLeisure = {
        QStringLiteral("stadium"),
        QStringLiteral("sports_hall"),
        QStringLiteral("sauna")
    };
    // clang-format on
};
