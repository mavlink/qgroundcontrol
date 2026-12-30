#pragma once

#include "QmlItems.h"

/// The camera panel, CameraPanel.qml: in the indicator drawer of a running UI, or on its own
class CameraPanelItems : public QmlItems
{
public:
    explicit CameraPanelItems(QQuickItem* root)
        : QmlItems(root, QStringLiteral("cameraPanel"))
    {}

    /// Its tabs, by the name their buttons and pages have
    static inline const QString kCamera = QStringLiteral("camera");
    static inline const QString kGimbal = QStringLiteral("gimbal");
    static inline const QString kVideo = QStringLiteral("video");

    /// The page of a tab, which shows while the panel is open at that tab; null, without failing the test, if it doesn't
    QQuickItem* page(const QString& tab, int timeoutMs = TestTimeout::mediumMs()) const { return visibleItem(_name(tab, "Page"), timeoutMs); }

    /// The button of a tab, null if the camera has no such tab
    QQuickItem* tabButton(const QString& tab, int timeoutMs = TestTimeout::mediumMs()) const { return visibleItem(_name(tab, "Tab"), timeoutMs); }

    /// Clicks a tab's button and waits for its page
    bool openTab(const QString& tab) const { return clickButton(_name(tab, "Tab")) && page(tab); }

    /// The control of a camera setting: "slider", "textField" or "comboBox"
    static QString settingName(const QString& control, const QString& setting) { return QStringLiteral("cameraSetting_%1_%2").arg(control, setting); }

private:
    static QString _name(const QString& tab, const char* kind) { return QStringLiteral("cameraPanel_") + tab + QLatin1StringView(kind); }
};
