#pragma once

#include <QtCore/QList>

#include "FactGroupWithId.h"
#include "MAVLinkMessageType.h"
#include "QmlObjectListModel.h"

class VehicleFactGroup;

/// \brief Dynamically manages FactGroupWithIds based on incoming messages.
///
class FactGroupListModel : public QmlObjectListModel
{
    Q_OBJECT

public:
    explicit FactGroupListModel(const char* factGroupNamePrefix, QObject* parent = nullptr);

    /// Allows for creation/updating of dynamic FactGroups based on incoming messages
    void handleMessageForFactGroupCreation(VehicleFactGroup& vehicleFacts, const mavlink_message_t& message);

protected:
    virtual bool _shouldHandleMessage(const mavlink_message_t& message, QList<uint32_t>& ids) const = 0;
    virtual FactGroupWithId* _createFactGroupWithId(uint32_t id) = 0;

    FactGroupWithId* _findOrAddFactGroupById(VehicleFactGroup& vehicleFacts, uint32_t id);
    QString _factGroupNameWithId(uint32_t id) const;

    const char* _factGroupNamePrefix;
};
