#include "ip_conflict_probe.h"

#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QtGlobal>

#ifdef Q_OS_WIN
#  include <winsock2.h>
#  include <iphlpapi.h>
#endif

namespace {
bool isIpv4(const QString &text, QHostAddress *parsed = nullptr)
{
    QHostAddress address;
    if (!address.setAddress(text.trimmed()) ||
        address.protocol() != QAbstractSocket::IPv4Protocol)
        return false;
    if (parsed) *parsed = address;
    return true;
}

IpAddressProbeResult unknown(const QString &reason)
{
    return {IpAddressProbeState::Unknown, reason};
}
}

IpAddressProbeResult IpConflictProbe::probe(const QString &targetAddress,
                                            const QString &interfaceName,
                                            const QString &arpingProgram)
{
    QHostAddress target;
    if (!isIpv4(targetAddress, &target))
        return unknown(QStringLiteral("ARP probe requires a valid IPv4 target."));
    if (interfaceName.trimmed().isEmpty())
        return unknown(QStringLiteral("Select a network interface before probing."));
    const QNetworkInterface networkInterface = QNetworkInterface::interfaceFromName(interfaceName.trimmed());
    if (!networkInterface.isValid() || !(networkInterface.flags() & QNetworkInterface::IsUp) ||
        !(networkInterface.flags() & QNetworkInterface::IsRunning))
        return unknown(QStringLiteral("The selected network interface is unavailable or not running."));

    bool inSelectedSubnet = false;
    for (const QNetworkAddressEntry &entry : networkInterface.addressEntries()) {
        if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
            entry.netmask().isNull())
            continue;
        if (entry.ip() == target)
            return {IpAddressProbeState::Conflict,
                    QStringLiteral("Target address belongs to this computer's selected interface.")};
        const int prefix = entry.prefixLength();
        if (!target.isInSubnet(entry.ip(), prefix))
            continue;
        inSelectedSubnet = true;

        // For ordinary IPv4 subnets, network and directed-broadcast addresses
        // are not assignable host addresses. Never report either as available.
        // /31 point-to-point links have two usable endpoints; /32 has no
        // additional host address to probe.
        if (prefix >= 1 && prefix <= 30) {
            const quint32 mask = 0xffffffffU << (32 - prefix);
            const quint32 candidate = target.toIPv4Address();
            const quint32 network = entry.ip().toIPv4Address() & mask;
            const quint32 broadcast = network | ~mask;
            if (candidate == network || candidate == broadcast)
                return unknown(QStringLiteral("Target is the network or directed-broadcast address for the selected subnet; no probe was sent."));
        }
    }
    if (!inSelectedSubnet)
        return unknown(QStringLiteral("Target is not on an IPv4 subnet directly attached to the selected interface; no probe was sent."));

#ifdef Q_OS_WIN
    // Select a source address from the requested interface. SendARP proves
    // occupancy when it resolves a MAC; absence of a reply is inconclusive.
    const QNetworkAddressEntry *sourceEntry = nullptr;
    for (const QNetworkAddressEntry &entry : networkInterface.addressEntries()) {
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol &&
            !entry.netmask().isNull() && target.isInSubnet(entry.ip(), entry.prefixLength())) {
            sourceEntry = &entry;
            break;
        }
    }
    if (!sourceEntry)
        return unknown(QStringLiteral("No usable source IPv4 address exists on the selected interface."));
    const ULONG destination = htonl(target.toIPv4Address());
    const ULONG source = htonl(sourceEntry->ip().toIPv4Address());
    ULONG hardwareAddress[2] = {};
    ULONG hardwareAddressLength = sizeof(hardwareAddress);
    const DWORD result = SendARP(destination, source, hardwareAddress, &hardwareAddressLength);
    if (result == NO_ERROR && hardwareAddressLength > 0) {
        return {IpAddressProbeState::Conflict,
                QStringLiteral("Windows resolved an ARP hardware address for %1 on the selected interface; treat the address as occupied.")
                    .arg(target.toString())};
    }
    return unknown(QStringLiteral("Windows SendARP did not obtain a hardware address (error %1). No vacancy conclusion is possible.")
                       .arg(static_cast<qulonglong>(result)));
#elif defined(Q_OS_LINUX)
    if (arpingProgram.trimmed().isEmpty())
        return unknown(QStringLiteral("The arping executable is not configured."));

    // No shell is used. The target and interface are passed as separate,
    // validated process arguments to avoid command injection.
    QProcess process;
    process.setProgram(arpingProgram.trimmed());
    process.setArguments({QStringLiteral("-D"), QStringLiteral("-c"),
                          QStringLiteral("2"), QStringLiteral("-w"),
                          QStringLiteral("3"), QStringLiteral("-I"),
                          interfaceName.trimmed(), target.toString()});
    process.start();
    if (!process.waitForStarted(1000))
        return unknown(QStringLiteral("Could not start arping. Install an iputils-compatible arping utility and check permissions."));
    if (!process.waitForFinished(4500)) {
        process.kill();
        process.waitForFinished(500);
        return unknown(QStringLiteral("ARP duplicate-address probe timed out; the address is not considered clear."));
    }

    const QString output = QString::fromLocal8Bit(process.readAllStandardOutput() +
                                                   process.readAllStandardError());
    const QString lower = output.toLower();
    const QRegularExpression positiveResponse(
        QStringLiteral("received\\s+[1-9][0-9]*\\s+response"));
    if (lower.contains(QStringLiteral("reply from")) ||
        lower.contains(QStringLiteral("unicast reply")) ||
        lower.contains(QStringLiteral("duplicate address detected")) ||
        positiveResponse.match(lower).hasMatch())
        return {IpAddressProbeState::Conflict,
                QStringLiteral("An ARP response was received for %1 on %2. %3")
                    .arg(target.toString(), interfaceName, output.trimmed())};

    // iputils arping -D returns exit code 0 only when no duplicate is found.
    // Require its explicit zero-response summary as well; exit status alone
    // is insufficient because other arping implementations differ.
    const bool explicitNoReplies =
        lower.contains(QStringLiteral("received 0 response")) ||
        lower.contains(QStringLiteral("received 0 packet"));
    if (process.exitStatus() == QProcess::NormalExit &&
        process.exitCode() == 0 && explicitNoReplies) {
        return {IpAddressProbeState::Clear,
                QStringLiteral("iputils ARP duplicate-address detection reported zero replies on %1.")
                    .arg(interfaceName)};
    }

    return unknown(QStringLiteral("ARP probe result was inconclusive (exit %1, status %2): %3")
                       .arg(process.exitCode())
                       .arg(process.exitStatus() == QProcess::NormalExit
                                ? QStringLiteral("normal") : QStringLiteral("crashed"),
                            output.trimmed()));
#elif defined(Q_OS_MACOS)
    Q_UNUSED(arpingProgram)
    // macOS does not expose a portable unprivileged DAD API to this process.
    // A resolved neighbour-cache entry is positive occupancy evidence only;
    // a missing/incomplete entry remains Unknown and never means "free".
    QProcess process;
    process.setProgram(QStringLiteral("/usr/sbin/arp"));
    process.setArguments({QStringLiteral("-n"), target.toString()});
    process.start();
    if (!process.waitForStarted(1000))
        return unknown(QStringLiteral("Could not start the macOS ARP cache lookup."));
    if (!process.waitForFinished(1500)) {
        process.kill();
        process.waitForFinished(250);
        return unknown(QStringLiteral("macOS ARP cache lookup timed out; vacancy is not established."));
    }
    const QString output = QString::fromLocal8Bit(process.readAllStandardOutput() +
                                                   process.readAllStandardError());
    static const QRegularExpression resolvedMac(
        QStringLiteral(R"(\\bat\\s+([0-9a-f]{2}:){5}[0-9a-f]{2}\\b)"),
        QRegularExpression::CaseInsensitiveOption);
    if (process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0 &&
        resolvedMac.match(output).hasMatch() &&
        !output.contains(QStringLiteral("incomplete"), Qt::CaseInsensitive)) {
        return {IpAddressProbeState::Conflict,
                QStringLiteral("macOS has a resolved ARP neighbour entry for %1 on the selected network. Treat it as occupied; the cache entry may be stale and requires manual confirmation. %2")
                    .arg(target.toString(), output.trimmed())};
    }
    return unknown(QStringLiteral("macOS has no usable resolved ARP cache entry for %1. This is not proof that the address is free. %2")
                       .arg(target.toString(), output.trimmed()));
#else
    Q_UNUSED(arpingProgram)
    return unknown(QStringLiteral("A validated interface-scoped ARP duplicate-address backend is not available on this platform."));
#endif
}
