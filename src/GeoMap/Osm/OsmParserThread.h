#pragma once

#include <vector>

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
    struct BuildingType_t
    {
        std::vector<QGeoCoordinate> points_gps;
        std::vector<QGeoCoordinate> points_gps_inner;
        float height = 0;
        float levels = 0;

        void append(const std::vector<QGeoCoordinate>& newPoints, bool isInner);
    };

    explicit OsmParserThread(QObject* parent = nullptr);
    ~OsmParserThread();

    void start(const QString& filePath);

    const QMap<uint64_t, BuildingType_t>& mapBuildings() const { return _mapBuildings; }

    /// Why the last file was not valid. Read it once fileParsed was received.
    QString errorString() const { return _errorString; }

signals:
    void fileParsed(bool isValid);
    void startThread(const QString& filePath);

private:
    void _parseOsmFile(const QString& filePath);

    QMap<uint64_t, BuildingType_t> _mapBuildings;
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
