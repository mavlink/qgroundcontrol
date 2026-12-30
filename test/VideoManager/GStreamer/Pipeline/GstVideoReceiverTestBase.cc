#include "GstVideoReceiverTestBase.h"

#include <optional>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QSemaphore>
#include <QtTest/QTest>

#include "GstReceiverWorker.h"
#include "gstqgc/GstQgcSinkBin.h"

bool GstVideoReceiverTestBase::runOnPipeline(GstVideoReceiver* receiver, const std::function<void(GstElement*)>& task)
{
    constexpr std::chrono::seconds kRunOnPipelineTimeout{10};

    if (!receiver) {
        return false;
    }

    // Not a BlockingQueuedConnection, which would wait for good on a worker that never gets to the task. The task
    // runs under the mutex, so once the wait is given up it is either done or never runs.
    struct Call
    {
        std::mutex mutex;
        bool abandoned = false;
        QSemaphore done;
    };

    const auto call = std::make_shared<Call>();
    GstReceiverWorker* const worker = receiver->_worker;
    const bool posted = QMetaObject::invokeMethod(
        worker,
        [worker, call, &task]() {
            const std::lock_guard lock(call->mutex);
            if (!call->abandoned) {
                task(worker->pipeline());
                call->done.release();
            }
        },
        Qt::QueuedConnection);
    if (!posted) {
        return false;
    }
    if (call->done.tryAcquire(1, QDeadlineTimer(kRunOnPipelineTimeout))) {
        return true;
    }
    const std::lock_guard lock(call->mutex);
    call->abandoned = true;
    return call->done.tryAcquire();
}

GstElement* GstVideoReceiverTestBase::displaySink(const GstVideoReceiver* receiver)
{
    return receiver->_displaySink ? receiver->_displaySink->bin.get() : nullptr;
}

GStreamer::GstElementPtr GstVideoReceiverTestBase::displayVideoSink(const GstVideoReceiver* receiver)
{
    GstElement* const qvideosink = receiver->_displaySink ? receiver->_displaySink->qvideosink.get() : nullptr;
    return GStreamer::adoptElement(qvideosink ? GST_ELEMENT(gst_object_ref(qvideosink)) : nullptr);
}

void GstVideoReceiverTestBase::holdWorker(GstVideoReceiver* receiver, const std::shared_ptr<GstReceiverTest::Gate>& gate)
{
    receiver->_postToWorker([gate](GstReceiverWorker& /*worker*/) { gate->wait(); });
}

bool GstVideoReceiverTestBase::advanceWorker(GstVideoReceiver* receiver, ManualScheduler& clock, std::chrono::milliseconds duration)
{
    const auto advanced = std::make_shared<std::optional<bool>>();
    (void) QMetaObject::invokeMethod(
        receiver->_worker,
        [receiver, &clock, duration, advanced]() {
            const bool done = clock.advanceBy(duration);
            // Queued behind the worker's reports.
            (void) QMetaObject::invokeMethod(receiver, [advanced, done]() { *advanced = done; }, Qt::QueuedConnection);
        },
        Qt::QueuedConnection);
    return UnitTest::waitForCondition([&advanced] { return advanced->has_value(); }, TestTimeout::longDuration(), u"worker's time moved") && **advanced;
}

void GstVideoReceiverTestBase::initTestCase()
{
    QVERIFY_NO_FAILURE(GStreamerTestBase::initTestCase());

    if (GstTest::initGStreamer().isEmpty()) {
        GSTTEST_SKIP_UNLESS_FACTORIES("appsrc", "mp4mux", "qtmux", "qtdemux");
    }
}
