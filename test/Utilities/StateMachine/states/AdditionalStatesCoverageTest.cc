#include "AdditionalStatesCoverageTest.h"

#include <chrono>

#include <QtCore/QElapsedTimer>

#include "ManualScheduler.h"
#include "StateTestCommon.h"

void AdditionalStatesCoverageTest::_testFunctionState()
{
    QStateMachine machine;
    bool functionCalled = false;

    auto* state = new FunctionState(QStringLiteral("TestFunction"), &machine, [&functionCalled]() { functionCalled = true; });

    QVERIFY(runStateToCompletion(state, &machine));
    QVERIFY(functionCalled);
}

void AdditionalStatesCoverageTest::_testFunctionStateChain()
{
    QStateMachine machine;
    QStringList executionOrder;

    auto* state1 = new FunctionState(QStringLiteral("State1"), &machine, [&executionOrder]() { executionOrder.append(QStringLiteral("state1")); });
    auto* state2 = new FunctionState(QStringLiteral("State2"), &machine, [&executionOrder]() { executionOrder.append(QStringLiteral("state2")); });
    auto* state3 = new FunctionState(QStringLiteral("State3"), &machine, [&executionOrder]() { executionOrder.append(QStringLiteral("state3")); });
    auto* finalState = addFinalState(&machine);

    state1->addTransition(state1, &QGCState::advance, state2);
    state2->addTransition(state2, &QGCState::advance, state3);
    state3->addTransition(state3, &QGCState::advance, finalState);
    machine.setInitialState(state1);

    QVERIFY(startAndWaitForFinished(&machine));
    QCOMPARE(executionOrder.size(), 3);
    QCOMPARE(executionOrder[0], QStringLiteral("state1"));
    QCOMPARE(executionOrder[1], QStringLiteral("state2"));
    QCOMPARE(executionOrder[2], QStringLiteral("state3"));
}

void AdditionalStatesCoverageTest::_testDelayState()
{
    QStateMachine machine;
    const int delayMs = 100;

    auto* delayState = new DelayState(&machine, delayMs);
    finishOn(machine, delayState, &QGCState::advance);

    QElapsedTimer timer;
    timer.start();

    QVERIFY(startAndWaitForFinished(&machine));
    QVERIFY(timer.elapsed() >= delayMs - 10);
}

void AdditionalStatesCoverageTest::_testDelayStateMachineStopEndsDelay_data()
{
    QTest::addColumn<bool>("restart");

    QTest::newRow("stop()") << false;
    QTest::newRow("restart()") << true;
}

void AdditionalStatesCoverageTest::_testDelayStateMachineStopEndsDelay()
{
    QFETCH(bool, restart);

    ManualScheduler scheduler;
    QGCStateMachine machine(QStringLiteral("StopEndsDelayTest"), nullptr, &scheduler);
    const int delayMs = 200;

    // Not the initial state, so that the run after a restart does not enter it again
    auto* firstState = new QGCState(QStringLiteral("First"), &machine);
    auto* delayState = new DelayState(&machine, delayMs);
    machine.addEventTransition(firstState, QStringLiteral("next"), delayState);
    machine.setInitialState(firstState);

    QSignalSpy firstEnteredSpy(firstState, &QState::entered);
    QSignalSpy delayEnteredSpy(delayState, &QState::entered);
    QSignalSpy delayExitedSpy(delayState, &QState::exited);
    QSignalSpy stoppedSpy(&machine, &QStateMachine::stopped);
    QSignalSpy advanceSpy(delayState, &QGCState::advance);

    QVERIFY(startAndWaitForEntered(&machine, firstState));
    machine.postEvent(QStringLiteral("next"));
    QVERIFY(spyTriggered(delayEnteredSpy));

    if (restart) {
        machine.restart();
        QTRY_COMPARE_WITH_TIMEOUT(firstEnteredSpy.count(), 2, TestTimeout::shortMs());
    } else {
        machine.stop();
        QVERIFY(spyTriggered(stoppedSpy));
    }

    // Qt has not exited the state, and still the delay that was running does not end
    QCOMPARE(delayExitedSpy.count(), 0);
    QVERIFY(scheduler.advanceBy(std::chrono::milliseconds(delayMs)));
    QCOMPARE(advanceSpy.count(), 0);
}

void AdditionalStatesCoverageTest::_testDelayStateRestartStartsDelayOver()
{
    ManualScheduler scheduler;
    QGCStateMachine machine(QStringLiteral("RestartDelayTest"), nullptr, &scheduler);
    const std::chrono::milliseconds delay(200);
    const std::chrono::milliseconds partOfDelay(60);

    // The initial state, so that it is active when the machine restarts and the next run enters it again
    auto* delayState = new DelayState(&machine, static_cast<int>(delay.count()));
    machine.setInitialState(delayState);

    QSignalSpy enteredSpy(delayState, &QState::entered);
    QSignalSpy advanceSpy(delayState, &QGCState::advance);

    // Restart when a part of the delay has passed
    QVERIFY(startAndWaitForEntered(&machine, delayState));
    QVERIFY(scheduler.advanceBy(partOfDelay));
    machine.restart();
    QTRY_COMPARE_WITH_TIMEOUT(enteredSpy.count(), 2, TestTimeout::shortMs());

    // The delay of the first run does not end, and that of the second is a whole one counted from its entry
    QVERIFY(scheduler.advanceBy(delay - partOfDelay));
    QCOMPARE(advanceSpy.count(), 0);
    QVERIFY(scheduler.advanceBy(partOfDelay));
    QCOMPARE(advanceSpy.count(), 1);
}

void AdditionalStatesCoverageTest::_testQGCStateExitCallback()
{
    QStateMachine machine;
    bool exitCalled = false;

    auto* state = new QGCState(QStringLiteral("TestState"), &machine);
    state->setOnExit([&exitCalled]() { exitCalled = true; });

    finishOn(machine, state, &QState::entered);

    QVERIFY(startAndWaitForFinished(&machine));
    QVERIFY(exitCalled);
}

void AdditionalStatesCoverageTest::_testQGCFinalState()
{
    QGCStateMachine machine(QStringLiteral("FinalStateTest"));

    auto* startState = new FunctionState(QStringLiteral("Start"), &machine, []() {});
    auto* finalState = new QGCFinalState(QStringLiteral("MyFinal"), &machine);

    startState->addTransition(startState, &QGCState::advance, finalState);
    machine.setInitialState(startState);

    QCOMPARE(finalState->objectName(), QStringLiteral("MyFinal"));

    QVERIFY(startAndWaitForFinished(&machine));
}

UT_REGISTER_TEST(AdditionalStatesCoverageTest)
