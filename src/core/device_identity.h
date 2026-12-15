#pragma once

#include "device_record.h"

#include <QHash>
#include <QString>

namespace DeviceIdentity {
// Validates and normalizes a unicast Ethernet MAC. Invalid placeholders,
// multicast/group addresses and broadcast values return an empty string.
QString normalizeMacAddress(const QString &value);
QString formatMacAddress(const QString &value);
bool hasStableIdentity(const DeviceRecord &device);

// Returns an existing key only when observations can be correlated without
// contradicting known physical identity.
QString findMatchingKey(const QHash<QString, DeviceRecord> &devices,
                        const DeviceRecord &observation);
// Returns a non-colliding key when a conflicting observation must remain a
// separate record despite reusing an existing IP or MAC address.
QString storageKeyFor(const QHash<QString, DeviceRecord> &devices,
                      const DeviceRecord &observation);

// Strict post-operation identity check: never treats a shared IP address as
// proof that the same physical device has returned.
bool hasStrongMatch(const DeviceRecord &expected, const DeviceRecord &observation);

// Merge only additive or missing information. Verified observations may
// refresh an address; candidate scans may only contribute candidate ports.
DeviceRecord mergeObservations(const DeviceRecord &existing,
                               const DeviceRecord &observation);
}
