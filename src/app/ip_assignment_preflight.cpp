#include "ip_assignment_preflight.h"

#include <QHostAddress>
#include <QSet>

namespace {
bool isIpv4(const QString &value, QString *canonical = nullptr)
{
    QHostAddress address;
    const QString normalized = value.trimmed();
    if (!address.setAddress(normalized) ||
        address.protocol() != QAbstractSocket::IPv4Protocol ||
        address.toString() != normalized)
        return false;
    const quint32 parsed = address.toIPv4Address();
    const quint32 first = (parsed >> 24U) & 0xffU;
    const quint32 second = (parsed >> 16U) & 0xffU;
    if (first == 0U || first == 127U || first >= 224U ||
        (first == 169U && second == 254U))
        return false;
    if (canonical) *canonical = address.toString();
    return true;
}
}

QVector<IpAssignmentPreflightResult> IpAssignmentPreflight::evaluate(
    const QList<IpAssignmentTarget> &plan,
    const QSet<QString> &inventoryAddresses,
    const QSet<QString> &localReservedAddresses,
    const Probe &probe)
{
    QVector<IpAssignmentPreflightResult> results;
    results.reserve(plan.size());

    QSet<QString> deviceIds;
    QSet<QString> proposedAddresses;
    QSet<QString> occupied;

    bool reservedAddressesValid = true;
    auto normalizeSet = [&occupied, &reservedAddressesValid](const QSet<QString> &values) {
        for (const QString &value : values) {
            QHostAddress parsed;
            const QString normalized = value.trimmed();
            if (normalized.isEmpty()) continue;
            if (!parsed.setAddress(normalized) ||
                parsed.protocol() != QAbstractSocket::IPv4Protocol ||
                parsed.toString() != normalized) {
                reservedAddressesValid = false;
                continue;
            }
            occupied.insert(parsed.toString());
        }
    };
    normalizeSet(inventoryAddresses);
    normalizeSet(localReservedAddresses);

    bool structurallyValid = !plan.isEmpty() && reservedAddressesValid;
    for (const IpAssignmentTarget &target : plan) {
        const QString id = target.deviceId.trimmed();
        const QString address = target.proposedAddress.trimmed();
        QString canonicalAddress;
        if (id.isEmpty() || deviceIds.contains(id) ||
            !isIpv4(address, &canonicalAddress) ||
            proposedAddresses.contains(canonicalAddress)) {
            structurallyValid = false;
        }
        deviceIds.insert(id);
        proposedAddresses.insert(canonicalAddress.isEmpty() ? address : canonicalAddress);
    }

    for (const IpAssignmentTarget &target : plan) {
        IpAssignmentPreflightResult result;
        result.deviceId = target.deviceId.trimmed();
        result.currentAddress = target.currentAddress.trimmed();
        result.proposedAddress = target.proposedAddress.trimmed();

        if (!structurallyValid) {
            result.state = IpAssignmentPreflightState::InvalidPlan;
            result.message = QStringLiteral("Plan contains a missing/duplicate device ID, invalid IPv4 address, duplicate target address, or no targets.");
        } else if (occupied.contains(result.proposedAddress)) {
            result.state = IpAssignmentPreflightState::AddressConflict;
            result.message = QStringLiteral("Proposed address is already reserved by inventory or local network configuration.");
        } else if (!probe) {
            result.state = IpAssignmentPreflightState::ProbeUnavailable;
            result.message = QStringLiteral("No live address-conflict probe is configured; assignment is blocked.");
        } else {
            IpAddressProbeResult probeResult;
            try {
                probeResult = probe(result.proposedAddress);
            } catch (...) {
                // Native process, OS API and callback failures are not evidence
                // that an address is free. Keep the operation fail-closed.
                result.state = IpAssignmentPreflightState::ProbeUnavailable;
                result.message = QStringLiteral("The address-conflict probe failed unexpectedly; assignment is blocked.");
                results.push_back(result);
                continue;
            }
            if (probeResult.state == IpAddressProbeState::Conflict) {
                result.state = IpAssignmentPreflightState::AddressConflict;
                result.message = probeResult.evidence.trimmed().isEmpty()
                    ? QStringLiteral("A live probe detected an address conflict.")
                    : probeResult.evidence.trimmed();
            } else if (probeResult.state == IpAddressProbeState::Clear) {
                result.state = IpAssignmentPreflightState::Ready;
                result.message = probeResult.evidence.trimmed().isEmpty()
                    ? QStringLiteral("No conflict detected by the configured probe.")
                    : probeResult.evidence.trimmed();
            } else {
                result.state = IpAssignmentPreflightState::ProbeUnavailable;
                result.message = probeResult.evidence.trimmed().isEmpty()
                    ? QStringLiteral("The address could not be verified; assignment is blocked.")
                    : probeResult.evidence.trimmed();
            }
        }
        results.push_back(result);
    }
    return results;
}
