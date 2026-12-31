#pragma once

#include <cstdint>

#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtCore/QString>

struct FirmwareFlightMode
{
    FirmwareFlightMode(const QString& mName, uint32_t cMode, bool cbs = false, bool adv = false)
        : mode_name(mName)
        , custom_mode(cMode)
        , canBeSet(cbs)
        , advanced(adv)
    {}

    FirmwareFlightMode(const QString& mName, uint8_t sMode, uint32_t cMode, bool cbs = false, bool adv = false, bool fWing = false, bool mRotor = true)
        : mode_name(mName)
        , standard_mode(sMode)
        , custom_mode(cMode)
        , canBeSet(cbs)
        , advanced(adv)
        , fixedWing(fWing)
        , multiRotor(mRotor)
    {}

    QString mode_name = "Unknown";
    uint8_t standard_mode = 0;
    uint32_t custom_mode = UINT32_MAX;
    bool canBeSet = false;
    bool advanced = false;
    bool fixedWing = false;
    bool multiRotor = true;
};

using FlightModeList = QList<FirmwareFlightMode>;
using FlightModeCustomModeMap = QMap<uint32_t, QString>;

/// The modes used to arm and then fly a guided action. An empty name means the current mode.
struct GuidedActionFlightModes
{
    enum class Action
    {
        Takeoff,
        StartMission,
    };

    QString armFlightMode;
    QString targetFlightMode;
};
