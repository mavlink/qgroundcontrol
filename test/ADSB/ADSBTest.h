#pragma once

#include "UnitTest.h"

class ADSBTCPLink;
class QTcpServer;
class QTcpSocket;

class ADSBTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _adsbVehicleTest();
    void _adsbTcpLinkTest();
    void _adsbTcpLinkAltitudeAboveSeaLevelTest();
    void _adsbTcpLinkRejectsNullHostTest();
    void _adsbTcpLinkIgnoresInvalidMessagesTest();
    void _adsbTcpLinkCallsignMessageTest();
    void _adsbVehicleManagerTest();
    void _adsbVehicleManagerExpirationTest();
    void _adsbVehicleManagerStartStopTest();

private:
    /// Connects a new \a adsbLink to \a server, whose end of the connection is \a clientSocket
    void _connectTcpLink(QTcpServer& server, ADSBTCPLink*& adsbLink, QTcpSocket*& clientSocket);
};
