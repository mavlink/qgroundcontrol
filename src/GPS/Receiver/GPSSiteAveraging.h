#pragma once

#include <chrono>
#include <optional>

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtPositioning/QGeoCoordinate>
#include <QtQmlIntegration/qqmlintegration.h>

#include "GPSReceiverReports.h"

/// Averages the RTK fixed position of a receiver that stands still, to save it as a base site. The site is in the
/// coordinate system of the corrections the receiver takes, and as accurate as their base.
class GPSSiteAveraging : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by GPSReceiver")

    // clang-format off
    Q_PROPERTY(State          state          READ state          NOTIFY changed FINAL)
    Q_PROPERTY(bool           available      READ available      NOTIFY changed FINAL)
    Q_PROPERTY(int            durationSeconds READ durationSeconds NOTIFY changed FINAL)
    Q_PROPERTY(int            elapsedSeconds READ elapsedSeconds NOTIFY changed FINAL)
    Q_PROPERTY(QGeoCoordinate position       READ position       NOTIFY changed FINAL)
    Q_PROPERTY(double         accuracy       READ accuracy       NOTIFY changed FINAL)
    Q_PROPERTY(QString        problem        READ problem        NOTIFY changed FINAL)
    Q_PROPERTY(QString        savedSite      READ savedSite      NOTIFY changed FINAL)
    // clang-format on

public:
    enum class State
    {
        Idle,
        Averaging,
        /// The averaged position can be saved.
        Complete,
    };
    Q_ENUM(State)

    static constexpr int DEFAULT_DURATION_SECONDS = 60;
    /// RTK fixed positions of an antenna that stands still agree within a few centimeters.
    static constexpr double MAXIMUM_DISTANCE_METERS = 0.25;

    explicit GPSSiteAveraging(QObject* parent = nullptr);

    /// Averages for @a durationSeconds from the next report on, starting over. Ignored unless available.
    Q_INVOKABLE void start(int durationSeconds = DEFAULT_DURATION_SECONDS);
    Q_INVOKABLE void cancel();
    /// Adds the averaged position to the saved base sites, replacing one of the same name. The fixed position stays.
    Q_INVOKABLE bool save(const QString& siteName);

    void addReport(const GPSNavigationValues& navigation, quint64 receivedAtUs);
    /// The receiver stopped reporting. A completed average remains.
    void interrupt();
    /// The connection ended.
    void reset();

    State state() const { return _status.state; }

    /// The latest report is an RTK fixed position with the ellipsoid height and accuracy a base site needs.
    bool available() const { return _status.available; }

    /// How long the current average takes, or took.
    int durationSeconds() const { return _status.durationSeconds; }

    int elapsedSeconds() const { return _status.elapsedSeconds; }

    /// The averaged position with its WGS84 ellipsoid height; invalid until complete.
    QGeoCoordinate position() const { return _status.position; }

    /// Mean 3D accuracy the receiver reported, in meters. Averaging does not remove the errors reports share.
    double accuracy() const { return _status.accuracy; }

    /// Why averaging stopped or saving failed.
    QString problem() const { return _status.problem; }

    /// The site this average was saved as.
    QString savedSite() const { return _status.savedSite; }

signals:
    void changed();

private:
    struct Status
    {
        State state = State::Idle;
        bool available = false;
        int durationSeconds = DEFAULT_DURATION_SECONDS;
        int elapsedSeconds = 0;
        QGeoCoordinate position{};
        double accuracy = 0.;
        QString problem{};
        QString savedSite{};
        bool operator==(const Status&) const = default;
    };

    /// Sums of the offsets from the first report, which keep the precision that sums of coordinates would lose.
    struct Samples
    {
        GPSEllipsoidPosition first{};
        quint64 startedAtUs = 0;
        quint64 latestAtUs = 0;
        int count = 0;
        double latitudeOffsets = 0.;
        double longitudeOffsets = 0.;
        double altitudeOffsets = 0.;
        double accuracies = 0.;
    };

    void _addSample(Status& status, const GPSNavigationValues& navigation, quint64 receivedAtUs);
    /// Notifies once, after the whole status is updated.
    void _setStatus(const Status& status);
    static Status _stopped(bool available, const QString& problem = {});

    Status _status;
    std::optional<Samples> _samples;
};
