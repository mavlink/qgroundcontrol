#include "BackgroundJobTest.h"

#include <atomic>
#include <memory>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QPointer>
#include <QtCore/QSemaphore>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>
#include <QtTest/QSignalSpy>

#include "BackgroundJob.h"
#include "ProcessFixtures.h"

namespace {

/// What a test shares with a worker, which may outlive the test function if the test fails
struct BackgroundJobTestWorker
{
    QSemaphore started;
    std::atomic_bool stopped{false};
    std::atomic_bool sawCancel{false};
};

/// Work that runs until its job is cancelled
int runUntilCancelled(BackgroundJob::Control& control, BackgroundJobTestWorker& worker)
{
    worker.started.release();
    const QDeadlineTimer deadline(TestTimeout::mediumMs());
    while (!control.isCancelled() && !deadline.hasExpired()) {
        QThread::yieldCurrentThread();
    }
    worker.sawCancel = control.isCancelled();
    worker.stopped = true;
    return 0;
}

}  // namespace

// The work runs on another thread, and its progress and its result arrive on the thread of the context
void BackgroundJobTest::_reportsProgressAndResult()
{
    QObject context;
    QThread* workThread = nullptr;
    QThread* doneThread = nullptr;
    QList<int> results;
    const QPointer<BackgroundJob> job = BackgroundJob::start(
        &context, QThreadPool::globalInstance(),
        [&workThread](BackgroundJob::Control& control) {
            workThread = QThread::currentThread();
            control.setProgress(1.0);
            return 42;
        },
        [&results, &doneThread](int result) {
            doneThread = QThread::currentThread();
            results.append(result);
        });
    QCOMPARE(job->parent(), &context);
    QSignalSpy progressSpy(job.data(), &BackgroundJob::progressChanged);

    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), TestTimeout::mediumMs());
    QCOMPARE(results, QList<int>{42});
    QCOMPARE(doneThread, QThread::currentThread());
    QVERIFY(workThread && (workThread != doneThread));
    QVERIFY(!progressSpy.isEmpty());
    QCOMPARE(progressSpy.last().first().toReal(), 1.0);
}

void BackgroundJobTest::_cancelledWhileRunning()
{
    const auto worker = std::make_shared<BackgroundJobTestWorker>();
    QObject context;
    bool calledBack = false;
    const QPointer<BackgroundJob> job = BackgroundJob::start(
        &context, QThreadPool::globalInstance(), [worker](BackgroundJob::Control& control) { return runUntilCancelled(control, *worker); },
        [&calledBack](int) { calledBack = true; });
    QVERIFY(worker->started.tryAcquire(1, TestTimeout::mediumMs()));

    job->cancel();

    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), TestTimeout::mediumMs());
    QVERIFY(worker->sawCancel);
    QVERIFY(!calledBack);
}

// The destructor returns only once the worker has stopped: nothing is left running with what the caller captured
void BackgroundJobTest::_deletedWhileRunning()
{
    const auto worker = std::make_shared<BackgroundJobTestWorker>();
    auto context = std::make_unique<QObject>();
    bool calledBack = false;
    const QPointer<BackgroundJob> job = BackgroundJob::start(
        context.get(), QThreadPool::globalInstance(), [worker](BackgroundJob::Control& control) { return runUntilCancelled(control, *worker); },
        [&calledBack](int) { calledBack = true; });
    QVERIFY(worker->started.tryAcquire(1, TestTimeout::mediumMs()));

    context.reset();

    // No event is handled in between
    QVERIFY(job.isNull());
    QVERIFY(worker->stopped);
    QVERIFY(worker->sawCancel);
    QVERIFY(!calledBack);
}

// The callback may delete the job through its context. The job has let go of the callback by then: destroyed with
// the job, the callback would lose what it captured while it runs
void BackgroundJobTest::_callbackDeletesContext()
{
    auto context = std::make_unique<QObject>();
    // Held by the test and by the callback
    const auto captured = std::make_shared<int>(0);
    long holdersAfterDelete = 0;
    int calls = 0;
    const QPointer<BackgroundJob> job = BackgroundJob::start(
        context.get(), QThreadPool::globalInstance(), [](BackgroundJob::Control&) { return 0; },
        [captured, &context, &holdersAfterDelete, &calls](int) {
            // Read first, for the case that the callback is destroyed while it runs
            std::unique_ptr<QObject>& owner = context;
            long& holders = holdersAfterDelete;
            int& count = calls;
            const std::weak_ptr<int> watched = captured;

            owner.reset();
            holders = watched.use_count();
            ++count;
        });

    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), TestTimeout::mediumMs());
    QCOMPARE(calls, 1);
    QCOMPARE(holdersAfterDelete, 2L);
}

void BackgroundJobTest::_endedWithoutCallback_data()
{
    QTest::addColumn<bool>("deleteContext");
    QTest::addColumn<bool>("workerFinished");

    QTest::newRow("cancelled before it starts") << false << false;
    QTest::newRow("cancelled after its worker finished") << false << true;
    QTest::newRow("context deleted before it starts") << true << false;
    QTest::newRow("context deleted after its worker finished") << true << true;
}

// However a job ends before it has called back, it does not call back. Work that has not started never runs
void BackgroundJobTest::_endedWithoutCallback()
{
    QFETCH(bool, deleteContext);
    QFETCH(bool, workerFinished);

    QThreadPool pool;
    pool.setMaxThreadCount(1);
    std::unique_ptr<TestFixtures::ThreadPoolBlocker> blocker;
    if (!workerFinished) {
        blocker = std::make_unique<TestFixtures::ThreadPoolBlocker>(&pool);
        QVERIFY(blocker->isBlocking());
    }

    auto context = std::make_unique<QObject>();
    const auto ran = std::make_shared<std::atomic_bool>(false);
    bool calledBack = false;
    const QPointer<BackgroundJob> job = BackgroundJob::start(
        context.get(), &pool,
        [ran](BackgroundJob::Control&) {
            *ran = true;
            return 0;
        },
        [&calledBack](int) { calledBack = true; });
    if (workerFinished) {
        // No event is handled here, so the job cannot report what its worker has done
        QVERIFY(pool.waitForDone(TestTimeout::mediumMs()));
    }

    if (deleteContext) {
        context.reset();
        QVERIFY(job.isNull());
    } else {
        job->cancel();
    }
    if (blocker) {
        blocker->release();
    }

    QTRY_VERIFY_WITH_TIMEOUT(job.isNull(), TestTimeout::mediumMs());
    QVERIFY(!calledBack);
    QCOMPARE(ran->load(), workerFinished);
}

QGC_REGISTER_PORTABLE_TEST(BackgroundJobTest)
