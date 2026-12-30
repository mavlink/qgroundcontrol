#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include "QGCMAVLink.h"
#include "SigningFailure.h"
#include "SigningStatus.h"

struct MAVLinkQmlType
{
    Q_GADGET
    QML_FOREIGN(QGCMAVLink)
    QML_NAMED_ELEMENT(MAVLink)
    QML_SINGLETON
};

struct SigningFailureQmlType
{
    Q_GADGET
    QML_FOREIGN(SigningFailure)
    QML_VALUE_TYPE(signingFailure)
};

struct SigningStatusQmlType
{
    Q_GADGET
    QML_FOREIGN(SigningStatus)
    QML_VALUE_TYPE(signingStatus)
};
