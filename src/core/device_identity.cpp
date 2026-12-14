#include "device_identity.h"
#include <QRegularExpression>
#include <QStringList>


namespace {
QString normalizedMac(const QString &value)
{
    QString result = value.trimmed().toUpper();
    static const QRegularExpression accepted(
        QStringLiteral("^(?:[0-9A-F]{12}|(?:[0-9A-F]{2}:){5}[0-9A-F]{2}|(?:[0-9A-F]{2}-){5}[0-9A-F]{2}|[0-9A-F]{4}(?:\\.[0-9A-F]{4}){2})$"));
    if (!accepted.match(result).hasMatch())
        return {};
    result.remove(QRegularExpression(QStringLiteral("[:.\\-]")));
    if (result == QStringLiteral("000000000000") ||
        result == QStringLiteral("FFFFFFFFFFFF"))
        return {};
    bool ok = false;
    const uint firstOctet = result.left(2).toUInt(&ok, 16);
    if (!ok || (firstOctet & 0x01U) != 0U)
        return {};
    return result;
}

bool sameNonEmpty(const QString &left, const QString &right)
{
    return !left.trimmed().isEmpty() &&
           left.trimmed().compare(right.trimmed(), Qt::CaseInsensitive) == 0;
}


bool conflictingMacs(const QString &left, const QString &right)
{
    const QString normalizedLeft = normalizedMac(left);
    const QString normalizedRight = normalizedMac(right);
    return !normalizedLeft.isEmpty() && !normalizedRight.isEmpty() &&
           normalizedLeft != normalizedRight;
}

bool isKnownValue(const QString &value)
{
    const QString normalized = value.trimmed().toLower();
    return !normalized.isEmpty() &&
           normalized != QStringLiteral("n/a") &&
           !normalized.contains(QStringLiteral("unknown")) &&
           !normalized.contains(QStringLiteral("unverified"));
}

bool conflictingSerialIdentity(const DeviceRecord &left, const DeviceRecord &right)
{
    if (!isKnownValue(left.serialNumber) || !isKnownValue(right.serialNumber))
        return false;
    if (!sameNonEmpty(left.serialNumber, right.serialNumber))
        return true;
    return isKnownValue(left.manufacturer) && isKnownValue(right.manufacturer) &&
           !sameNonEmpty(left.manufacturer, right.manufacturer);
}

void appendUnique(QStringList &target, const QStringList &incoming)
{
    for (const QString &value : incoming) {
        const QString cleaned = value.trimmed();
        if (!cleaned.isEmpty() && !target.contains(cleaned))
            target.append(cleaned);
    }
}
}

namespace DeviceIdentity {
QString normalizeMacAddress(const QString &value)
{
    return normalizedMac(value);
}

QString formatMacAddress(const QString &value)
{
    const QString normalized = normalizedMac(value);
    if (normalized.isEmpty()) return {};
    QStringList octets;
    for (int index = 0; index < normalized.size(); index += 2)
        octets << normalized.mid(index, 2);
    return octets.join(QLatin1Char(':'));
}

bool hasStableIdentity(const DeviceRecord &device)
{
    return !normalizedMac(device.macAddress).isEmpty() ||
           (isKnownValue(device.serialNumber) && isKnownValue(device.manufacturer));
}

QString findMatchingKey(const QHash<QString, DeviceRecord> &devices,
                        const DeviceRecord &observation)
{
    const QString mac = normalizedMac(observation.macAddress);
    const QString endpoint = observation.onvifEndpoint.trimmed();
    const QString serial = observation.serialNumber.trimmed();
    const QString manufacturer = observation.manufacturer.trimmed();
    const QString ip = observation.ipAddress.trimmed();

    // Strong identifiers take precedence over the transient network address.
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        const DeviceRecord &known = it.value();
        if (!mac.isEmpty() && mac == normalizedMac(known.macAddress) &&
            !conflictingSerialIdentity(observation, known))
            return it.key();
    }
    if (!endpoint.isEmpty()) {
        for (auto it = devices.cbegin(); it != devices.cend(); ++it)
            if (sameNonEmpty(endpoint, it.value().onvifEndpoint) &&
                !conflictingMacs(mac, it.value().macAddress) &&
                !conflictingSerialIdentity(observation, it.value()))
                return it.key();
    }
    if (isKnownValue(serial) && isKnownValue(manufacturer)) {
        for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
            const DeviceRecord &known = it.value();
            if (sameNonEmpty(serial, known.serialNumber) &&
                sameNonEmpty(manufacturer, known.manufacturer) &&
                !conflictingMacs(mac, known.macAddress))
                return it.key();
        }
    }

    if (ip.isEmpty())
        return {};
    for (auto it = devices.cbegin(); it != devices.cend(); ++it) {
        const DeviceRecord &known = it.value();
        if (!sameNonEmpty(ip, known.ipAddress))
            continue;
        const bool sameInterface = known.interfaceName.trimmed().isEmpty() ||
            observation.interfaceName.trimmed().isEmpty() ||
            known.interfaceName.trimmed() == observation.interfaceName.trimmed();
        if (!sameInterface)
            continue;
        const QString knownMac = normalizedMac(known.macAddress);
        // Never merge two explicitly different MAC identities just because a
        // DHCP reassignment or stale inventory row shares an IPv4 address.
        if (!mac.isEmpty() && !knownMac.isEmpty() && mac != knownMac)
            continue;

        if (conflictingSerialIdentity(observation, known))
            continue;

        const bool knownHasStrongIdentity = !knownMac.isEmpty() ||
            (isKnownValue(known.serialNumber) && isKnownValue(known.manufacturer));
        const bool observedHasStrongIdentity = !mac.isEmpty() ||
            (isKnownValue(serial) && isKnownValue(manufacturer));
        // If both sides have strong but unrelated identifiers, a shared IP
        // is not enough evidence to merge them.
        if (knownHasStrongIdentity && observedHasStrongIdentity)
            continue;
        return it.key();
    }
    return {};
}

QString storageKeyFor(const QHash<QString, DeviceRecord> &devices,
                      const DeviceRecord &observation)
{
    const QString matchedKey = findMatchingKey(devices, observation);
    if (!matchedKey.isEmpty())
        return matchedKey;

    const QString mac = normalizeMacAddress(observation.macAddress);
    const QString ip = observation.ipAddress.trimmed();
    const QString interfaceName = observation.interfaceName.trimmed();
    const QString ipKey = !ip.isEmpty() && !interfaceName.isEmpty()
        ? QStringLiteral("interface:%1|%2").arg(interfaceName, ip)
        : ip;
    const QString baseKey = !mac.isEmpty() ? mac
        : (!ipKey.isEmpty() ? ipKey : observation.onvifEndpoint.trimmed());
    if (baseKey.isEmpty() || !devices.contains(baseKey))
        return baseKey;

    const QString discriminator = QStringList{
        mac,
        observation.manufacturer.trimmed().toLower(),
        observation.serialNumber.trimmed().toLower(),
        observation.onvifEndpoint.trimmed().toLower(),
        observation.ipAddress.trimmed(),
        observation.interfaceName.trimmed().toLower()
    }.join(QLatin1Char('|'));
    QString uniqueKey = QStringLiteral("identity:") + discriminator;
    int suffix = 1;
    while (devices.contains(uniqueKey))
        uniqueKey = QStringLiteral("identity:%1:%2").arg(discriminator).arg(suffix++);
    return uniqueKey;
}

bool hasStrongMatch(const DeviceRecord &expected, const DeviceRecord &observation)
{
    const QString expectedMac = normalizedMac(expected.macAddress);
    const QString observedMac = normalizedMac(observation.macAddress);
    if (conflictingMacs(expected.macAddress, observation.macAddress) ||
        conflictingSerialIdentity(expected, observation))
        return false;

    const bool expectedHasSerialIdentity =
        isKnownValue(expected.serialNumber) && isKnownValue(expected.manufacturer);
    if (expectedHasSerialIdentity &&
        (!sameNonEmpty(expected.serialNumber, observation.serialNumber) ||
         !isKnownValue(observation.manufacturer) ||
         !sameNonEmpty(expected.manufacturer, observation.manufacturer)))
        return false;

    if (!expectedMac.isEmpty())
        return !observedMac.isEmpty() && expectedMac == observedMac;

    // Endpoint references aid rediscovery but are not unique enough to
    // authorize a sensitive network write.
    return isKnownValue(expected.serialNumber) &&
           sameNonEmpty(expected.serialNumber, observation.serialNumber) &&
           isKnownValue(expected.manufacturer) &&
           isKnownValue(observation.manufacturer) &&
           sameNonEmpty(expected.manufacturer, observation.manufacturer);
}

DeviceRecord mergeObservations(const DeviceRecord &existing,
                               const DeviceRecord &observation)
{
    DeviceRecord merged = existing;
    const QString previousIpAddress = merged.ipAddress;
    if (merged.id.isEmpty()) merged.id = observation.id;
    if (merged.userLabel.isEmpty()) merged.userLabel = observation.userLabel;

    const bool hasProtocolEvidence =
        observation.discoverySources.contains(QStringLiteral("ONVIF WS-Discovery")) ||
        observation.discoverySources.contains(QStringLiteral("ONVIF GetDeviceInformation")) ||
        observation.discoverySources.contains(QStringLiteral("Project UDP 9988")) ||
        observation.discoverySources.contains(QStringLiteral("ONVIF GetNetworkInterfaces"));
    const bool verifiedObservation = !observation.isCandidate && hasProtocolEvidence;
    if (verifiedObservation && !observation.ipAddress.trimmed().isEmpty())
        merged.ipAddress = observation.ipAddress;
    if (normalizedMac(merged.macAddress).isEmpty() &&
        !normalizedMac(observation.macAddress).isEmpty())
        merged.macAddress = observation.macAddress;
    if (!isKnownValue(merged.manufacturer) && isKnownValue(observation.manufacturer))
        merged.manufacturer = observation.manufacturer;
    if (!isKnownValue(merged.model) && isKnownValue(observation.model))
        merged.model = observation.model;
    if (verifiedObservation && !observation.firmwareVersion.isEmpty())
        merged.firmwareVersion = observation.firmwareVersion;
    if (merged.hardwareId.isEmpty()) merged.hardwareId = observation.hardwareId;
    if (!isKnownValue(merged.serialNumber) && isKnownValue(observation.serialNumber))
        merged.serialNumber = observation.serialNumber;
    const bool addressChanged = verifiedObservation &&
        !previousIpAddress.isEmpty() && !observation.ipAddress.isEmpty() &&
        previousIpAddress != observation.ipAddress;
    if (verifiedObservation && !observation.deviceServiceUrl.isEmpty())
        merged.deviceServiceUrl = observation.deviceServiceUrl;
    else if (addressChanged)
        merged.deviceServiceUrl.clear();
    if (addressChanged)
        merged.openPorts.clear();
    const bool networkInterfacesUpdated =
        observation.discoverySources.contains(QStringLiteral("ONVIF GetNetworkInterfaces"));
    const bool dnsUpdated =
        observation.discoverySources.contains(QStringLiteral("ONVIF GetDNS"));
    if (networkInterfacesUpdated) {
        merged.networkSummary = observation.networkSummary;
        // An empty token is meaningful: the ONVIF response did not identify
        // the interface owning the discovered IP, so stale write access must
        // be revoked rather than retained from an earlier observation.
        merged.ipv4ConfigurationKnown = observation.ipv4ConfigurationKnown;
        if (!dnsUpdated)
            merged.ipv4DnsServer.clear();
        if (observation.ipv4ConfigurationKnown) {
            merged.networkInterfaceToken = observation.networkInterfaceToken;
            merged.ipv4Address = observation.ipv4Address;
            merged.ipv4SubnetMask = observation.ipv4SubnetMask;
            merged.ipv4Gateway = observation.ipv4Gateway;
            merged.ipv4DhcpEnabled = observation.ipv4DhcpEnabled;
        } else {
            merged.networkInterfaceToken.clear();
            merged.ipv4Address.clear();
            merged.ipv4SubnetMask.clear();
            merged.ipv4Gateway.clear();
            merged.ipv4DhcpEnabled = false;
        }
    } else if (addressChanged) {
        // A new IP without a fresh interface read-back must not inherit an
        // old interface token or network profile from the previous address.
        merged.networkSummary.clear();
        merged.networkInterfaceToken.clear();
        merged.interfaceName.clear();
        merged.ipv4ConfigurationKnown = false;
        merged.ipv4Address.clear();
        merged.ipv4SubnetMask.clear();
        merged.ipv4Gateway.clear();
        merged.ipv4DhcpEnabled = false;
        if (!dnsUpdated)
            merged.ipv4DnsServer.clear();
    } else if (!dnsUpdated) {
        if (merged.networkSummary.isEmpty()) merged.networkSummary = observation.networkSummary;
        if (merged.networkInterfaceToken.isEmpty()) merged.networkInterfaceToken = observation.networkInterfaceToken;
        if (merged.ipv4Address.isEmpty()) merged.ipv4Address = observation.ipv4Address;
        if (merged.ipv4SubnetMask.isEmpty()) merged.ipv4SubnetMask = observation.ipv4SubnetMask;
        if (merged.ipv4Gateway.isEmpty()) merged.ipv4Gateway = observation.ipv4Gateway;
        if (merged.ipv4DnsServer.isEmpty()) merged.ipv4DnsServer = observation.ipv4DnsServer;
        if (!merged.ipv4ConfigurationKnown && observation.ipv4ConfigurationKnown) {
            merged.ipv4ConfigurationKnown = true;
            merged.ipv4DhcpEnabled = observation.ipv4DhcpEnabled;
        }
    }
    // A refresh may report both interface configuration and DNS. Apply DNS
    // independently so the interface branch cannot mask a fresh GetDNS result.
    if (dnsUpdated)
        merged.ipv4DnsServer = observation.ipv4DnsServer;
    if (verifiedObservation && !observation.onvifEndpoint.isEmpty())
        merged.onvifEndpoint = observation.onvifEndpoint;
    if (verifiedObservation && !observation.interfaceName.isEmpty())
        merged.interfaceName = observation.interfaceName;
    if (!observation.lastSeenAt.isEmpty()) {
        // A timestamp supplied by the current observation supersedes the
        // historical/stale reachability state loaded from persistent inventory.
        merged.lastSeenAt = observation.lastSeenAt;
        if (!observation.reachabilityStatus.isEmpty())
            merged.reachabilityStatus = observation.reachabilityStatus;
        if (!observation.reachabilityCheckedAt.isEmpty())
            merged.reachabilityCheckedAt = observation.reachabilityCheckedAt;
        if (!observation.lastSuccessfulResponseAt.isEmpty())
            merged.lastSuccessfulResponseAt = observation.lastSuccessfulResponseAt;
    } else {
        if (merged.reachabilityStatus == QStringLiteral("Not checked") &&
            observation.reachabilityStatus != QStringLiteral("Not checked"))
            merged.reachabilityStatus = observation.reachabilityStatus;
        if (merged.reachabilityCheckedAt.isEmpty())
            merged.reachabilityCheckedAt = observation.reachabilityCheckedAt;
        if (merged.lastSuccessfulResponseAt.isEmpty())
            merged.lastSuccessfulResponseAt = observation.lastSuccessfulResponseAt;
    }

    appendUnique(merged.discoverySources, observation.discoverySources);
    if (observation.discoverySources.contains(QStringLiteral("ONVIF GetCapabilities")))
        merged.capabilities = observation.capabilities;
    else
        appendUnique(merged.capabilities, observation.capabilities);
    appendUnique(merged.openPorts, observation.openPorts);

    // A confirmed protocol observation upgrades a TCP-only candidate.
    if (verifiedObservation)
        merged.isCandidate = false;
    // ONVIF does not define activation state. Only a trusted source that
    // actually reports a known state may replace the inventory value.
    if (verifiedObservation && isKnownValue(observation.activationState))
        merged.activationState = observation.activationState;
    return merged;
}
}
