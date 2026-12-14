#include "subnet_scanner.h"

#include <QNetworkAddressEntry>
#include <QTimer>
#include <algorithm>
#include <QSet>
#include <QProcess>

namespace {
constexpr int kConnectTimeoutMs = 450;
constexpr int kIcmpTimeoutMs = 900;
// Common management, printing, file-sharing and camera services. Port 25001
// is listed for CPUNC in the official CP PLUS Orange NVR manual. A positive TCP
// response only creates an unverified candidate; it does not identify a vendor.
const QVector<quint16> kFastDevicePorts{
    80, 443, 554, 8000, 8080, 8554, 8899, 34567, 37777, 25001
};
const QVector<quint16> kDeepDevicePorts{
    22, 23, 53, 81, 135, 139, 445, 515, 631, 2869, 3389,
    5000, 5001, 5357, 7547, 8001, 8081, 8443, 9000, 9100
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

QString SubnetScanner::hostIdentityKey(const QString &ipv4Address,
                                               const QString &interfaceName)
{
    return interfaceName.trimmed() + QLatin1Char('|') + ipv4Address.trimmed();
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
                          quint32 maxHosts, bool includeDeepScan)
{
    return start(QVector<InterfaceTarget>{{interface, entry}}, maxHosts, includeDeepScan);
}

bool SubnetScanner::start(const QVector<InterfaceTarget> &targets, quint32 maxHosts,
                          bool includeDeepScan)
{
    if (running_ || targets.isEmpty()) return false;

    cancel();
    pending_.clear();
    pendingDeep_.clear();
    pendingIcmp_.clear();
    active_.clear();
    activeIcmp_.clear();
    discoveredCandidates_.clear();
    candidates_ = 0;
    completedProbes_ = 0;
    totalProbes_ = 0;
    noResponseProbes_ = 0;
    sourceBindFailures_ = 0;

    const quint32 scanLimit = maxHosts == 0 ? 1024U : qMin(maxHosts, 1024U);
    QSet<QString> queued;
    QSet<QString> queuedHosts;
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
            emit statusChanged(tr("Subnet %1 on %2 contains %3 hosts; full scans are limited to 1024 hosts and this subnet was skipped.")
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
                const QString hostKey = hostIdentityKey(address, interface.name());
                if (!queuedHosts.contains(hostKey)) {
                    queuedHosts.insert(hostKey);
                    pendingIcmp_.append({address, entry.ip(), interface.name()});
                }
                // Queue only fast, camera-relevant services first. Less common
                // management/printing ports are deferred until the fast phase ends.
                for (quint16 port : kFastDevicePorts) {
                    const QString key = interface.name() + QLatin1Char('|') +
                        probeIdentityKey(address, port);
                    if (queued.contains(key)) continue;
                    queued.insert(key);
                    pending_.append({address, port, entry.ip(), interface.name()});
                }
                if (includeDeepScan) {
                    for (quint16 port : kDeepDevicePorts) {
                        const QString key = interface.name() + QLatin1Char('|') +
                            probeIdentityKey(address, port);
                        if (queued.contains(key)) continue;
                        queued.insert(key);
                        pendingDeep_.append({address, port, entry.ip(), interface.name()});
                    }
                }
            }
            if (host == scanLast) break;
        }
        ++acceptedSubnets;
        emit statusChanged(tr("Queued a bounded scan of %1 host address(es) on %2.")
                               .arg(scanLast - scanFirst + 1U)
                               .arg(interface.humanReadableName()));
    }

    if (pending_.isEmpty() && pendingIcmp_.isEmpty()) {
        emit statusChanged(tr("No eligible IPv4 subnet addresses were available to scan. Check the selected adapter, IPv4 address and subnet mask."));
        return false;
    }

    totalProbes_ = pending_.size() + pendingDeep_.size() + pendingIcmp_.size();
    emit phaseChanged(tr("Fast discovery"));
    if (includeDeepScan) {
        emit statusChanged(tr("Fast scan started across %1 subnet(s): %2 ICMP checks, %3 priority TCP checks and %4 deep checks queued.")
                               .arg(acceptedSubnets).arg(pendingIcmp_.size()).arg(pending_.size()).arg(pendingDeep_.size()));
    } else {
        emit statusChanged(tr("Fast-only discovery started across %1 subnet(s): %2 ICMP checks and %3 priority TCP checks queued; deep-port checks are deferred to Scan subnet.")
                               .arg(acceptedSubnets).arg(pendingIcmp_.size()).arg(pending_.size()));
    }
    emit progressChanged(completedProbes_, totalProbes_, candidates_);
    running_ = true;
    scheduler_.start();
    schedule();
    return true;
}

void SubnetScanner::cancel()
{
    if (!running_ && active_.isEmpty() && activeIcmp_.isEmpty() &&
        pending_.isEmpty() && pendingIcmp_.isEmpty()) return;
    scheduler_.stop();
    running_ = false;
    pending_.clear();
    pendingDeep_.clear();
    const auto probes = active_;
    active_.clear();
    const auto icmpProbes = activeIcmp_;
    activeIcmp_.clear();
    pendingIcmp_.clear();
    for (const IcmpProbe &probe : icmpProbes) {
        if (probe.process) {
            probe.process->kill();
            probe.process->waitForFinished(100);
            probe.process->deleteLater();
        }
    }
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

    // Interleave ICMP and TCP work. Launching the entire ICMP queue first can
    // delay TCP-only cameras for minutes on large subnets where echo is blocked.
    if (pending_.isEmpty() && pendingIcmp_.isEmpty() &&
        active_.isEmpty() && activeIcmp_.isEmpty() && !pendingDeep_.isEmpty()) {
        pending_.swap(pendingDeep_);
        emit phaseChanged(tr("Deep scan"));
        emit statusChanged(tr("Fast scan complete. Continuing with %1 lower-priority service checks.")
                               .arg(pending_.size()));
    }
    while (active_.size() + activeIcmp_.size() < maxConcurrent_ &&
           (!pendingIcmp_.isEmpty() || !pending_.isEmpty())) {
        const bool launchIcmp = !pendingIcmp_.isEmpty() &&
            (preferIcmp_ || pending_.isEmpty());
        if (launchIcmp) {
            const PendingIcmpProbe task = pendingIcmp_.takeLast();
            launchIcmpProbe(task);
            preferIcmp_ = false;
        } else if (!pending_.isEmpty()) {
            const PendingProbe task = pending_.takeLast();
            launchProbe(task);
            preferIcmp_ = true;
        }
    }
    finishIfDone();
}

void SubnetScanner::launchIcmpProbe(const PendingIcmpProbe &task)
{
    auto *process = new QProcess(this);
    activeIcmp_.append({process, task.ip, task.interfaceName});
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this, [this, process](int exitCode, QProcess::ExitStatus status) {
        completeIcmpProbe(process, status == QProcess::NormalExit && exitCode == 0);
    });
    connect(process, &QProcess::errorOccurred, this,
            [this, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            completeIcmpProbe(process, false);
    });
#ifdef Q_OS_WIN
    process->setProgram(QStringLiteral("ping"));
    process->setArguments({QStringLiteral("-n"), QStringLiteral("1"),
                           QStringLiteral("-w"), QString::number(kIcmpTimeoutMs),
                           QStringLiteral("-S"), task.sourceAddress.toString(), task.ip});
#elif defined(Q_OS_MACOS)
    process->setProgram(QStringLiteral("/sbin/ping"));
    process->setArguments({QStringLiteral("-n"), QStringLiteral("-c"), QStringLiteral("1"),
                           QStringLiteral("-W"), QString::number(kIcmpTimeoutMs),
                           QStringLiteral("-S"), task.sourceAddress.toString(), task.ip});
#else
    process->setProgram(QStringLiteral("ping"));
    process->setArguments({QStringLiteral("-n"), QStringLiteral("-c"), QStringLiteral("1"),
                           QStringLiteral("-W"), QStringLiteral("1"),
                           QStringLiteral("-I"), task.sourceAddress.toString(), task.ip});
#endif
    process->start();
    QTimer::singleShot(kIcmpTimeoutMs + 250, process, [this, process] {
        const auto it = std::find_if(activeIcmp_.cbegin(), activeIcmp_.cend(),
            [process](const IcmpProbe &probe) { return probe.process == process; });
        if (it == activeIcmp_.cend()) return;
        process->kill();
        completeIcmpProbe(process, false);
    });
}

void SubnetScanner::completeIcmpProbe(QProcess *process, bool responded)
{
    auto it = std::find_if(activeIcmp_.begin(), activeIcmp_.end(),
        [process](const IcmpProbe &probe) { return probe.process == process; });
    if (it == activeIcmp_.end()) return;
    const QString ip = it->ip;
    const QString interfaceName = it->interfaceName;
    const QString key = hostIdentityKey(ip, interfaceName);
    activeIcmp_.erase(it);
    if (process) process->deleteLater();
    ++completedProbes_;
    if (responded) {
        auto candidate = discoveredCandidates_.find(key);
        if (candidate == discoveredCandidates_.end()) {
            DeviceRecord record;
            record.id = key;
            record.ipAddress = ip;
            record.manufacturer = QStringLiteral("Unknown");
            record.model = QStringLiteral("Unverified network device");
            record.activationState = QStringLiteral("Unverified");
            record.discoverySources << QStringLiteral("ICMP echo");
            record.interfaceName = interfaceName;
            record.isCandidate = true;
            candidate = discoveredCandidates_.insert(key, record);
            ++candidates_;
        } else if (!candidate->discoverySources.contains(QStringLiteral("ICMP echo"))) {
            candidate->discoverySources << QStringLiteral("ICMP echo");
        }
        emit candidateFound(candidate.value());
    } else {
        ++noResponseProbes_;
    }
    emit progressChanged(completedProbes_, totalProbes_, candidates_);
    if (running_) {
        schedule();
        if (pending_.isEmpty() && pendingIcmp_.isEmpty() &&
            active_.isEmpty() && activeIcmp_.isEmpty())
            finishIfDone();
    }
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
    const QString key = candidateIdentityKey(ip, interfaceName);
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
        auto it = discoveredCandidates_.find(key);
        if (it == discoveredCandidates_.end()) {
            DeviceRecord candidate;
            candidate.id = key;
            candidate.ipAddress = ip;
            candidate.manufacturer = QStringLiteral("Unknown");
            candidate.model = QStringLiteral("Unverified network device");
            candidate.activationState = QStringLiteral("Unverified");
            candidate.discoverySources << QStringLiteral("Local subnet TCP scan");
            candidate.interfaceName = interfaceName;
            appendOpenPort(candidate, port);
            candidate.isCandidate = true;
            it = discoveredCandidates_.insert(key, candidate);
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
    if (!running_ || !pending_.isEmpty() || !pendingDeep_.isEmpty() || !pendingIcmp_.isEmpty() ||
        !active_.isEmpty() || !activeIcmp_.isEmpty()) return;
    scheduler_.stop();
    running_ = false;
    if (candidates_ == 0) {
        emit statusChanged(tr("Subnet scan complete: no ICMP or TCP response across %1 checks. "
                              "%2 TCP source-address bind failure(s) occurred. "
                              "ICMP may be blocked and closed/filtered TCP ports do not prove a device is absent; check the selected NIC, subnet, VLAN and firewall.")
                               .arg(totalProbes_).arg(sourceBindFailures_));
    } else {
        emit statusChanged(tr("Subnet scan complete. %1 unverified candidate(s) found from %2 ICMP/TCP checks; %3 checks had no response and %4 TCP source binds failed.")
                               .arg(candidates_).arg(totalProbes_).arg(noResponseProbes_).arg(sourceBindFailures_));
    }
    emit phaseChanged(tr("Complete"));
    emit finished(candidates_);
}
