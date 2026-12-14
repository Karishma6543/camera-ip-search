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

// Returns the existing key only when the observations can be correlated without
// contradicting known physical identity. Conflicting observations must remain
// separate records even when they reuse the same IP or MAC key.
QString findMatchingKey(const QHash<QString, DeviceRecord> &devices,
                        const DeviceRecord &observation);
// Returns a non-colliding key for a new observation after identity matching
// has failed. This prevents a deliberate conflict rejection from becoming an
// accidental QHash overwrite on insertion.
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
