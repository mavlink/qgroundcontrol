#pragma once

/// The receive buffer, in bytes, a video receiver asks of every UDP socket it reads a stream from: 8 MiB, or as much as
/// the kernel lets a socket ask for where that is less (Linux's net.core.rmem_max). Any thread.
int udpReceiveBufferSize();
