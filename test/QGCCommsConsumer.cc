#include <memory>

#include <QtCore/QCoreApplication>

#include "MAVLinkChannelPool.h"
#include "UDPLink.h"

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    std::unique_ptr<LinkConfiguration> config(LinkConfiguration::createSettings(LinkConfiguration::TypeUdp, QStringLiteral("standalone")));
    auto* const udp = qobject_cast<UDPConfiguration*>(config.get());
    if (!udp) {
        return 1;
    }
    udp->setLocalPort(14550);
    std::unique_ptr<LinkConfiguration> copy(LinkConfiguration::duplicateSettings(udp));
    const auto* duplicate = qobject_cast<const UDPConfiguration*>(copy.get());
    if (!duplicate || duplicate->localPort() != udp->localPort()) {
        return 2;
    }

    MAVLinkChannelPool channels;
    const uint8_t first = channels.allocate();
    const uint8_t second = channels.allocate();
    if (first == 0 || first == MAVLinkChannelPool::InvalidChannel || second == MAVLinkChannelPool::InvalidChannel || first == second) {
        return 3;
    }
    channels.release(first);
    return channels.allocate() == first ? 0 : 4;
}
