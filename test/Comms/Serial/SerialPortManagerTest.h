#pragma once

#include "UnitTest.h"

class SerialPortManagerTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _routingExclusionsDoNotOccupyPorts();
    void _exclusiveReservations();
    void _usbInterfacesWithoutSerialNumbers();
    void _stableNamesFindPortsAgain();
    void _claimByAStableNameHoldsOnceTheNameIsShared();
    void _linksToPortsFindThem();
    void _portLinksLeadToListedPorts();
    void _displayMetadataUsesCachedInventory();
    void _inventoryNotificationsAndBaudRates();
};
