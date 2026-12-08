#pragma once

#include "core/device_record.h"

#include <QString>
#include <QVector>

class DeviceAdapter;

namespace OperationCompatibility
{
enum class Status {
    DeviceResponded,
    ImplementedNotTested,
    ServiceAdvertisedNotVerified,
    AuthenticationNotVerified,
    ServiceNotReported,
    NotImplemented
};

struct Entry {
    QString operation;
    Status status{Status::NotImplemented};
    QString evidence;
};

QVector<Entry> evaluate(const DeviceRecord &device);
// Uses the adapter selected by the active DiscoveryService registry. A null
// pointer means no adapter matched; it does not fall back to a new registry.
QVector<Entry> evaluate(const DeviceRecord &device, const DeviceAdapter *adapter);
QString statusLabel(Status status);
}
