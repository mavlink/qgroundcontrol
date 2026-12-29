#include "ParameterDiffDialogUITest.h"

#include <algorithm>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QScopeGuard>
#include <QtQuick/QQuickItem>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "FileFixtures.h"
#include "Fixtures/RAIIFixtures.h"
#include "LogManager.h"
#include "MAVLinkLib.h"
#include "MockLink.h"
#include "ParameterManager.h"
#include "QGCFileDialogController.h"
#include "SettingsManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(ParameterDiffDialogUITest)

// QGC tab-delimited file with SYS_AUTOSTART changed from 4001 → 4002
static const char* kQGCParamsWithDiff =
    "# Onboard parameters for Vehicle 1\n"
    "#\n"
    "# Vehicle-Id Component-Id Name Value Type\n"
    "1\t1\tSYS_AUTOSTART\t4002\t6\n";

// Mission Planner file where the parameter already matches the vehicle default
static const char* kMPParamsNoDiff =
    "# Mission Planner parameter file\n"
    "SYS_AUTOSTART,4001\n";

// Mission Planner file with a parameter not on the vehicle (cannot be sent)
static const char* kMPParamsMissingParam =
    "# Mission Planner parameter file\n"
    "NO_SUCH_PARAM,1\n";

// QGC file with a parameter not on the vehicle (will be sent as new)
static const char* kQGCParamsUnknownParam =
    "# Onboard parameters for Vehicle 1\n"
    "#\n"
    "# Vehicle-Id Component-Id Name Value Type\n"
    "1\t1\tNO_SUCH_PARAM\t1\t6\n";

// QGC file with two changed parameters, for checkbox select/deselect coverage
static const char* kQGCParamsTwoDiffs =
    "# Onboard parameters for Vehicle 1\n"
    "#\n"
    "# Vehicle-Id Component-Id Name Value Type\n"
    "1\t1\tSYS_AUTOSTART\t4002\t6\n"
    "1\t1\tCOM_DL_LOSS_T\t20\t6\n";

// QGC file with a fractional value for an int32 parameter (cannot be sent)
static const char* kQGCParamsInvalidValue =
    "# Onboard parameters for Vehicle 1\n"
    "#\n"
    "# Vehicle-Id Component-Id Name Value Type\n"
    "1\t1\tSYS_AUTOSTART\t4002.5\t9\n";

// Arm the file dialog test hook with filePath and drive Tools → "Load from
// file for review..." so ParameterEditor builds the diff and opens the dialog.
void ParameterDiffDialogUITest::_openDiffDialogForFile(const QString& filePath)
{
    QGCFileDialogController::setTestNextFileForAccept(filePath);

    QVERIFY2(clickButton(QStringLiteral("parameterEditor_toolsButton")), "Failed to click Tools button");
    QVERIFY2(clickButton(QStringLiteral("parameterEditor_toolLoadFromFile")), "Failed to click Load from file menu item");
    QVERIFY2(waitForDialog(QStringLiteral("Load Parameters")), "Load Parameters dialog never appeared");
}

bool ParameterDiffDialogUITest::_labelTextContains(const QString& objectName, const QString& substring)
{
    QQuickItem* label = findVisibleItem(_rootItem, objectName);
    if (!label) {
        QTest::qFail(qPrintable(QStringLiteral("Label not found: %1").arg(objectName)), __FILE__, __LINE__);
        return false;
    }
    const QString text = label->property("text").toString();
    if (!text.contains(substring)) {
        QTest::qFail(qPrintable(QStringLiteral("Label %1 text '%2' does not contain '%3'").arg(objectName, text, substring)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

void ParameterDiffDialogUITest::_testDiffDialogCases()
{
    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [&](QPointer<MockLink> mockLink, Vehicle* vehicle) {
                        QVERIFY_NO_FAILURE(navigateToConfigureView());

                        QVERIFY_NO_FAILURE(clickSidebarButton(QStringLiteral("vehicleConfig_parametersButton")));

                        QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("parameterEditor_toolsButton")), "Parameter editor Tools button never appeared");

                        // -------------------------------------------------------------------------
                        // Case: the save dialog of mobile builds lists the files of each type
                        // -------------------------------------------------------------------------
                        {
                            const QDir folder(SettingsManager::instance()->appSettings()->parameterSavePath());
                            const QStringList fileNames{QStringLiteral("ParameterDiffDialogUITest.params"), QStringLiteral("ParameterDiffDialogUITest.param")};
                            const auto removeFiles = qScopeGuard([&] {
                                for (const QString& fileName : fileNames) {
                                    QFile::remove(folder.filePath(fileName));
                                }
                            });
                            for (const QString& fileName : fileNames) {
                                QVERIFY(TestFixtures::writeFile(folder.filePath(fileName), QByteArrayLiteral("#")));
                            }

                            QQuickItem* const fileDialog = findItem(_rootItem, QStringLiteral("parameterEditor_fileDialog"));
                            QVERIFY(fileDialog);
                            QVERIFY(fileDialog->setProperty("_mobileDlg", true));
                            QVERIFY2(clickButton(QStringLiteral("parameterEditor_toolsButton")), "Failed to click Tools button");
                            QVERIFY2(clickButton(QStringLiteral("parameterEditor_toolSaveToFile")), "Failed to click Save to file menu item");
                            QVERIFY2(waitForDialog(QStringLiteral("Save Parameters")), "Save Parameters dialog never appeared");
                            for (const QString& fileName : fileNames) {
                                QVERIFY2(findVisibleItem(_rootItem, QStringLiteral("fileDialog_saveFile_") + fileName), qPrintable(fileName));
                            }
                            QVERIFY(rejectDialog());
                            QVERIFY(fileDialog->setProperty("_mobileDlg", false));
                        }

                        // -------------------------------------------------------------------------
                        // Case: all parameters already match the vehicle (MP format)
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.param"), kMPParamsNoDiff);

                            QVERIFY_NO_FAILURE(_openDiffDialogForFile(path));

                            if (!_labelTextContains(QStringLiteral("diffSummaryLabel"), QStringLiteral("1 already matches the Vehicle"))) {
                                return;
                            }
                            verifyVisibility(QStringLiteral("diffGrid"), false, QStringLiteral("all-match case"));
                            QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("diffCannotSendHintLabel"), false, QStringLiteral("all-match case")));

                            QVERIFY2(rejectDialog(), "Failed to close all-match dialog");
                        }

                        // -------------------------------------------------------------------------
                        // Case: invalid file value — shown as a disabled row, never sent
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.params"), kQGCParamsInvalidValue);

                            expectLogMessage("QMLControls.ParameterEditorController", QtWarningMsg, QRegularExpression(QStringLiteral("invalid file value.*SYS_AUTOSTART")));
                            _openDiffDialogForFile(path);
                            QVERIFY_NO_FAILURE(verifyExpectedLogMessage());

                            if (!_labelTextContains(QStringLiteral("diffSummaryLabel"), QStringLiteral("1 has an invalid value and will not be sent"))) {
                                return;
                            }
                            verifyVisibility(QStringLiteral("diffGrid"), true, QStringLiteral("invalid-value case"));
                            verifyVisibility(QStringLiteral("diffInvalidHintLabel"), true, QStringLiteral("invalid-value case"));
                            verifyVisibility(QStringLiteral("diffCannotSendHintLabel"), false, QStringLiteral("invalid-value case"));
                            verifyEnabled(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART"), false, QStringLiteral("invalid-value case"));
                            // No sendable rows means no Ok button
                            QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("diffOkHintLabel"), false, QStringLiteral("invalid-value case")));

                            QVERIFY2(rejectDialog(), "Failed to close invalid-value dialog");
                        }

                        // -------------------------------------------------------------------------
                        // Case: parameter not on vehicle, MP format — cannot be sent
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.param"), kMPParamsMissingParam);

                            QVERIFY_NO_FAILURE(_openDiffDialogForFile(path));

                            if (!_labelTextContains(QStringLiteral("diffSummaryLabel"), QStringLiteral("1 not found on the Vehicle and cannot be sent"))) {
                                return;
                            }
                            // Cannot-send param is shown in the grid as a disabled row
                            verifyVisibility(QStringLiteral("diffGrid"), true, QStringLiteral("missing-param case"));
                            verifyVisibility(QStringLiteral("diffCannotSendHintLabel"), true, QStringLiteral("missing-param case"));
                            verifyEnabled(QStringLiteral("diffRowCheckbox_NO_SUCH_PARAM"), false, QStringLiteral("missing-param case"));
                            // No sendable rows means no Ok button
                            QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("diffOkHintLabel"), false, QStringLiteral("missing-param case")));

                            QVERIFY2(rejectDialog(), "Failed to close missing-param dialog");
                        }

                        // -------------------------------------------------------------------------
                        // Case: parameter not on vehicle, QGC format — sent as new to vehicle
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.params"), kQGCParamsUnknownParam);

                            QVERIFY_NO_FAILURE(_openDiffDialogForFile(path));

                            if (!_labelTextContains(QStringLiteral("diffSummaryLabel"), QStringLiteral("1 will be changed (including 1 not currently on the Vehicle)"))) {
                                return;
                            }
                            verifyVisibility(QStringLiteral("diffGrid"), true, QStringLiteral("new-to-vehicle case"));
                            QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("diffNoVehicleHintLabel"), true, QStringLiteral("new-to-vehicle case")));

                            // Accepting sends a PARAM_SET for the unknown param. MockLink (like real
                            // firmware) rejects it with PARAM_ERROR DOES_NOT_EXIST. QGC must report
                            // exactly one write failure and stop - no crash, and no redundant
                            // follow-up "Parameter read failed" popup (any extra app message would
                            // fail this test's strict log checking).
                            expectAppMessage(QRegularExpression(QStringLiteral("Parameter write failed: param: NO_SUCH_PARAM")));
                            mockLink->clearReceivedMavlinkMessageCounts();
                            QVERIFY2(acceptDialog(), "Failed to accept new-to-vehicle dialog");

                            // The write-failed message is the last step of the async failure flow
                            auto writeFailedCaptured = []() {
                                const auto msgs = LogManager::capturedMessages();
                                return std::any_of(msgs.cbegin(), msgs.cend(),
                                                   [](const LogEntry& entry) { return entry.message.contains(QStringLiteral("Parameter write failed: param: NO_SUCH_PARAM")); });
                            };
                            QTRY_VERIFY_WITH_TIMEOUT(writeFailedCaptured(), TestTimeout::longMs());
                            QVERIFY_NO_FAILURE(verifyExpectedLogMessage());

                            // Dismiss the app message dialog(s) so the next case can use the menus. The write failure already
                            // queued the first one; any others would show as soon as it closes.
                            // Bounded so a runaway popup loop fails loudly instead of hitting the ctest timeout.
                            int dismissAttempts = 0;
                            int popupTimeoutMs = TestTimeout::shortMs();
                            while (findVisibleItem(_rootItem, QStringLiteral("popupDialog_acceptButton"), popupTimeoutMs)) {
                                QVERIFY2(++dismissAttempts <= 5, "App message dialogs keep re-appearing - runaway popup loop");
                                QVERIFY2(clickButton(QStringLiteral("popupDialog_acceptButton")), "Failed to dismiss app message dialog");
                                popupTimeoutMs = 0;
                            }

                            // A (buggy) post-failure refresh read of the unknown param would have been sent before the read that
                            // is requested now, so the vehicle has received it by the time it answers this one. It has received
                            // no other.
                            ParameterManager* const paramManager = vehicle->parameterManager();
                            QSignalSpy readSuccessSpy(paramManager, &ParameterManager::_paramRequestReadSuccess);
                            paramManager->refreshParameter(MAV_COMP_ID_AUTOPILOT1, QStringLiteral("SYS_AUTOSTART"));
                            QVERIFY_SIGNAL_COUNT_WAIT(readSuccessSpy, 1, TestTimeout::mediumMs());
                            QVERIFY2(mockLink->receivedMavlinkMessageCount(MAVLINK_MSG_ID_PARAM_REQUEST_READ) == 1,
                                     "Unexpected redundant PARAM_REQUEST_READ after DOES_NOT_EXIST write rejection");
                        }

                        // -------------------------------------------------------------------------
                        // Case: checkbox behavior — select all / deselect all, and only the
                        // checked subset of params is sent
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.params"), kQGCParamsTwoDiffs);

                            QVERIFY_NO_FAILURE(_openDiffDialogForFile(path));

                            // Both rows start checked
                            verifyChecked(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART"), true, QStringLiteral("checkbox case: initial"));
                            QVERIFY_NO_FAILURE(verifyChecked(QStringLiteral("diffRowCheckbox_COM_DL_LOSS_T"), true, QStringLiteral("checkbox case: initial")));

                            // Header checkbox deselects all rows...
                            QVERIFY2(clickButton(QStringLiteral("diffCheckAllCheckbox")), "Failed to click check-all checkbox");
                            verifyChecked(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART"), false, QStringLiteral("checkbox case: deselect all"));
                            verifyChecked(QStringLiteral("diffRowCheckbox_COM_DL_LOSS_T"), false, QStringLiteral("checkbox case: deselect all"));
                            // ...which disables Ok since there is nothing to send
                            QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("popupDialog_acceptButton"), false, QStringLiteral("checkbox case: deselect all")));

                            // ...and selects them all again
                            QVERIFY2(clickButton(QStringLiteral("diffCheckAllCheckbox")), "Failed to click check-all checkbox");
                            verifyChecked(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART"), true, QStringLiteral("checkbox case: reselect all"));
                            verifyChecked(QStringLiteral("diffRowCheckbox_COM_DL_LOSS_T"), true, QStringLiteral("checkbox case: reselect all"));
                            QVERIFY_NO_FAILURE(verifyEnabled(QStringLiteral("popupDialog_acceptButton"), true, QStringLiteral("checkbox case: reselect all")));

                            // Uncheck just SYS_AUTOSTART, then accept: only COM_DL_LOSS_T may be sent
                            QVERIFY2(clickButton(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART")), "Failed to uncheck SYS_AUTOSTART row");
                            verifyChecked(QStringLiteral("diffRowCheckbox_SYS_AUTOSTART"), false, QStringLiteral("checkbox case: single deselect"));
                            QVERIFY_NO_FAILURE(verifyChecked(QStringLiteral("diffRowCheckbox_COM_DL_LOSS_T"), true, QStringLiteral("checkbox case: single deselect")));

                            QVERIFY2(acceptDialog(), "Failed to accept checkbox-case dialog");

                            // COM_DL_LOSS_T (checked) reaches the vehicle...
                            QTRY_COMPARE_WITH_TIMEOUT(mockLink->paramValue(1, QStringLiteral("COM_DL_LOSS_T")).toInt(), 20, TestTimeout::mediumMs());
                            // ...while SYS_AUTOSTART (unchecked) must remain at the vehicle default
                            QCOMPARE(mockLink->paramValue(1, QStringLiteral("SYS_AUTOSTART")).toInt(), 4001);

                            // Let in-flight param traffic settle before the next case
                            QVERIFY_NO_FAILURE(waitForParamRefreshQuiet(vehicle));
                        }

                        // -------------------------------------------------------------------------
                        // Case: real difference (QGC format) — accept sends the change to the vehicle
                        // -------------------------------------------------------------------------
                        {
                            const QString path = writeTempFile(QStringLiteral("test.params"), kQGCParamsWithDiff);

                            QVERIFY_NO_FAILURE(_openDiffDialogForFile(path));

                            if (!_labelTextContains(QStringLiteral("diffSummaryLabel"), QStringLiteral("1 will be changed"))) {
                                return;
                            }
                            verifyVisibility(QStringLiteral("diffGrid"), true, QStringLiteral("changed case"));
                            QVERIFY_NO_FAILURE(verifyVisibility(QStringLiteral("diffCannotSendHintLabel"), false, QStringLiteral("changed case")));

                            // SYS_AUTOSTART is reboot-required, so accepting pops the reboot-required notice
                            expectAppMessage(QRegularExpression(QStringLiteral("Vehicle reboot required for changes to take effect")));
                            QVERIFY2(acceptDialog(), "Failed to accept diff dialog");

                            // Verify the new value actually reached the (mock) vehicle
                            QTRY_COMPARE_WITH_TIMEOUT(mockLink->paramValue(1, QStringLiteral("SYS_AUTOSTART")).toInt(), 4002, TestTimeout::mediumMs());
                            verifyExpectedLogMessage();

                            Fact* fact = vehicle->parameterManager()->getParameter(1, QStringLiteral("SYS_AUTOSTART"));
                            QVERIFY2(fact, "SYS_AUTOSTART fact not found");
                            QTRY_COMPARE_WITH_TIMEOUT(fact->rawValue().toInt(), 4002, TestTimeout::mediumMs());

                            // Let in-flight PARAM_SET/PARAM_REQUEST_READ traffic settle before link teardown
                            waitForParamRefreshQuiet(vehicle);
                        }
                    });
}
