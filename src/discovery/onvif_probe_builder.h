#pragma once

#include <QByteArray>
#include <QString>

namespace OnvifProbeBuilder
{
enum class ProbeMode {
    NetworkVideoTransmitter,
    AnyDevice
};

// Builds WS-Discovery probes with unique message IDs. AnyDevice is a
// compatibility fallback for cameras that respond to untyped WS-Discovery
// probes but omit or misreport the NetworkVideoTransmitter type.
QByteArray build(const QString &messageId, ProbeMode mode);
}
