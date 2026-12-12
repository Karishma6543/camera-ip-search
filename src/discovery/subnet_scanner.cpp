#include "subnet_scanner.h"

#include <QNetworkAddressEntry>
#include <QTimer>
#include <algorithm>
#include <QSet>

namespace {
constexpr int kConnectTimeoutMs = 450;
// Common management, printing, file-sharing and camera services. Port 25001
// is listed for CPUNC in the official CP PLUS Orange NVR manual. A positive TCP
// response only creates an unverified candidate; it does not identify a vendor.
const QVector<quint16> kCommonDevicePorts{
    22, 23, 53, 80, 81, 135, 139, 443, 445, 515, 554, 631,
    2869, 3389, 5000, 5001, 5357, 7547, 8000, 8001, 8080, 8081,
    8443, 8554, 8899, 9000, 9100, 25001, 34567, 37777
};
}

SubnetScanner::SubnetScanner(QObject *parent) : QObject(parent)
{
    scheduler_.setInterval(5);
    connect(&scheduler_, &QTimer::timeout, this, &SubnetScanner::schedule);
}

bool SubnetScanner::isRunning() const { return running_; }

QString SubnetScanner::probeIdentityKey(const QString &ipv4Address, quint16 port)
{
    return ipv4Address + QLatin1Char('|') + QString::number(port);
}

bool SubnetScanner::appendOpenPort(DeviceRecord &device, quint16 port)
{
    const QString value = QString::number(port);
    if (device.openPorts.contains(value)) return false;
    device.openPorts.append(value);
    return true;
}

bool SubnetScanner::isUsableSubnet(const QNetworkAddressEntry &entry)
{
    if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
        entry.prefixLength() < 1 || entry.prefixLength() > 32 ||
        entry.ip().isNull() || entry.ip().isLoopback() || entry.ip().isMulticast())
        return false;

    const quint32 ip = entry.ip().toIPv4Address();
    if (ip == 0U || ip == 0xffffffffU) return false;
    const quint32 prefixMask = 0xffffffffU << (32 - entry.prefixLength());
    if (entry.netmask().protocol() != QAbstractSocket::IPv4Protocol ||
        entry.netmask().toIPv4Address() != prefixMask)
        return false;

    const quint32 network = ip & prefixMask;
    const quint32 broadcast = network | ~prefixMask;
    return broadcast > network &&
           (broadcast - network) > 1U &&
           ip > network && ip < broadcast;
}

bool SubnetScanner::start(const QNetworkInterface &interface,
                          const QNetworkAddressEntry &entry,
                          quint32 maxHosts)
{
    return start(QVector<InterfaceTarget>{{interface, entry}}, maxHosts);
}

bool SubnetScanner::start(const QVector<InterfaceTarget> &targets, quint32 maxHosts)
{
    if (running_ || targets.isEmpty()) return false;

    cancel();
    pending_.clear();
    active_.clear();
    discoveredCandidates_.clear();
    candidates_ = 0;
    completedProbes_ = 0;
    totalProbes_ = 0;
    noResponseProbes_ = 0;
    sourceBindFailures_ = 0;

    const quint32 scanLimit = maxHosts == 0 ? 4096U : qMin(maxHosts, 4096U);
    QSet<QString> queued;
    int acceptedSubnets = 0;

    for (const InterfaceTarget &target : targets) {
        const QNetworkInterface &interface = target.interface;
        const QNetworkAddressEntry &entry = target.address;
        const auto flags = interface.flags();
        if (!interface.isValid() ||
            !flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack) ||
            !isUsableSubnet(entry))
            continue;

        bool belongsToInterface = false;
        for (const QNetworkAddressEntry &configured : interface.addressEntries()) {
            if (configured.ip() == entry.ip() &&
                configured.prefixLength() == entry.prefixLength()) {
                belongsToInterface = true;
                break;
            }
        }
        if (!belongsToInterface) continue;

        const quint32 prefixMask = 0xffffffffU << (32 - entry.prefixLength());
        const quint32 ip = entry.ip().toIPv4Address();
        const quint32 network = ip & prefixMask;
        const quint32 broadcast = network | ~prefixMask;
        if (broadcast <= network || (broadcast - network) <= 1U ||
            ip <= network || ip >= broadcast)
            continue;

        const quint32 first = network + 1U;
        const quint32 last = broadcast - 1U;
        const quint32 hostCount = last - first + 1U;
        if (maxHosts == 0 && hostCount > scanLimit) {
            emit statusChanged(tr("Subnet %1 on %2 contains %3 hosts; full scans are limited to 4096 hosts and this subnet was skipped.")
                                   .arg(entry.ip().toString(), interface.humanReadableName())
                                   .arg(hostCount));
            continue;
        }

        quint32 scanFirst = first;
        quint32 scanLast = last;
        if (hostCount > scanLimit) {
            const quint32 halfWindow = scanLimit / 2U;
            if (ip > first + halfWindow)
                scanFirst = ip - halfWindow;
            if (scanFirst > last - scanLimit + 1U)
                scanFirst = last - scanLimit + 1U;
            scanLast = scanFirst + scanLimit - 1U;
        }

        for (quint32 host = scanFirst;; ++host) {
            if (host != ip) {
                const QString address = QHostAddress(host).toString();
                for (quint16 port : kCommonDevicePorts) {
                    // A target host/port is one probe even when overlapping interface
                    // prefixes describe the same address range. Keep the first
                    // validated source address so the probe is not duplicated.
                    const QString key = probeIdentityKey(address, port);
                    if (queued.contains(key)) continue;
                    queued.insert(key);
                    pending_.append({address, port, entry.ip(), interface.humanReadableName()});
                }
            }
            if (host == scanLast) break;
        }
        ++acceptedSubnets;
        emit statusChanged(tr("Queued a bounded scan of %1 host address(es) on %2.")
                               .arg(scanLast - scanFirst + 1U)
                               .arg(interface.humanReadableName()));
    }

    if (pending_.isEmpty()) {
        emit statusChanged(tr("No eligible IPv4 subnet addresses were available to scan. Check the selected adapter, IPv4 address and subnet mask."));
        return false;
    }

    totalProbes_ = pending_.size();
    emit statusChanged(tr("Scanning %1 interface subnet(s): %2 TCP connection checks queued.")
                           .arg(acceptedSubnets).arg(totalProbes_));
    emit progressChanged(completedProbes_, totalProbes_, candidates_);
    running_ = true;
    scheduler_.start();
    schedule();
    return true;
}

void SubnetScanner::cancel()
{
    if (!running_ && active_.isEmpty()) return;
    scheduler_.stop();
    running_ = false;
    pending_.clear();
    const auto probes = active_;
    active_.clear();
    for (const Probe &probe : probes) {
        if (probe.timeout) probe.timeout->stop();
        if (probe.socket) {
            probe.socket->abort();
            probe.socket->deleteLater();
        }
        if (probe.timeout) probe.timeout->deleteLater();
    }
    emit statusChanged(tr("Subnet scan cancelled."));
    emit cancelled(candidates_);
}

void SubnetScanner::schedule()
{
    if (!running_) return;
    while (active_.size() < maxConcurrent_ && !pending_.isEmpty()) {
        const PendingProbe task = pending_.takeLast();
        launchProbe(task);
    }
    finishIfDone();
}

void SubnetScanner::launchProbe(const PendingProbe &task)
{
    auto *socket = new QTcpSocket(this);
    auto *timeout = new QTimer(this);
    timeout->setSingleShot(true);
    active_.append({socket, timeout, task.ip, task.port, task.interfaceName});

    connect(socket, &QTcpSocket::connected, this, [this, socket] {
        completeProbe(socket, true);
    });
    connect(socket, &QTcpSocket::errorOccurred, this, [this, socket](QAbstractSocket::SocketError) {
        completeProbe(socket, false);
    });
    connect(timeout, &QTimer::timeout, this, [this, socket] {
        completeProbe(socket, false);
    });
    timeout->start(kConnectTimeoutMs);
    // Bind the source address before connecting so the OS cannot route a
    // multi-NIC scan through a different adapter.
    if (!socket->bind(task.sourceAddress)) {
        ++sourceBindFailures_;
        completeProbe(socket, false);
        return;
    }
    socket->connectToHost(QHostAddress(task.ip), task.port);
}

void SubnetScanner::completeProbe(QTcpSocket *socket, bool connected)
{
    auto it = std::find_if(active_.begin(), active_.end(),
                           [socket](const Probe &probe) { return probe.socket == socket; });
    if (it == active_.end()) return;

    const QString ip = it->ip;
    const quint16 port = it->port;
    const QString interfaceName = it->interfaceName;
    if (it->timeout) {
        it->timeout->stop();
        it->timeout->deleteLater();
    }
    if (socket) {
        socket->abort();
        socket->deleteLater();
    }
    active_.erase(it);
    ++completedProbes_;
    if (!connected) ++noResponseProbes_;
    emit progressChanged(completedProbes_, totalProbes_, candidates_);

    if (connected) {
        auto it = discoveredCandidates_.find(ip);
        if (it == discoveredCandidates_.end()) {
            DeviceRecord candidate;
            candidate.id = ip;
            candidate.ipAddress = ip;
            candidate.manufacturer = QStringLiteral("Unknown");
            candidate.model = QStringLiteral("Unverified network device");
            candidate.activationState = QStringLiteral("Unverified");
            candidate.discoverySources << QStringLiteral("Local subnet TCP scan");
            candidate.interfaceName = interfaceName;
            appendOpenPort(candidate, port);
            candidate.isCandidate = true;
            it = discoveredCandidates_.insert(ip, candidate);
            ++candidates_;
            emit candidateFound(it.value());
        } else {
            if (it->interfaceName.isEmpty()) it->interfaceName = interfaceName;
            if (appendOpenPort(it.value(), port))
                emit candidateFound(it.value());
        }
    }

    if (running_) {
        schedule();
        if (pending_.isEmpty() && active_.isEmpty()) finishIfDone();
    }
}

void SubnetScanner::finishIfDone()
{
    if (!running_ || !pending_.isEmpty() || !active_.isEmpty()) return;
    scheduler_.stop();
    running_ = false;
    if (candidates_ == 0) {
        emit statusChanged(tr("Subnet scan complete: no TCP service responded across %1 checks. "
                              "%2 source-address bind failure(s) occurred. "
                              "Closed/filtered ports do not prove a device is absent; check the selected NIC, subnet and firewall.")
                               .arg(totalProbes_).arg(sourceBindFailures_));
    } else {
        emit statusChanged(tr("Subnet scan complete. %1 unverified candidate(s) found from %2 checks; %3 had no TCP response and %4 source binds failed.")
                               .arg(candidates_).arg(totalProbes_).arg(noResponseProbes_).arg(sourceBindFailures_));
    }
    emit finished(candidates_);
}
