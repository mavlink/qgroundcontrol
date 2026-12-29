#include "PositionManagerTest.h"

#include <chrono>
#include <memory>
#include <utility>

#include <QtGui/QGuiApplication>
#include <QtPositioning/QGeoSatelliteInfoSource>
#include <QtTest/QSignalSpy>

#include "DeviceSatellites.h"
#include "GPSReceiverReports.h"
#include "GPSSatelliteSummary.h"
#include "GeomagneticField.h"
#include "ManualScheduler.h"
#include "PositionManager.h"
#include "Support/GPSQmlTestHelpers.h"
#include "Support/GPSTestHelpers.h"

using namespace std::chrono_literals;

namespace {

using Kind = PositionManager::SelectedSource;
using Mode = PositionManager::SourceMode;
using Receiver = PositionManager::Receiver;
using Status = PositionManager::SourceStatus;

using GPSTest::PositionSource;

GPSObservation fix(ManualScheduler& scheduler, double latitude = 47, quint64 session = 0)
{
    GPSObservation observation;
    observation.sessionId = session;
    observation.monotonicTimestampUs = scheduler.nowUs();
    observation.position = QGeoPositionInfo(QGeoCoordinate(latitude, 8, 500), QDateTime::currentDateTimeUtc());
    observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 1);
    observation.position.setAttribute(QGeoPositionInfo::VerticalAccuracy, 1);
    observation.position.setAttribute(QGeoPositionInfo::GroundSpeed, 2);
    observation.position.setAttribute(QGeoPositionInfo::Direction, 90);
    return observation;
}

/// Reports the satellites the test publishes.
class SatelliteSource : public QGeoSatelliteInfoSource
{
public:
    SatelliteSource()
        : QGeoSatelliteInfoSource(nullptr)
    {}

    int minimumUpdateInterval() const override { return 50; }

    Error error() const override { return NoError; }

    void startUpdates() override { active = true; }

    void stopUpdates() override { active = false; }

    void requestUpdate(int = 0) override {}

    /// The first @a used satellites are used for the position.
    void publish(const QList<int>& signalStrengths, int used)
    {
        QList<QGeoSatelliteInfo> satellites;
        for (const int strength : signalStrengths) {
            satellites.append(QGeoSatelliteInfo());
            satellites.last().setSignalStrength(strength);
        }
        emit satellitesInViewUpdated(satellites);
        emit satellitesInUseUpdated(satellites.first(used));
    }

    void fail(Error error) { emit errorOccurred(error); }

    bool active = false;
};

}  // namespace

void PositionManagerTest::_selectionStatusMatchesPublication_data()
{
    QTest::addColumn<int>("mode");
    QTest::newRow("receiver-only") << int(Mode::ReceiverOnly);
    QTest::newRow("internal-only") << int(Mode::InternalOnly);
}

void PositionManagerTest::_selectionStatusMatchesPublication()
{
    QFETCH(int, mode);
    ManualScheduler scheduler;
    GPSSourceHealth primary(nullptr, &scheduler);
    PositionSource internal;
    PositionManager service(nullptr, &scheduler);
    auto receiverRegistration = service.registerReceiver(&primary);
    service.setInternalPositionSource(&internal, Status::WaitingForFix);
    service.setConfiguration({.sourceMode = Mode::Automatic});
    primary.updateObservation(fix(scheduler));
    internal.publish(fix(scheduler, 48).position);
    const auto checkPublication = [&]() { QCOMPARE(service.sourceStatus() == Status::Active, service.gcsPosition().isValid()); };
    connect(&service, &PositionManager::selectionChanged, &service, checkPublication);
    connect(&service, &PositionManager::gcsPositionChanged, &service, checkPublication);
    service.setConfiguration({.sourceMode = Mode(mode)});
    QCOMPARE(service.sourceStatus(), Status::WaitingForFix);
    QVERIFY(!service.acceptedObservation());
    QVERIFY(!service.gcsPosition().isValid());
    if (Mode(mode) == Mode::InternalOnly) {
        internal.publish(fix(scheduler).position);
    } else {
        primary.updateObservation(fix(scheduler));
    }
    QCOMPARE(service.sourceStatus(), Status::Active);
    QVERIFY(service.acceptedObservation());
    QSignalSpy reports(&service, &PositionManager::gcsPositionChanged);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(5)));
    QCOMPARE(service.sourceStatus(), Status::Stale);
    QVERIFY(!service.gcsPosition().isValid());
    const QGeoCoordinate lastPosition = fix(scheduler).position.coordinate();
    QCOMPARE(service.gcsMarkerPosition(), lastPosition);
    QCOMPARE(reports.size(), 1);

    service.setConfiguration({.sourceMode = Mode::Automatic});
    QCOMPARE(service.gcsMarkerPosition(), lastPosition);
    // The marker never shows a source that the mode excludes.
    service.setConfiguration({.sourceMode = Mode(mode) == Mode::InternalOnly ? Mode::ReceiverOnly : Mode::InternalOnly});
    QVERIFY(!service.gcsMarkerPosition().isValid());
}

void PositionManagerTest::_automaticRejectionMatchesPublication_data()
{
    QTest::addColumn<bool>("providedHealth");
    QTest::addColumn<Status>("rejected");
    QTest::newRow("provided-inaccurate") << true << Status::InvalidFix;
    QTest::newRow("provided-held") << true << Status::HeldPosition;
    QTest::newRow("provided-expired") << true << Status::Stale;
    QTest::newRow("raw-inaccurate") << false << Status::InvalidFix;
    QTest::newRow("raw-expired") << false << Status::Stale;
}

void PositionManagerTest::_automaticRejectionMatchesPublication()
{
    QFETCH(bool, providedHealth);
    QFETCH(Status, rejected);
    ManualScheduler scheduler;
    PositionSource source;
    GPSSourceHealth health(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    std::unique_ptr<GPSPositionSourceHandle> registration;
    if (providedHealth) {
        registration = service.registerReceiver(&health);
        QVERIFY(registration);
    } else {
        service.setInternalPositionSource(&source, Status::WaitingForFix);
    }
    service.setConfiguration({.sourceMode = Mode::Automatic});
    const auto publish = [&](const GPSObservation& observation) {
        if (providedHealth) {
            health.updateObservation(observation);
        } else {
            source.publish(observation.position);
        }
    };
    publish(fix(scheduler));
    QCOMPARE(service.sourceStatus(), Status::Active);
    QVERIFY(service.gcsPosition().isValid());
    const QGeoCoordinate firstPosition = service.gcsPosition();
    QCOMPARE(service.gcsMarkerPosition(), firstPosition);

    QSignalSpy selections(&service, &PositionManager::selectionChanged);
    QSignalSpy positions(&service, &PositionManager::gcsPositionChanged);
    const auto checkPublication = [&]() {
        const bool active = service.sourceStatus() == Status::Active;
        QCOMPARE(service.gcsPosition().isValid(), active);
        QCOMPARE(service.acceptedObservation().has_value(), active);
    };
    connect(&service, &PositionManager::selectionChanged, &service, checkPublication);
    connect(&service, &PositionManager::gcsPositionChanged, &service, checkPublication);
    if (rejected == Status::Stale) {
        QVERIFY(scheduler.advanceBy(std::chrono::seconds(5)));
    } else {
        auto unusable = fix(scheduler);
        if (rejected == Status::HeldPosition) {
            unusable.fixQuality = GPSFixQuality::Static;
        } else {
            unusable.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 101);
        }
        publish(unusable);
    }
    QCOMPARE(service.sourceStatus(), rejected);
    QCOMPARE(service.selectedSource(), providedHealth ? Kind::Receiver : Kind::Internal);
    QCOMPARE(selections.size(), 1);
    QCOMPARE(positions.size(), 1);
    QVERIFY(!service.gcsPosition().isValid());
    QCOMPARE(service.gcsMarkerPosition(), firstPosition);

    publish(fix(scheduler, 48));
    QCOMPARE(service.sourceStatus(), Status::Active);
    QCOMPARE(service.gcsPosition().latitude(), 48);
    QCOMPARE(service.gcsMarkerPosition(), service.gcsPosition());
    QCOMPARE(selections.size(), 2);
    QCOMPARE(positions.size(), 2);
}

void PositionManagerTest::_sourcesShareAcceptance_data()
{
    QTest::addColumn<bool>("custom");
    QTest::newRow("platform") << false;
    QTest::newRow("custom") << true;
}

void PositionManagerTest::_sourcesShareAcceptance()
{
    QFETCH(bool, custom);
    ManualScheduler scheduler;
    PositionSource source;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&source, Status::WaitingForFix, custom);
    QVERIFY(source.active);
    QCOMPARE(service.selectedSource(), Kind::Internal);
    auto observation = fix(scheduler, 0);
    source.publish(observation.position);
    QCOMPARE(service.gcsPosition(), observation.coordinate());
    QCOMPARE(service.gcsHeading(), observation.heading());
    QVERIFY(service.acceptedObservation());
    QCOMPARE(service._sourceHealth(service.selectedSource())->_observation().altitudeDatum, GPSAltitudeDatum::Unknown);
    // Remote ID still receives the altitude, whose datum it checks.
    const auto remoteId = service.acceptedObservation(GPSObservation::PositionUse::RemoteID);
    QVERIFY(remoteId);
    QCOMPARE(remoteId->position.coordinate(), observation.position.coordinate());
    QCOMPARE(remoteId->altitudeDatum, GPSAltitudeDatum::Unknown);
    QCOMPARE(service.selectedSourceName(), custom ? PositionManager::tr("Plugin positioning") : PositionManager::tr("Internal positioning"));
    observation.position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 101);
    source.publish(observation.position);
    QCOMPARE(service.sourceStatus(), Status::InvalidFix);
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(!service.acceptedObservation());
    source.publish(fix(scheduler).position);
    QVERIFY(service.gcsPosition().isValid());
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(5)));
    QCOMPARE(service.sourceStatus(), Status::Stale);
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(qIsNaN(service.gcsHeading()));
    source.publish(fix(scheduler).position);
    QCOMPARE(service.sourceStatus(), Status::Active);
}

void PositionManagerTest::_deviceAltitudeDatum_data()
{
    QTest::addColumn<GPSAltitudeDatum>("declared");
    QTest::addColumn<bool>("verticalAccuracy");
    QTest::addColumn<GPSAltitudeDatum>("expected");
    QTest::newRow("ellipsoid") << GPSAltitudeDatum::Ellipsoid << true << GPSAltitudeDatum::Ellipsoid;
    QTest::newRow("mean-sea-level") << GPSAltitudeDatum::MeanSeaLevel << true << GPSAltitudeDatum::Ellipsoid;
    QTest::newRow("unverified-altitude") << GPSAltitudeDatum::MeanSeaLevel << false << GPSAltitudeDatum::Unknown;
    QTest::newRow("undeclared") << GPSAltitudeDatum::Unknown << true << GPSAltitudeDatum::Unknown;
}

void PositionManagerTest::_deviceAltitudeDatum()
{
    QFETCH(GPSAltitudeDatum, declared);
    QFETCH(bool, verticalAccuracy);
    QFETCH(GPSAltitudeDatum, expected);
    ManualScheduler scheduler;
    PositionSource source;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&source, Status::WaitingForFix, false, declared);
    auto position = fix(scheduler).position;
    if (!verticalAccuracy) {
        position.removeAttribute(QGeoPositionInfo::VerticalAccuracy);
    }
    source.publish(position);

    const auto remoteId = service.acceptedObservation(GPSObservation::PositionUse::RemoteID);
    QVERIFY(remoteId);
    QCOMPARE(remoteId->altitudeDatum, expected);
}

void PositionManagerTest::_registrationReplacementAndSessions_data()
{
    // The receiver that is the receiver source: the rules of a registration are the same for both.
    QTest::addColumn<Receiver>("receiver");
    QTest::newRow("rtk-receiver") << Receiver::Rtk;
    QTest::newRow("position-receiver") << Receiver::Position;
}

void PositionManagerTest::_registrationReplacementAndSessions()
{
    QFETCH(Receiver, receiver);
    ManualScheduler scheduler;
    PositionManager service(nullptr, &scheduler);
    service.setConfiguration({.receiver = receiver});
    GPSSourceHealth health(nullptr, &scheduler);
    auto first = service.registerReceiver(&health, 11, receiver);
    health.updateObservation(fix(scheduler, 47, 12));
    QVERIFY(!service.gcsPosition().isValid());
    health.updateObservation(fix(scheduler, 47, 11));
    QVERIFY(service.gcsPosition().isValid());
    auto second = service.registerReceiver(&health, 12, receiver);
    auto moved = std::move(first);
    QVERIFY(!first);
    moved.reset();
    QCOMPARE(service._sourceHealth(service.selectedSource()), &health);
    QVERIFY(!service.gcsPosition().isValid());
    health.updateObservation(fix(scheduler, 47, 11));
    QVERIFY(!service.gcsPosition().isValid());
    health.updateObservation(fix(scheduler, 48, 12));
    QCOMPARE(service.gcsPosition().latitude(), 48);
    QCOMPARE(service.acceptedObservation()->sessionId, quint64(12));
    second.reset();
    QVERIFY(!service._sourceHealth(service.selectedSource()));
    health.updateObservation(fix(scheduler, 47, 12));
    QVERIFY(!service.gcsPosition().isValid());
}

void PositionManagerTest::_registrationDuringNotification()
{
    ManualScheduler scheduler;
    GPSSourceHealth first(nullptr, &scheduler);
    GPSSourceHealth second(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    std::unique_ptr<GPSPositionSourceHandle> replacement;
    connect(&service, &PositionManager::selectionChanged, &service, [&] { replacement = service.registerReceiver(&second); }, Qt::SingleShotConnection);

    auto original = service.registerReceiver(&first);
    QVERIFY(replacement);
    original.reset();
    second.updateObservation(fix(scheduler));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QVERIFY(service.gcsPosition().isValid());
    replacement.reset();
    QCOMPARE(service.selectedSource(), Kind::None);
}

void PositionManagerTest::_automaticFailoverAndRecovery()
{
    ManualScheduler scheduler;
    GPSSourceHealth primary(nullptr, &scheduler);
    PositionSource internal;
    primary.setFreshnessTimeout(1000ms);
    PositionManager service(nullptr, &scheduler);
    auto receiverRegistration = service.registerReceiver(&primary);
    service.setInternalPositionSource(&internal, Status::WaitingForFix);
    service._sourceHealth(Kind::Internal)->setFreshnessTimeout(60000ms);
    primary.updateObservation(fix(scheduler));
    internal.publish(fix(scheduler, 48).position);
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    primary.invalidatePosition();
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QCOMPARE(service.gcsPosition().latitude(), 48);
    primary.setFreshnessTimeout(60000ms);
    primary.updateObservation(fix(scheduler));
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(2)));
    primary.invalidatePosition();
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(4)));
    QCOMPARE(service.selectedSource(), Kind::Internal);
    primary.updateObservation(fix(scheduler));
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(4999)));
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    service.setConfiguration({.sourceMode = Mode::InternalOnly});
    internal.publish(fix(scheduler, 48).position);
    receiverRegistration.reset();
    QCOMPARE(service.gcsPosition().latitude(), 48);
    QCOMPARE(service.selectedSource(), Kind::Internal);
}

void PositionManagerTest::_deviceSelectionIgnoresReceiverChanges()
{
    ManualScheduler scheduler;
    PositionSource device;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    service.setConfiguration({.sourceMode = Mode::InternalOnly});
    service._sourceHealth(Kind::Internal)->setFreshnessTimeout(2s);
    const auto position = fix(scheduler).position;
    device.publish(position);
    QSignalSpy selections(&service, &PositionManager::selectionChanged);
    QSignalSpy positions(&service, &PositionManager::gcsPositionChanged);
    QSignalSpy markers(&service, &PositionManager::gcsMarkerPositionChanged);
    QVERIFY(scheduler.advanceBy(1s));
    for (const auto receiver : {Receiver::Position, Receiver::Rtk}) {
        service.setConfiguration({.sourceMode = Mode::InternalOnly, .receiver = receiver});
        QCOMPARE(service.configuration().receiver, receiver);
        QCOMPARE(service.sourceStatus(), Status::Active);
        QVERIFY(service.acceptedObservation());
        QCOMPARE(service.gcsPosition(), position.coordinate());
        QCOMPARE(service.gcsMarkerPosition(), position.coordinate());
        QCOMPARE(service.gcsHeading(), 90);
        QCOMPARE(service.gcsPositionHorizontalAccuracy(), 1);
    }
    QVERIFY(selections.isEmpty());
    QVERIFY(positions.isEmpty());
    QVERIFY(markers.isEmpty());
    QVERIFY(scheduler.advanceBy(1001ms));
    QCOMPARE(service.sourceStatus(), Status::Stale);
    QVERIFY(!service.acceptedObservation());
    QCOMPARE(service.gcsMarkerPosition(), position.coordinate());
}

void PositionManagerTest::_deviceFallbackStatus()
{
    ManualScheduler scheduler;
    PositionSource device;
    GPSSourceHealth position(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    service._sourceHealth(Kind::Internal)->setFreshnessTimeout(10s);
    position.setFreshnessTimeout(10s);
    device.publish(fix(scheduler).position);
    const QString active = service.sourceStatusText();
    QSignalSpy selections(&service, &PositionManager::selectionChanged);
    service.setConfiguration({.receiver = Receiver::Position});
    const QString fallback = service.sourceStatusText();
    QVERIFY(fallback.contains(QStringLiteral("position receiver")));
    QCOMPARE(selections.size(), 1);
    auto registration = service.registerReceiver(&position, 0, Receiver::Position);
    position.updateObservation(fix(scheduler, 49));
    QCOMPARE(service.sourceStatusText(), fallback);
    QVERIFY(scheduler.advanceBy(PositionManager::RECOVERY_DELAY));
    QCOMPARE(service.sourceStatusText(), active);
    position.invalidatePosition();
    QCOMPARE(service.sourceStatusText(), fallback);
    QCOMPARE(selections.size(), 3);
    auto held = fix(scheduler, 49);
    held.fixQuality = GPSFixQuality::Static;
    position.updateObservation(held);
    QVERIFY(service.sourceStatusText().contains(QStringLiteral("set up as a base")));
    QCOMPARE(service.gcsPosition().latitude(), 47);
    QCOMPARE(selections.size(), 4);
    service.setConfiguration({.sourceMode = Mode::InternalOnly, .receiver = Receiver::Position});
    device.publish(fix(scheduler).position);
    QCOMPARE(service.sourceStatusText(), active);
}

void PositionManagerTest::_positionReceiverIsTheOnlyReceiverSource_data()
{
    QTest::addColumn<Mode>("mode");
    QTest::addColumn<bool>("device");
    // The latitude published while the position receiver is set up and has no position; none is NaN. The RTK
    // receiver reports 47 all along, the device 48 and the position receiver 49.
    QTest::addColumn<double>("silent");
    QTest::newRow("automatic-with-device") << Mode::Automatic << true << 48.0;
    QTest::newRow("automatic-without-device") << Mode::Automatic << false << qQNaN();
    QTest::newRow("receiver-only") << Mode::ReceiverOnly << true << qQNaN();
}

void PositionManagerTest::_positionReceiverIsTheOnlyReceiverSource()
{
    QFETCH(Mode, mode);
    QFETCH(bool, device);
    QFETCH(double, silent);
    ManualScheduler scheduler;
    GPSSourceHealth rtk(nullptr, &scheduler);
    GPSSourceHealth position(nullptr, &scheduler);
    PositionSource internal;
    PositionManager service(nullptr, &scheduler);
    // Only the events of the test end a position, not the time its recovery delays take.
    rtk.setFreshnessTimeout(60000ms);
    position.setFreshnessTimeout(60000ms);
    if (device) {
        service.setInternalPositionSource(&internal, Status::WaitingForFix);
        service._sourceHealth(Kind::Internal)->setFreshnessTimeout(60000ms);
    }
    auto rtkRegistration = service.registerReceiver(&rtk);
    service.setConfiguration({.sourceMode = mode});
    const auto report = [&]() {
        rtk.updateObservation(fix(scheduler, 47));
        if (device && internal.active) {
            internal.publish(fix(scheduler, 48).position);
        }
    };
    const auto latitude = [&service]() {
        const auto accepted = service.acceptedObservation();
        // What is published and what consumers are given are the same position, or none.
        return accepted && service.gcsPosition() == accepted->coordinate() ? service.gcsPosition().latitude() : qQNaN();
    };
    // A receiver that returns while the device works takes over once it has stayed usable for the recovery delay.
    const auto recover = [&]() {
        if (mode == Mode::Automatic && device) {
            QVERIFY(scheduler.advanceBy(PositionManager::RECOVERY_DELAY));
        }
    };

    // Without a position receiver the RTK receiver is the receiver source, as it always was.
    report();
    QCOMPARE(latitude(), 47.0);
    QCOMPARE(service.selectedSourceName(), PositionManager::tr("GNSS receiver"));

    // A position receiver is set up and not connected: the RTK receiver's position is withdrawn.
    service.setConfiguration({.sourceMode = mode, .receiver = Receiver::Position});
    report();
    QCOMPARE(latitude(), silent);
    QCOMPARE(service.selectedSource(), qIsNaN(silent) ? Kind::None : Kind::Internal);

    // It connects and has no position yet.
    auto positionRegistration = service.registerReceiver(&position, 0, Receiver::Position);
    report();
    QCOMPARE(latitude(), silent);

    // Its position is the ground station's, and what the RTK receiver reports meanwhile is not published.
    position.updateObservation(fix(scheduler, 49));
    recover();
    QCOMPARE(latitude(), 49.0);
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QCOMPARE(service.selectedSourceName(), PositionManager::tr("Position receiver"));
    QSignalSpy positions(&service, &PositionManager::gcsPositionChanged);
    report();
    QCOMPARE(latitude(), 49.0);
    QVERIFY(positions.isEmpty());

    // It loses its fix, and then its connection.
    position.invalidatePosition();
    report();
    QCOMPARE(latitude(), silent);
    position.updateObservation(fix(scheduler, 49));
    recover();
    QCOMPARE(latitude(), 49.0);
    positionRegistration.reset();
    report();
    QCOMPARE(latitude(), silent);

    // The end of the RTK receiver's registration does not end the position receiver's.
    positionRegistration = service.registerReceiver(&position, 0, Receiver::Position);
    position.updateObservation(fix(scheduler, 49));
    recover();
    rtkRegistration.reset();
    QCOMPARE(latitude(), 49.0);

    // Without a position receiver again, the RTK receiver is the receiver source once more.
    rtkRegistration = service.registerReceiver(&rtk);
    service.setConfiguration({.sourceMode = mode});
    report();
    recover();
    QCOMPARE(latitude(), 47.0);
    QCOMPARE(service.selectedSourceName(), PositionManager::tr("GNSS receiver"));
}

void PositionManagerTest::_sourceAndHealthLifetime()
{
    ManualScheduler scheduler;
    auto platform = std::make_unique<PositionSource>();
    auto health = std::make_unique<GPSSourceHealth>(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(platform.get(), Status::WaitingForFix);
    auto registration = service.registerReceiver(health.get());
    health->updateObservation(fix(scheduler));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QVERIFY(service.gcsPosition().isValid());
    // A lost producer retires its role; nothing falls back to another object.
    health.reset();
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QVERIFY(!service.gcsPosition().isValid());
    platform->publish(fix(scheduler).position);
    QVERIFY(service.gcsPosition().isValid());
    // A lost backend retires its role the same way.
    platform.reset();
    QCOMPARE(service.selectedSource(), Kind::None);
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(!service.acceptedObservation());
}

void PositionManagerTest::_standbyReportsDoNotRepublish()
{
    ManualScheduler scheduler;
    GPSSourceHealth primary(nullptr, &scheduler);
    PositionSource internal;
    primary.setFreshnessTimeout(60000ms);
    PositionManager service(nullptr, &scheduler);
    auto receiverRegistration = service.registerReceiver(&primary);
    service.setInternalPositionSource(&internal, Status::WaitingForFix);
    service._sourceHealth(Kind::Internal)->setFreshnessTimeout(60000ms);
    service.setConfiguration({.sourceMode = Mode::Automatic});
    primary.updateObservation(fix(scheduler));
    QSignalSpy coordinates(&service, &PositionManager::gcsPositionChanged);
    internal.publish(fix(scheduler, 48).position);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(1)));
    internal.publish(fix(scheduler, 49).position);
    QCOMPARE(coordinates.size(), 0);

    primary.updateObservation(fix(scheduler));
    QCOMPARE(coordinates.size(), 0);
    QCOMPARE(service.acceptedObservation()->monotonicTimestampUs, scheduler.nowUs());
    primary.invalidatePosition();
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QCOMPARE(service.gcsPosition().latitude(), 49);
    coordinates.clear();

    primary.updateObservation(fix(scheduler));
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(4999)));
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QVERIFY(coordinates.isEmpty());
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(1)));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QCOMPARE(coordinates.size(), 1);
    QCOMPARE(coordinates.last().first().value<QGeoCoordinate>().latitude(), 47);
}

void PositionManagerTest::_scopedSourceRestoresSelection()
{
    ManualScheduler scheduler;
    PositionManager service(nullptr, &scheduler);
    PositionSource device;
    GPSSourceHealth receiver(nullptr, &scheduler);
    service.setConfiguration({.receiver = Receiver::Position});
    {
        const GPSTest::ScopedPositionSource internal(service, device);
        device.publish(fix(scheduler).position);
        QCOMPARE(service.selectedSource(), Kind::Internal);
        for (const Receiver role : {Receiver::Rtk, Receiver::Position}) {
            QCOMPARE(service.configuration().receiver, Receiver::Position);
            const GPSTest::ScopedPositionSource external(service, receiver, 7, role);
            QCOMPARE(service.configuration().receiver, role);
            receiver.updateObservation(fix(scheduler, 48, 7));
            QCOMPARE(service.gcsPosition().latitude(), 48);
        }
        QCOMPARE(service.configuration().receiver, Receiver::Position);
        QCOMPARE(service.configuration().sourceMode, Mode::InternalOnly);
        QVERIFY(device.active);
        QVERIFY(!service.gcsPosition().isValid());
    }
    QCOMPARE(service.configuration().sourceMode, Mode::Automatic);
    QCOMPARE(service.selectedSource(), Kind::None);
    QVERIFY(!device.active);
}

void PositionManagerTest::_consumerMaximumAge()
{
    // How a consumer's age limit combines with source freshness is GPSSourceHealthTest::_maximumAge's; the manager
    // measures the age on the source's clock rather than its own.
    using Use = GPSObservation::PositionUse;
    ManualScheduler serviceClock;
    ManualScheduler sourceClock;
    QVERIFY(sourceClock.advanceBy(1h));
    GPSSourceHealth health(nullptr, &sourceClock);
    health.setFreshnessTimeout(10000ms);
    PositionManager service(nullptr, &serviceClock);
    auto registration = service.registerReceiver(&health, 7);
    const auto observation = fix(sourceClock, 47, 7);
    health.updateObservation(observation);
    QVERIFY(serviceClock.advanceBy(24h));
    QVERIFY(sourceClock.advanceBy(4999ms));
    const auto accepted = service.acceptedObservation(Use::RemoteID, 5000ms);
    QVERIFY(accepted);
    QCOMPARE(accepted->monotonicTimestampUs, observation.monotonicTimestampUs);
    QVERIFY(sourceClock.advanceBy(1ms));
    QVERIFY(!service.acceptedObservation(Use::RemoteID, 5000ms));
    QVERIFY(service.acceptedObservation(Use::RemoteID));
}

void PositionManagerTest::_policySelectionGates()
{
    using Use = GPSObservation::PositionUse;
    ManualScheduler scheduler;
    GPSSourceHealth firstHealth(nullptr, &scheduler);
    GPSSourceHealth replacementHealth(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    service.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    auto oldRegistration = service.registerReceiver(&firstHealth, 1);
    firstHealth.updateObservation(fix(scheduler, 47, 1));
    replacementHealth.updateObservation(fix(scheduler, 48, 2));
    auto registration = service.registerReceiver(&replacementHealth, 2);
    oldRegistration.reset();
    firstHealth.updateObservation(fix(scheduler, 49, 1));
    replacementHealth.setFreshnessTimeout(10000ms);
    for (const auto use : {Use::GroundStation, Use::Motion, Use::RemoteID, Use::Gga}) {
        QVERIFY(!service.acceptedObservation(use));
    }
    replacementHealth.updateObservation(fix(scheduler, 48, 1));
    QVERIFY(!service.acceptedObservation(Use::Motion));
    QVERIFY(!service.acceptedObservation(Use::Gga));
    replacementHealth.updateObservation(fix(scheduler, 48, 2));
    for (const auto use : {Use::GroundStation, Use::Motion, Use::RemoteID, Use::Gga}) {
        const auto accepted = service.acceptedObservation(use);
        QVERIFY(accepted);
        QCOMPARE(accepted->position.coordinate().latitude(), 48);
        QCOMPARE(accepted->sessionId, quint64(2));
    }
    registration.reset();
    QVERIFY(!service.acceptedObservation(Use::RemoteID));
    QVERIFY(!service.acceptedObservation(Use::Gga));
}

void PositionManagerTest::_backendStatus()
{
    ManualScheduler scheduler;
    PositionSource platform;
    PositionManager service(nullptr, &scheduler);
    service._setInternalPositionStatus(Status::PermissionRequired);
    QCOMPARE(service.sourceStatus(), Status::PermissionRequired);
    service.setInternalPositionSource(&platform, Status::WaitingForFix);
    platform.publish(fix(scheduler).position);
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(5)));
    QCOMPARE(service.sourceStatus(), Status::Stale);
    QVERIFY(service.gcsMarkerPosition().isValid());
    for (const auto use : {GPSObservation::PositionUse::Motion, GPSObservation::PositionUse::RemoteID, GPSObservation::PositionUse::Gga}) {
        QVERIFY(!service.acceptedObservation(use));
    }
    platform.fail(QGeoPositionInfoSource::AccessError);
    QCOMPARE(service.gcsPositioningError(), QGeoPositionInfoSource::AccessError);
    QCOMPARE(service.sourceStatus(), Status::PermissionDenied);
    QVERIFY(!service.gcsMarkerPosition().isValid());
    platform.publish(fix(scheduler).position);
    QCOMPARE(service.sourceStatus(), Status::Active);
    platform.fail(QGeoPositionInfoSource::ClosedError);
    QCOMPARE(service.sourceStatus(), Status::BackendUnavailable);
    QCOMPARE(service.gcsPositioningError(), QGeoPositionInfoSource::ClosedError);
    PositionSource custom;
    service.setInternalPositionSource(&platform, Status::WaitingForFix);
    QSignalSpy selection(&service, &PositionManager::selectionChanged);
    service.setInternalPositionSource(&custom, Status::WaitingForFix, true);
    QVERIFY(!selection.isEmpty());
    QCOMPARE(service.selectedSourceName(), PositionManager::tr("Plugin positioning"));
}

void PositionManagerTest::_backendTimeoutPreservesFreshness_data()
{
    QTest::addColumn<bool>("hasFix");
    QTest::newRow("before-fix") << false;
    QTest::newRow("fresh-fix") << true;
}

void PositionManagerTest::_backendTimeoutPreservesFreshness()
{
    QFETCH(bool, hasFix);
    ManualScheduler scheduler;
    PositionSource source;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&source, Status::WaitingForFix);
    if (hasFix) {
        source.publish(fix(scheduler).position);
    }
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(2)));
    QSignalSpy positions(&service, &PositionManager::gcsPositionChanged);
    source.fail(QGeoPositionInfoSource::UpdateTimeoutError);
    QCOMPARE(service.gcsPositioningError(), QGeoPositionInfoSource::UpdateTimeoutError);
    QCOMPARE(service.sourceStatus(), hasFix ? Status::Active : Status::WaitingForFix);
    QCOMPARE(service.gcsPosition().isValid(), hasFix);
    QVERIFY(positions.isEmpty());
    QVERIFY(scheduler.advanceBy(std::chrono::seconds(3)));
    QCOMPARE(service.sourceStatus(), hasFix ? Status::Stale : Status::WaitingForFix);
    QVERIFY(!service.gcsPosition().isValid());
    source.publish(fix(scheduler).position);
    QCOMPARE(service.sourceStatus(), Status::Active);
    QCOMPARE(service.gcsPositioningError(), QGeoPositionInfoSource::NoError);
}

void PositionManagerTest::_deviceRunsUnlessReceiverOnly()
{
    ManualScheduler scheduler;
    PositionSource source;
    PositionManager service(nullptr, &scheduler);
    service.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    service.setInternalPositionSource(&source, Status::WaitingForFix);
    QVERIFY(!source.active);
    QCOMPARE(service.selectedSource(), Kind::None);
    service.setConfiguration({.sourceMode = Mode::Automatic});
    QVERIFY(source.active);
    source.publish(fix(scheduler).position);
    auto* const health = service._sourceHealth(Kind::Internal);
    QVERIFY(health->acceptedObservation());
    // Stopping the device discards its fix, and a report delivered after the stop is ignored.
    service.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    QCOMPARE(service.configuration().sourceMode, Mode::ReceiverOnly);
    QVERIFY(!source.active);
    QCOMPARE(service.selectedSource(), Kind::None);
    QCOMPARE(health->state(), GPSSourceHealth::State::NoData);
    source.publish(fix(scheduler).position);
    QCOMPARE(health->state(), GPSSourceHealth::State::NoData);
    QVERIFY(!health->acceptedObservation());
    service.setConfiguration({.sourceMode = Mode::InternalOnly});
    QVERIFY(source.active);
    QCOMPARE(service.selectedSource(), Kind::Internal);
    QVERIFY(!service.acceptedObservation());
    source.publish(fix(scheduler, 48).position);
    QCOMPARE(service.acceptedObservation()->position.coordinate().latitude(), 48);
    // A restarted source may resend the fix from before the stop, which is not current.
    source.lastKnown = fix(scheduler, 48).position;
    service.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    service.setConfiguration({.sourceMode = Mode::InternalOnly});
    source.publish(source.lastKnown);
    QVERIFY(!service.acceptedObservation());
    source.publish(fix(scheduler, 49).position);
    QCOMPARE(service.acceptedObservation()->position.coordinate().latitude(), 49);
}

void PositionManagerTest::_producerLoss_data()
{
    QTest::addColumn<Mode>("mode");
    QTest::newRow("automatic") << Mode::Automatic;
    QTest::newRow("receiver-only") << Mode::ReceiverOnly;
}

void PositionManagerTest::_producerLoss()
{
    QFETCH(Mode, mode);
    ManualScheduler scheduler;
    auto health = std::make_unique<GPSSourceHealth>(nullptr, &scheduler);
    GPSSourceHealth replacement(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    auto registration = service.registerReceiver(health.get());
    service.setConfiguration({.sourceMode = mode});
    health->updateObservation(fix(scheduler));
    QVERIFY(service.gcsPosition().isValid());
    // Losing the producer retires its role. Only the map marker stays.
    const QGeoCoordinate lastPosition = service.gcsPosition();
    health.reset();
    QCOMPARE(service.selectedSource(), Kind::None);
    QCOMPARE(service.gcsMarkerPosition(), lastPosition);
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(!service.acceptedObservation());
    auto next = service.registerReceiver(&replacement);
    QVERIFY(next);
    replacement.updateObservation(fix(scheduler, 48));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QVERIFY(service.acceptedObservation());
    QCOMPARE(service.gcsPosition().latitude(), 48);
    // The superseded registration cannot retire its replacement.
    registration.reset();
    QCOMPARE(service._sourceHealth(Kind::Receiver), &replacement);
    next.reset();
    QVERIFY(!service._sourceHealth(Kind::Receiver));
    // The marker does not belong to another receiver.
    QCOMPARE(service.gcsMarkerPosition().latitude(), 48);
    service.setConfiguration({.sourceMode = mode, .receiver = Receiver::Position});
    QVERIFY(!service.gcsMarkerPosition().isValid());
}

void PositionManagerTest::_accuracyNotifiesOnlyChanges()
{
    ManualScheduler scheduler;
    PositionSource source;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&source, Status::WaitingForFix);
    QSignalSpy accuracy(&service, &PositionManager::gcsPositionHorizontalAccuracyChanged);
    auto position = fix(scheduler).position;
    source.publish(position);
    QCOMPARE(accuracy.size(), 1);
    source.publish(position);
    QCOMPARE(accuracy.size(), 1);
    position.setAttribute(QGeoPositionInfo::HorizontalAccuracy, 2);
    source.publish(position);
    QCOMPARE(accuracy.size(), 2);
    QCOMPARE(accuracy.last().first().toDouble(), 2);
    position.removeAttribute(QGeoPositionInfo::HorizontalAccuracy);
    source.publish(position);
    QCOMPARE(accuracy.size(), 3);
    QVERIFY(qIsInf(accuracy.last().first().toDouble()));
    source.publish(position);
    QCOMPARE(accuracy.size(), 3);
}

void PositionManagerTest::_destructionStopsDevice()
{
    ManualScheduler scheduler;
    PositionSource source;
    GPSSourceHealth receiver(nullptr, &scheduler);
    auto service = std::make_unique<PositionManager>(nullptr, &scheduler);
    auto registration = service->registerReceiver(&receiver);
    service->setInternalPositionSource(&source, Status::WaitingForFix);
    receiver.updateObservation(fix(scheduler, 48));
    source.publish(fix(scheduler).position);
    QCOMPARE(service->selectedSource(), Kind::Receiver);
    QVERIFY(source.active);
    int notifications = 0;
    connect(service.get(), &PositionManager::selectionChanged, this, [&]() { ++notifications; });
    connect(service.get(), &PositionManager::gcsPositionChanged, this, [&]() { ++notifications; });
    service.reset();
    QVERIFY(!source.active);
    QCOMPARE(notifications, 0);
    // The surviving producer and registration no longer reach the destroyed service.
    receiver.updateObservation(fix(scheduler));
    registration.reset();
}

void PositionManagerTest::_compassHeading()
{
    ManualScheduler scheduler;
    PositionSource device;
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    auto moving = fix(scheduler).position;
    const auto earth = geomagneticField(moving.coordinate(), QDateTime::currentDateTimeUtc());
    QVERIFY(earth && earth->declination > 1);
    service.setCompassReading(359, earth->strength);
    QVERIFY(qIsNaN(service.gcsHeading()));

    // Course over ground wins while the device moves.
    device.publish(moving);
    QCOMPARE(service.gcsHeading(), 90);

    QSignalSpy headings(&service, &PositionManager::gcsHeadingChanged);
    auto still = moving;
    still.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
    device.publish(still);
    QCOMPARE_LT(qAbs(service.gcsHeading() - (earth->declination - 1)), 0.001);
    QCOMPARE(headings.size(), 1);

    // A still device can stop reporting its position, which leaves the map marker.
    QVERIFY(scheduler.advanceBy(5s));
    QCOMPARE(service.sourceStatus(), Status::Stale);
    service.setCompassReading(100, earth->strength);
    QCOMPARE_LT(qAbs(service.gcsHeading() - (earth->declination + 100)), 0.001);
    service.setCompassReading(100, {.horizontal = earth->strength.horizontal * 1.5, .down = earth->strength.down});
    QVERIFY(qIsNaN(service.gcsHeading()));
    service.setCompassReading(qQNaN(), earth->strength);
    QVERIFY(qIsNaN(service.gcsHeading()));

    device.publish(moving);
    QCOMPARE(service.gcsHeading(), 90);
}

void PositionManagerTest::_antennaHeading()
{
    using Source = PositionManager::HeadingSource;
    ManualScheduler scheduler;
    GPSSourceHealth receiver(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    PositionManager::Configuration configuration{.sourceMode = Mode::ReceiverOnly};
    service.setConfiguration(configuration);
    const auto registration = service.registerReceiver(&receiver);
    auto observation = fix(scheduler);
    const auto earth = geomagneticField(observation.position.coordinate(), QDateTime::currentDateTimeUtc());
    QVERIFY(earth);
    service.setCompassReading(100, earth->strength);
    QCOMPARE(service.gcsHeadingSource(), Source::None);

    // The antennas win over the course and the compass, and standing still changes nothing.
    observation.antennaHeadingDegrees = 350;
    receiver.updateObservation(observation);
    QCOMPARE(service.gcsHeading(), 350);
    QCOMPARE(service.gcsHeadingSource(), Source::Antennas);
    observation.position.setAttribute(QGeoPositionInfo::GroundSpeed, 0);
    receiver.updateObservation(observation);
    QCOMPARE(service.gcsHeading(), 350);

    // An offset applies at once and keeps the position.
    QSignalSpy headings(&service, &PositionManager::gcsHeadingChanged);
    configuration.headingOffsetDegrees = 20;
    service.setConfiguration(configuration);
    QCOMPARE(service.gcsHeading(), 10);
    configuration.headingOffsetDegrees = -180;
    service.setConfiguration(configuration);
    QCOMPARE(service.gcsHeading(), 170);
    QCOMPARE(headings.size(), 2);
    QVERIFY(service.gcsPosition().isValid());

    // Follow Me still gets the course.
    observation.position.setAttribute(QGeoPositionInfo::GroundSpeed, 2);
    receiver.updateObservation(observation);
    const auto motion = service.acceptedObservation(GPSObservation::PositionUse::Motion);
    QVERIFY(motion);
    QCOMPARE(motion->position.attribute(QGeoPositionInfo::Direction), 90);

    // Without the antennas' heading, neither the course nor the compass takes the offset.
    observation.antennaHeadingDegrees.reset();
    receiver.updateObservation(observation);
    QCOMPARE(service.gcsHeading(), 90);
    QCOMPARE(service.gcsHeadingSource(), Source::Course);
    QVERIFY(scheduler.advanceBy(5s));
    QCOMPARE_LT(qAbs(service.gcsHeading() - (earth->declination + 100)), 0.001);
    QCOMPARE(service.gcsHeadingSource(), Source::Compass);
}

void PositionManagerTest::_lastKnownPosition_data()
{
    QTest::addColumn<std::chrono::minutes>("age");
    QTest::addColumn<bool>("shown");
    QTest::newRow("recent") << 30min << true;
    QTest::newRow("old") << 90min << false;
}

void PositionManagerTest::_lastKnownPosition()
{
    QFETCH(std::chrono::minutes, age);
    QFETCH(bool, shown);
    ManualScheduler scheduler;
    PositionSource device;
    device.lastKnown = QGeoPositionInfo(QGeoCoordinate(46, 7, 400), QDateTime::currentDateTimeUtc().addDuration(-age));
    PositionManager service(nullptr, &scheduler);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    // It only places the map marker.
    QCOMPARE(service.gcsMarkerPosition(), shown ? QGeoCoordinate(46, 7) : QGeoCoordinate());
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(!service.acceptedObservation());
    QCOMPARE(service.sourceStatus(), Status::WaitingForFix);
    // GeoClue resends it once started.
    device.publish(device.lastKnown);
    QCOMPARE(service.gcsMarkerPosition(), shown ? QGeoCoordinate(46, 7) : QGeoCoordinate());
    QCOMPARE(service.sourceStatus(), Status::WaitingForFix);
    // It expires at the same age while no fix arrives; a position published since then does not.
    QVERIFY(scheduler.advanceBy(31min));
    QVERIFY(!service.gcsMarkerPosition().isValid());
    device.publish(fix(scheduler).position);
    QCOMPARE(service.gcsMarkerPosition(), service.gcsPosition());
    QVERIFY(scheduler.advanceBy(61min));
    QVERIFY(!service.gcsPosition().isValid());
    QVERIFY(service.gcsMarkerPosition().isValid());
    device.fail(QGeoPositionInfoSource::ClosedError);
    QVERIFY(!service.gcsMarkerPosition().isValid());
}

void PositionManagerTest::_permissionGrantedLater()
{
    ManualScheduler scheduler;
    PositionManager manager(nullptr, &scheduler);
    manager.setConfiguration({.sourceMode = Mode::InternalOnly});
    PositionSource* platformSource = nullptr;
    manager.setPlatformSourceFactory([&](QObject* parent) {
        platformSource = new PositionSource;
        platformSource->setParent(parent);
        return platformSource;
    });
    auto precise = Qt::PermissionStatus::Denied;
    auto approximate = Qt::PermissionStatus::Denied;
    manager._permissionStatus = [&](QLocationPermission::Accuracy accuracy) { return accuracy == QLocationPermission::Precise ? precise : approximate; };
    manager.init();
    QCOMPARE(manager.sourceStatus(), Status::PermissionDenied);

    const auto activate = [] { emit qGuiApp->applicationStateChanged(Qt::ApplicationActive); };
    approximate = Qt::PermissionStatus::Granted;
    activate();
    QCOMPARE(manager.sourceStatus(), Status::PreciseLocationDenied);
    QVERIFY(!platformSource);

    precise = Qt::PermissionStatus::Granted;
    activate();
    QCOMPARE(manager.sourceStatus(), Status::WaitingForFix);
    QVERIFY(platformSource && platformSource->active);
    activate();
    QCOMPARE(platformSource->starts, 1);

    // Core Location reports a denial through the source, and Windows reports location switched off as an unknown
    // error. The source then has to be started again.
    const PositionSource* const source = platformSource;
    for (const auto& [error, status] :
         {std::pair(QGeoPositionInfoSource::AccessError, Status::PermissionDenied), std::pair(QGeoPositionInfoSource::UnknownSourceError, Status::BackendUnavailable)}) {
        const int starts = platformSource->starts;
        platformSource->fail(error);
        QCOMPARE(manager.sourceStatus(), status);
        activate();
        QCOMPARE(manager.sourceStatus(), Status::WaitingForFix);
        QCOMPARE(platformSource, source);
        QCOMPARE(platformSource->starts, starts + 1);
    }
}

void PositionManagerTest::_satellites_data()
{
    QTest::addColumn<std::optional<int>>("inView");
    QTest::addColumn<std::optional<int>>("used");
    QTest::addColumn<QList<int>>("signalStrengths");
    QTest::addColumn<QString>("text");
    using Count = std::optional<int>;
    QTest::newRow("unknown") << Count() << Count() << QList<int>{} << QString();
    QTest::newRow("none") << Count(0) << Count(0) << QList<int>{} << QStringLiteral("None in view");
    QTest::newRow("weak") << Count(5) << Count(0) << QList<int>{40, 30, 25, 24, 0} << QStringLiteral("0 used, 5 in view; weak signal");
    QTest::newRow("acquiring") << Count(4) << Count(0) << QList<int>{40, 30, 25, 25} << QStringLiteral("0 used, 4 in view");
    QTest::newRow("weak-but-used") << Count(5) << Count(4) << QList<int>{20, 20, 20, 20, 20} << QStringLiteral("4 used, 5 in view");
    QTest::newRow("signals-unavailable") << Count(5) << Count(0) << QList<int>{0, 0, 0, 0, 0} << QStringLiteral("0 used, 5 in view");
    QTest::newRow("use-unknown") << Count(5) << Count() << QList<int>{} << QStringLiteral("5 in view");
    QTest::newRow("view-unknown") << Count() << Count(7) << QList<int>{} << QStringLiteral("7 used");
}

void PositionManagerTest::_satellites()
{
    QFETCH(std::optional<int>, inView);
    QFETCH(std::optional<int>, used);
    QFETCH(QList<int>, signalStrengths);
    GPSSatelliteReport report{.inView = inView, .used = used};
    for (const int strength : signalStrengths) {
        report.satellites.append(GPSSatellite{.signalDbHz = static_cast<uint8_t>(strength)});
    }
    QTEST(GPSSatelliteSummary::fromReport(report).text(), "text");
}

void PositionManagerTest::_satellitesFollowDevice()
{
    ManualScheduler scheduler;
    PositionSource device;
    SatelliteSource satellites;
    GPSSourceHealth receiver(nullptr, &scheduler);
    PositionManager service(nullptr, &scheduler);
    QSignalSpy changes(&service, &PositionManager::satellitesTextChanged);
    service._deviceSatellites->setSource(&satellites);
    QVERIFY(!satellites.active);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    QVERIFY(satellites.active);
    QVERIFY(service.satellitesText().isEmpty());
    satellites.publish({30, 30}, 0);
    const QString text = QStringLiteral("0 used, 2 in view; weak signal");
    QCOMPARE(service.satellitesText(), text);
    changes.clear();
    QVERIFY(scheduler.advanceBy(DeviceSatellites::REPORT_TIMEOUT / 2));
    satellites.publish({30, 30}, 0);
    QVERIFY(scheduler.advanceBy(DeviceSatellites::REPORT_TIMEOUT / 2));
    QCOMPARE(service.satellitesText(), text);
    QCOMPARE(changes.size(), 0);

    // Location was switched off.
    satellites.fail(QGeoSatelliteInfoSource::ClosedError);
    QVERIFY(service.satellitesText().isEmpty());
    QCOMPARE(changes.size(), 1);
    satellites.publish({30, 30}, 0);
    QCOMPARE(service.satellitesText(), text);

    // Unlike a receiver, the device reports zero for a satellite it does not receive.
    satellites.publish({0, 0}, 0);
    QCOMPARE(service.satellitesText(), text);

    // A selected receiver shows its own.
    changes.clear();
    auto registration = service.registerReceiver(&receiver);
    receiver.updateObservation(fix(scheduler));
    QCOMPARE(service.selectedSource(), Kind::Receiver);
    QVERIFY(service.satellitesText().isEmpty());
    QCOMPARE(changes.size(), 1);
    QVERIFY(satellites.active);
    satellites.publish({30}, 0);
    QCOMPARE(changes.size(), 1);
    receiver.updateSatellites({.inView = 14, .used = 9});
    QCOMPARE(service.satellitesText(), QStringLiteral("9 used, 14 in view"));
    QCOMPARE(changes.size(), 2);

    service.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    QVERIFY(!satellites.active);
    satellites.publish({30, 30}, 0);
    service.setConfiguration({.sourceMode = Mode::InternalOnly});
    QVERIFY(satellites.active);
    QVERIFY(service.satellitesText().isEmpty());
}

void PositionManagerTest::_deviceFixQuality_data()
{
    QTest::addColumn<int>("satellitesUsed");
    QTest::addColumn<bool>("altitude");
    QTest::addColumn<std::chrono::milliseconds>("age");
    QTest::addColumn<bool>("satelliteFix");
    QTest::newRow("satellites") << 4 << true << 0ms << true;
    QTest::newRow("network-estimate") << 0 << true << 0ms << false;
    QTest::newRow("too-few-satellites") << 3 << true << 0ms << false;
    QTest::newRow("no-altitude") << 4 << false << 0ms << false;
    QTest::newRow("satellite-reports-late") << 4 << true << DeviceSatellites::REPORT_TIMEOUT - 1ms << true;
    QTest::newRow("satellite-reports-stopped") << 4 << true << DeviceSatellites::REPORT_TIMEOUT << false;
}

void PositionManagerTest::_deviceFixQuality()
{
    using Quality = GPSObservation::FixQuality;
    QFETCH(int, satellitesUsed);
    QFETCH(bool, altitude);
    QFETCH(std::chrono::milliseconds, age);
    QFETCH(bool, satelliteFix);
    ManualScheduler scheduler;
    PositionSource device;
    SatelliteSource satellites;
    PositionManager service(nullptr, &scheduler);
    service._deviceSatellites->setSource(&satellites);
    service.setInternalPositionSource(&device, Status::WaitingForFix);
    satellites.publish(QList<int>(8, 30), satellitesUsed);
    QVERIFY(scheduler.advanceBy(age));
    auto position = fix(scheduler).position;
    if (!altitude) {
        position.removeAttribute(QGeoPositionInfo::VerticalAccuracy);
    }
    device.publish(position);

    const auto observation = service.acceptedObservation(GPSObservation::PositionUse::Gga);
    QVERIFY(observation);
    QCOMPARE(observation->fixQuality, (satelliteFix ? Quality::Fix3D : Quality::Unknown));
    QCOMPARE(observation->satellitesUsed, satelliteFix ? std::optional(satellitesUsed) : std::nullopt);
}

void PositionManagerTest::_qmlPositionProperties()
{
    GPSTest::QmlEngine engine;
    ManualScheduler scheduler;
    PositionManager service(nullptr, &scheduler);
    std::unique_ptr<QObject> object = engine.create(QByteArray(R"(
        import QtQml
        import QGroundControl
        QtObject {
            required property PositionManager service
            readonly property real latitude: service.gcsPosition.latitude
            readonly property bool usable: service.gcsPosition.isValid
        }
    )"),
                                                    {{QStringLiteral("service"), QVariant::fromValue(&service)}});
    QVERIFY2(object, qPrintable(engine.lastError()));
    GPSSourceHealth receiver(nullptr, &scheduler);
    auto registration = service.registerReceiver(&receiver);
    receiver.updateObservation(fix(scheduler, 53.25));
    QVERIFY(object->property("usable").toBool());
    QCOMPARE(object->property("latitude").toDouble(), 53.25);
    registration.reset();
    QVERIFY(!object->property("usable").toBool());
}

void PositionManagerTest::_permissionGatesPlatformSourceFactory()
{
    ManualScheduler scheduler;
    PositionManager manager(nullptr, &scheduler);
    manager.setConfiguration({.sourceMode = Mode::InternalOnly});
    QList<QObject*> factoryParents;
    PositionSource* platformSource = nullptr;
    manager.setPlatformSourceFactory([&](QObject* parent) {
        factoryParents.append(parent);
        platformSource = new PositionSource;
        platformSource->setParent(parent);
        return platformSource;
    });
    // Exercise the permission callback without asking the host for location access.
    manager._permissionStatus = [](QLocationPermission::Accuracy) { return Qt::PermissionStatus::Denied; };
    manager._handlePermissionStatus(Qt::PermissionStatus::Denied);
    QCOMPARE(manager.sourceStatus(), Status::PermissionDenied);
    QVERIFY(factoryParents.isEmpty());
    QVERIFY(!manager.gcsMarkerPosition().isValid());

    manager._handlePermissionStatus(Qt::PermissionStatus::Granted);
    QCOMPARE(factoryParents, QList<QObject*>{&manager});
    QCOMPARE(manager.sourceStatus(), Status::WaitingForFix);
    QVERIFY(platformSource->active);
    platformSource->publish(fix(scheduler).position);
    QCOMPARE(manager.selectedSource(), Kind::Internal);
    QCOMPARE(manager.selectedSourceName(), QStringLiteral("Plugin positioning"));
    QCOMPARE(manager.gcsPosition().latitude(), 47);
    const auto lastFix = manager.gcsPosition();
    QVERIFY(scheduler.advanceBy(GPSSourceHealth::FRESHNESS_TIMEOUT));
    QCOMPARE(manager.sourceStatus(), Status::Stale);
    QVERIFY(!manager.acceptedObservation());
    QCOMPARE(manager.gcsMarkerPosition(), lastFix);
}

void PositionManagerTest::_shutdownReleasesSources()
{
    ManualScheduler scheduler;
    PositionManager manager(nullptr, &scheduler);
    PositionSource source;
    int factoryCalls = 0;
    manager.setPlatformSourceFactory([&](QObject*) {
        ++factoryCalls;
        return nullptr;
    });
    manager.setInternalPositionSource(&source, Status::WaitingForFix);
    source.publish(fix(scheduler).position);
    QCOMPARE(manager.selectedSource(), Kind::Internal);
    QVERIFY(manager.gcsPosition().isValid());

    manager.shutdown();
    QVERIFY(!source.active);
    QCOMPARE(manager.selectedSource(), Kind::None);
    QVERIFY(!manager.gcsPosition().isValid());
    QVERIFY(!manager.gcsMarkerPosition().isValid());
    manager.setConfiguration({.sourceMode = Mode::ReceiverOnly});
    QCOMPARE(manager.configuration().sourceMode, Mode::Automatic);
    manager.init();
    QCOMPARE(factoryCalls, 0);
    QVERIFY(!manager.acceptedObservation());
}

UT_REGISTER_TEST_LIGHTWEIGHT(PositionManagerTest)
