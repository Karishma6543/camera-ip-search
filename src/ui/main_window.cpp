#if defined(_WIN32)
// Use compiler platform macros here: Qt's Q_OS_WIN is not defined until Qt headers load.
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
// Windows headers define `interface` as a macro (for COM declarations),
// which collides with Qt's QNetworkInterface identifiers throughout this TU.
#ifdef interface
#undef interface
#endif
#elif defined(__linux__)
#include <QTextStream>
#endif
#include "main_window.h"
#include "camera_browser_dialog.h"
#include "camera_live_view_dialog.h"
#include "core/diagnostic_log.h"
#include "core/device_identity.h"
#include "core/device_classifier.h"
#include "core/operation_compatibility.h"
#include "app/ip_assignment_preflight.h"

#include "discovery/camera_web_endpoint_detector.h"
#include "discovery/discovery_service.h"
#include "discovery/subnet_scanner.h"
#include "discovery/reachability_checker.h"
#include "discovery/ip_conflict_probe.h"
#include "discovery/safe_subnet_recovery.h"
#include "adapters/network_config_validator.h"

#include <QAbstractItemView>
#include <QCoreApplication>
#include <QColor>
#include <QFont>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTabBar>
#include <QStackedWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QStandardPaths>
#include <QDir>
#include <QInputDialog>
#include <QAuthenticator>
#include <QMessageBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QDesktopServices>
#include <QUrl>
#include <QHostAddress>
#include <QClipboard>
#include <QApplication>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QStringConverter>
#include <QTextStream>
#include <QDateTime>
#include <QSysInfo>
#include <QSaveFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QMenu>
#include <QAction>
#include <QProgressBar>
#include <QPainter>
#include <QPixmap>
#include <QPainterPath>
#include <QRadialGradient>
#include <QPaintEvent>
#include <QThread>
#include <QMetaObject>
#include <QPointer>
#include "oxita_theme.h"

namespace {
QLabel *mutedLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("muted"));
    label->setWordWrap(true);
    return label;
}
QPushButton *actionButton(const QString &text, QWidget *parent, bool primary = false)
{
    auto *button = new QPushButton(text, parent);
    if (primary) button->setObjectName(QStringLiteral("primaryButton"));
    return button;
}
QGroupBox *panel(const QString &title, QWidget *parent)
{
    auto *box = new QGroupBox(title, parent);
    box->setObjectName(QStringLiteral("actionPanel"));
    return box;
}

QString interfaceTypeLabel(QNetworkInterface::InterfaceType type)
{
    switch (type) {
    case QNetworkInterface::Loopback: return QObject::tr("Loopback");
    case QNetworkInterface::Virtual: return QObject::tr("Virtual / possible VPN");
    case QNetworkInterface::Ethernet: return QObject::tr("Ethernet");
    case QNetworkInterface::Wifi: return QObject::tr("Wi-Fi");
    case QNetworkInterface::Unknown: return QObject::tr("Unknown adapter");
    }
    return QObject::tr("Unknown adapter");
}

QString interfaceForConflictProbe(const QString &requestedName, const QString &targetText)
{
    const QString requested = requestedName.trimmed();
    QHostAddress target;
    if (!target.setAddress(targetText.trimmed()) ||
        target.protocol() != QAbstractSocket::IPv4Protocol) return {};
    QString match;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        if (!requested.isEmpty() && interface.name() != requested) continue;
        const auto flags = interface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
                entry.prefixLength() < 1 || entry.prefixLength() > 32 ||
                !target.isInSubnet(entry.ip(), entry.prefixLength())) continue;
            if (!requested.isEmpty()) return interface.name();
            if (!match.isEmpty() && match != interface.name()) return {};
            match = interface.name();
        }
    }
    return match;
}

QString systemRouteDiagnostics(const QNetworkInterface &interface)
{
    QStringList details;
#ifdef Q_OS_WIN
    ULONG size = 16 * 1024;
    QByteArray storage(static_cast<qsizetype>(size), Qt::Uninitialized);
    ULONG status = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr,
        reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data()), &size);
    if (status == ERROR_BUFFER_OVERFLOW) {
        storage.resize(static_cast<qsizetype>(size));
        status = GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_PREFIX, nullptr,
            reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data()), &size);
    }
    if (status == NO_ERROR) {
        bool matchedAdapter = false;
        for (auto *adapter = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(storage.data());
             adapter; adapter = adapter->Next) {
            if (adapter->IfIndex != static_cast<ULONG>(interface.index())) continue;
            matchedAdapter = true;
            auto addressText = [](PIP_ADAPTER_DNS_SERVER_ADDRESS address) {
                QStringList values;
                for (auto *item = address; item; item = item->Next) {
                    if (!item->Address.lpSockaddr || item->Address.lpSockaddr->sa_family != AF_INET) continue;
                    const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(item->Address.lpSockaddr);
                    char buffer[INET_ADDRSTRLEN] = {};
                    if (InetNtopA(AF_INET, const_cast<IN_ADDR *>(&ipv4->sin_addr), buffer, sizeof(buffer)))
                        values << QString::fromLatin1(buffer);
                }
                return values;
            };
            QStringList gateways;
            for (auto *item = adapter->FirstGatewayAddress; item; item = item->Next) {
                if (!item->Address.lpSockaddr || item->Address.lpSockaddr->sa_family != AF_INET) continue;
                const auto *ipv4 = reinterpret_cast<const sockaddr_in *>(item->Address.lpSockaddr);
                char buffer[INET_ADDRSTRLEN] = {};
                if (InetNtopA(AF_INET, const_cast<IN_ADDR *>(&ipv4->sin_addr), buffer, sizeof(buffer)))
                    gateways << QString::fromLatin1(buffer);
            }
            details << QObject::tr("Default gateway: %1").arg(
                gateways.isEmpty() ? QObject::tr("Not reported") : gateways.join(QStringLiteral(", ")));
            if (adapter->Dhcpv4Server.lpSockaddr &&
                adapter->Dhcpv4Server.lpSockaddr->sa_family == AF_INET) {
                const auto *server = reinterpret_cast<const sockaddr_in *>(adapter->Dhcpv4Server.lpSockaddr);
                char buffer[INET_ADDRSTRLEN] = {};
                if (InetNtopA(AF_INET, const_cast<IN_ADDR *>(&server->sin_addr), buffer, sizeof(buffer)))
                    details << QObject::tr("DHCP server: %1").arg(QString::fromLatin1(buffer));
            }
            const auto dns = addressText(adapter->FirstDnsServerAddress);
            details << QObject::tr("DNS servers: %1").arg(
                dns.isEmpty() ? QObject::tr("Not reported") : dns.join(QStringLiteral(", ")));
            details << QObject::tr("DHCP client: %1").arg(adapter->Dhcpv4Enabled
                ? QObject::tr("Enabled") : QObject::tr("Disabled"));
            return details.join(QLatin1Char('\n'));
        }
        if (!matchedAdapter)
            details << QObject::tr("Gateway / DHCP / DNS: no matching Windows adapter record was returned.");
    } else {
        details << QObject::tr("Gateway / DHCP / DNS: Windows adapter details unavailable (error %1).").arg(status);
    }
#elif defined(Q_OS_LINUX)
    QFile routeFile(QStringLiteral("/proc/net/route"));
    if (routeFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream stream(&routeFile);
        (void)stream.readLine();
        bool foundDefault = false;
        while (!stream.atEnd()) {
            const QStringList fields = stream.readLine().simplified().split(QLatin1Char(' '));
            if (fields.size() < 4 || fields.at(0) != interface.name() ||
                fields.at(1) != QStringLiteral("00000000")) continue;
            bool flagsOk = false;
            const uint flags = fields.at(3).toUInt(&flagsOk, 16);
            if (!flagsOk || (flags & 0x1U) == 0) continue;
            bool gatewayOk = false;
            const uint gateway = fields.at(2).toUInt(&gatewayOk, 16);
            if (!gatewayOk) continue;
            const QString gatewayText = QStringLiteral("%1.%2.%3.%4")
                .arg(gateway & 0xffU).arg((gateway >> 8U) & 0xffU)
                .arg((gateway >> 16U) & 0xffU).arg((gateway >> 24U) & 0xffU);
            details << QObject::tr("Default gateway: %1").arg(gatewayText);
            foundDefault = true;
            break;
        }
        if (!foundDefault) details << QObject::tr("Default gateway: No default route on this interface");
    } else {
        details << QObject::tr("Default gateway: /proc/net/route is unavailable");
    }
    details << QObject::tr("DHCP state and per-interface DNS: not exposed by this read-only Linux route probe");
#elif defined(Q_OS_MACOS)
    // macOS exposes interface-scoped route and DHCP lease information through
    // read-only system utilities. Missing lease options remain Unknown; they
    // are never inferred to mean DHCP is disabled.
    QProcess routeProcess;
    routeProcess.start(QStringLiteral("/sbin/route"),
        {QStringLiteral("-n"), QStringLiteral("get"), QStringLiteral("-ifscope"),
         interface.name(), QStringLiteral("default")});
    if (routeProcess.waitForFinished(500) &&
        routeProcess.exitStatus() == QProcess::NormalExit &&
        routeProcess.exitCode() == 0) {
        const QString output = QString::fromLocal8Bit(routeProcess.readAllStandardOutput());
        const QRegularExpression gatewayExpression(
            QStringLiteral(R"(\bgateway:\s*((?:[0-9]{1,3}\.){3}[0-9]{1,3}))"),
            QRegularExpression::CaseInsensitiveOption);
        const auto match = gatewayExpression.match(output);
        QHostAddress gateway;
        if (match.hasMatch() && gateway.setAddress(match.captured(1)) &&
            gateway.protocol() == QAbstractSocket::IPv4Protocol)
            details << QObject::tr("Default gateway: %1").arg(gateway.toString());
        else
            details << QObject::tr("Default gateway: No IPv4 gateway reported for this interface.");
    } else {
        details << QObject::tr("Default gateway: Interface-scoped route lookup unavailable.");
    }

    QProcess leaseProcess;
    leaseProcess.start(QStringLiteral("/usr/sbin/ipconfig"),
        {QStringLiteral("getpacket"), interface.name()});
    const bool leaseAvailable = leaseProcess.waitForFinished(500) &&
        leaseProcess.exitStatus() == QProcess::NormalExit &&
        leaseProcess.exitCode() == 0;
    const QString leaseOutput = QString::fromLocal8Bit(leaseProcess.readAllStandardOutput());
    if (leaseAvailable) {
        details << QObject::tr("DHCP client: Enabled (DHCP lease packet available).");
        const QRegularExpression serverExpression(
            QStringLiteral(R"(server_identifier\s*\(ip\)\s*:\s*((?:[0-9]{1,3}\.){3}[0-9]{1,3}))"),
            QRegularExpression::CaseInsensitiveOption);
        const auto serverMatch = serverExpression.match(leaseOutput);
        QHostAddress server;
        if (serverMatch.hasMatch() && server.setAddress(serverMatch.captured(1)) &&
            server.protocol() == QAbstractSocket::IPv4Protocol)
            details << QObject::tr("DHCP server: %1").arg(server.toString());
        else
            details << QObject::tr("DHCP server: Not reported in the current lease packet.");
    } else {
        details << QObject::tr("DHCP client state: Unknown (no DHCP lease packet was returned).");
        details << QObject::tr("DHCP server: Unknown.");
    }

    QProcess dnsProcess;
    dnsProcess.start(QStringLiteral("/usr/sbin/ipconfig"),
        {QStringLiteral("getoption"), interface.name(), QStringLiteral("domain_name_server")});
    QStringList dnsServers;
    if (dnsProcess.waitForFinished(500) &&
        dnsProcess.exitStatus() == QProcess::NormalExit &&
        dnsProcess.exitCode() == 0) {
        const QString output = QString::fromLocal8Bit(dnsProcess.readAllStandardOutput());
        const QRegularExpression ipv4Expression(
            QStringLiteral(R"((?:[0-9]{1,3}\.){3}[0-9]{1,3})"));
        auto matches = ipv4Expression.globalMatch(output);
        while (matches.hasNext()) {
            QHostAddress address;
            const QString candidate = matches.next().captured(0);
            if (address.setAddress(candidate) &&
                address.protocol() == QAbstractSocket::IPv4Protocol &&
                !dnsServers.contains(address.toString()))
                dnsServers << address.toString();
        }
    }
    details << QObject::tr("DHCP-provided DNS servers: %1").arg(
        dnsServers.isEmpty() ? QObject::tr("Not reported") : dnsServers.join(QStringLiteral(", ")));
    details << QObject::tr("Static per-interface DNS configuration is not inferred by this DHCP-option probe.");
#else
    Q_UNUSED(interface);
    details << QObject::tr("Default gateway / DHCP / DNS details are not exposed by this platform adapter.");
#endif
    return details.join(QLatin1Char('\n'));
}

QString reservedIpv4Reason(const QString &candidate, const QTableWidget *table,
                           int excludedRow)
{
    QHostAddress parsed;
    if (!parsed.setAddress(candidate.trimmed()) ||
        parsed.protocol() != QAbstractSocket::IPv4Protocol)
        return {};
    const QString normalized = parsed.toString();
    if (table) {
        for (int row = 0; row < table->rowCount(); ++row) {
            if (row == excludedRow) continue;
            const auto *ipItem = table->item(row, 1);
            if (ipItem && QHostAddress(ipItem->text()).toString() == normalized)
                return QObject::tr("Address %1 is already assigned to another live device.").arg(normalized);
            if (ipItem && QHostAddress(ipItem->data(Qt::UserRole + 10).toString()).toString() == normalized)
                return QObject::tr("Address %1 is reported as another device's default gateway.").arg(normalized);
        }
    }
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol &&
                entry.ip().toString() == normalized)
                return QObject::tr("Address %1 is already assigned to this computer's %2 interface.")
                    .arg(normalized, interface.humanReadableName());
        }
    }
    return {};
}

QString localStorePath(const QString &name)
{
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (directory.isEmpty() || !QDir().mkpath(directory)) return {};
    return directory + QLatin1Char('/') + name;
}
bool readLocalArray(const QString &name, QJsonArray *array)
{
    if (!array) return false;
    const QString path = localStorePath(name);
    if (path.isEmpty()) return false;
    QFile file(path);
    if (!file.exists()) {
        *array = {};
        return true;
    }
    if (!file.open(QIODevice::ReadOnly)) return false;
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &error);
    if (error.error != QJsonParseError::NoError || !document.isArray())
        return false;
    *array = document.array();
    return true;
}
bool writeLocalArray(const QString &name, const QJsonArray &array)
{
    const QString path = localStorePath(name);
    if (path.isEmpty()) return false;

    // Never replace a damaged or unknown-format store with an empty snapshot.
    QFile existing(path);
    if (existing.exists()) {
        if (!existing.open(QIODevice::ReadOnly)) return false;
        QJsonParseError error;
        const QJsonDocument previous = QJsonDocument::fromJson(existing.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !previous.isArray())
            return false;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    if (file.write(QJsonDocument(array).toJson(QJsonDocument::Compact)) < 0) return false;
    return file.commit();
}
QString safePersistedUrl(const QString &value)
{
    QUrl url(value);
    if (!url.isValid() || url.scheme().isEmpty()) return {};
    url.setUserInfo(QString());
    return url.toString(QUrl::FullyEncoded);
}

QJsonObject deviceToJson(const DeviceRecord &d)
{
    QJsonObject o;
    o.insert("id",d.id); o.insert("userLabel",d.userLabel); o.insert("ipAddress",d.ipAddress);
    o.insert("macAddress",d.macAddress); o.insert("manufacturer",d.manufacturer); o.insert("model",d.model);
    o.insert("firmwareVersion",d.firmwareVersion); o.insert("hardwareId",d.hardwareId);
    o.insert("serialNumber",d.serialNumber); o.insert("deviceServiceUrl",safePersistedUrl(d.deviceServiceUrl));
    o.insert("networkSummary",d.networkSummary); o.insert("ipv4Address",d.ipv4Address);
    o.insert("ipv4SubnetMask",d.ipv4SubnetMask); o.insert("ipv4Gateway",d.ipv4Gateway);
    o.insert("ipv4DnsServer",d.ipv4DnsServer); o.insert("ipv4DhcpEnabled",d.ipv4DhcpEnabled);
    o.insert("ipv4ConfigurationKnown",d.ipv4ConfigurationKnown); o.insert("activationState",d.activationState);
    o.insert("capabilities",QJsonArray::fromStringList(d.capabilities));
    o.insert("discoverySources",QJsonArray::fromStringList(d.discoverySources));
    o.insert("interfaceName",d.interfaceName); o.insert("onvifEndpoint",safePersistedUrl(d.onvifEndpoint));
    o.insert("openPorts",QJsonArray::fromStringList(d.openPorts)); o.insert("isCandidate",d.isCandidate);
    o.insert("reachabilityStatus",QStringLiteral("Not checked")); o.insert("reachabilityCheckedAt",QString());
    o.insert("lastSuccessfulResponseAt",d.lastSuccessfulResponseAt); o.insert("lastSeenAt",d.lastSeenAt);
    return o; // Session-scoped networkInterfaceToken is intentionally excluded.
}
DeviceRecord deviceFromJson(const QJsonObject &o)
{
    DeviceRecord d;
    d.id=o.value("id").toString(); d.userLabel=o.value("userLabel").toString(); d.ipAddress=o.value("ipAddress").toString();
    d.macAddress=o.value("macAddress").toString(); d.manufacturer=o.value("manufacturer").toString(); d.model=o.value("model").toString();
    d.firmwareVersion=o.value("firmwareVersion").toString(); d.hardwareId=o.value("hardwareId").toString();
    d.serialNumber=o.value("serialNumber").toString(); d.deviceServiceUrl=o.value("deviceServiceUrl").toString();
    d.networkSummary=o.value("networkSummary").toString(); d.ipv4Address=o.value("ipv4Address").toString();
    d.ipv4SubnetMask=o.value("ipv4SubnetMask").toString(); d.ipv4Gateway=o.value("ipv4Gateway").toString();
    d.ipv4DnsServer=o.value("ipv4DnsServer").toString(); d.ipv4DhcpEnabled=o.value("ipv4DhcpEnabled").toBool();
    d.ipv4ConfigurationKnown=o.value("ipv4ConfigurationKnown").toBool(); d.activationState=o.value("activationState").toString("Unknown");
    for(const auto &v:o.value("capabilities").toArray()) if(v.isString()) d.capabilities<<v.toString();
    for(const auto &v:o.value("discoverySources").toArray()) if(v.isString()) d.discoverySources<<v.toString();
    d.interfaceName=o.value("interfaceName").toString(); d.onvifEndpoint=o.value("onvifEndpoint").toString();
    for(const auto &v:o.value("openPorts").toArray()) if(v.isString()) d.openPorts<<v.toString();
    d.isCandidate=false; d.reachabilityStatus=QStringLiteral("Not checked");
    d.lastSuccessfulResponseAt=o.value("lastSuccessfulResponseAt").toString(); d.lastSeenAt=o.value("lastSeenAt").toString();
    return d;
}
QString inventoryIdentity(const DeviceRecord &d)
{
    const QString mac = DeviceIdentity::normalizeMacAddress(d.macAddress);
    const QString serial = d.serialNumber.trimmed().toLower();
    const QString manufacturer = d.manufacturer.trimmed().toLower();
    const bool knownSerial = !serial.isEmpty() && serial != QStringLiteral("unknown") &&
        serial != QStringLiteral("n/a") && !serial.contains(QStringLiteral("unknown")) &&
        !serial.contains(QStringLiteral("unverified"));
    const bool knownManufacturer = !manufacturer.isEmpty() &&
        manufacturer != QStringLiteral("unknown") &&
        manufacturer != QStringLiteral("n/a") &&
        !manufacturer.contains(QStringLiteral("unknown")) &&
        !manufacturer.contains(QStringLiteral("unverified"));
    if (!mac.isEmpty()) {
        return QStringLiteral("mac:") + mac +
            (knownSerial
                 ? QStringLiteral("|serial:") + serial +
                       (knownManufacturer ? QStringLiteral("|vendor:") + manufacturer : QString())
                 : QString());
    }
    if (!serial.isEmpty() && !manufacturer.isEmpty() &&
        manufacturer != QStringLiteral("unknown") &&
        manufacturer != QStringLiteral("n/a") &&
        !manufacturer.contains(QStringLiteral("unknown"))) {
        return QStringLiteral("serial:") + manufacturer + QLatin1Char(':') + serial;
    }
    if (!d.onvifEndpoint.trimmed().isEmpty())
        return QStringLiteral("endpoint:") + d.onvifEndpoint.trimmed().toLower();
    if (!d.ipAddress.trimmed().isEmpty()) {
        return QStringLiteral("ip:%1|%2")
            .arg(d.interfaceName.trimmed(), d.ipAddress.trimmed());
    }
    return QStringLiteral("id:") + d.id;
}
}

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    Q_INIT_RESOURCE(oxita_branding);
    discovery_ = new DiscoveryService(this);
    subnetScanner_ = new SubnetScanner(this);
    reachabilityChecker_ = new ReachabilityChecker(this);
    buildUi();
    loadSavedInventory();
    refreshOperationHistory();
    populateInterfaces();
    updateLocalNetworkSummary();
    liveExpiryTimer_ = new QTimer(this);
    liveExpiryTimer_->setObjectName(QStringLiteral("liveDeviceExpiryTimer"));
    liveExpiryTimer_->setInterval(5000);
    connect(liveExpiryTimer_, &QTimer::timeout, this, [this] {
        if (!deviceTable_) return;
        const QDateTime now = QDateTime::currentDateTimeUtc();
        bool removed = false;
        for (int row = deviceTable_->rowCount() - 1; row >= 0; --row) {
            const auto *ip = deviceTable_->item(row, 1);
            const QDateTime lastSeen = ip
                ? QDateTime::fromString(ip->data(Qt::UserRole + 19).toString(), Qt::ISODateWithMs)
                : QDateTime{};
            // A TCP-only candidate is discovered once during a bounded sweep;
            // allow a longer session TTL than continuously refreshed UDP observations.
            const bool tcpCandidate = ip && ip->data(Qt::UserRole + 13).toBool();
            const bool subnetSweepActive = subnetScanner_ && subnetScanner_->isRunning();
            const qint64 expiryMs = tcpCandidate ? 120000 : 20000;
            if (!lastSeen.isValid() ||
                (lastSeen.msecsTo(now) > expiryMs && !(tcpCandidate && subnetSweepActive))) {
                deviceTable_->removeRow(row);
                removed = true;
            }
        }
        if (removed) {
            updateDeviceSummary();
            applyFilters();
            updateSelectedDevicePanel();
        }
    });
    liveExpiryTimer_->start();
    interfaceRefreshTimer_ = new QTimer(this);
    interfaceRefreshTimer_->setObjectName(QStringLiteral("interfaceRefreshTimer"));
    interfaceRefreshTimer_->setInterval(3000);
    connect(interfaceRefreshTimer_, &QTimer::timeout, this, &MainWindow::populateInterfaces);
    interfaceRefreshTimer_->start();
    updateStatus(tr("Ready — choose a local interface to discover currently connected devices."));
    connect(discovery_, &DiscoveryService::resultsCleared, this, [this] {
        if (deviceTable_) deviceTable_->setRowCount(0);
        updateDeviceSummary();
        updateSelectedDevicePanel();
        if (selectedDeviceSummary_) selectedDeviceSummary_->clear();
    });
    connect(discovery_, &DiscoveryService::deviceExpired, this, [this](const QString &ipAddress) {
        if (!deviceTable_) return;
        for (int row = deviceTable_->rowCount() - 1; row >= 0; --row) {
            const auto *ip = deviceTable_->item(row, 1);
            if (ip && ip->text().compare(ipAddress, Qt::CaseInsensitive) == 0)
                deviceTable_->removeRow(row);
        }
        updateDeviceSummary();
        applyFilters();
        updateSelectedDevicePanel();
    });
    connect(discovery_, &DiscoveryService::deviceFound, this, [this](const DeviceRecord &device) {
        upsertDevice(device);
        if (!pendingCameraVerificationActive_ || pendingCameraIdentityMatched_) return;
        if (DeviceIdentity::hasStrongMatch(pendingCameraVerification_, device)) {
            pendingCameraIdentityMatched_ = true;
            QStringList readback;
            QStringList changed;
            auto compareField = [&readback, &changed](const QString &label,
                                                       const QString &before,
                                                       const QString &after) {
                readback.append(QStringLiteral("%1: %2").arg(
                    label, after.isEmpty() ? QStringLiteral("Not reported") : after));
                if (!before.trimmed().isEmpty() && !after.trimmed().isEmpty() &&
                    before.trimmed() != after.trimmed())
                    changed.append(label);
            };
            compareField(tr("IP address"),
                pendingCameraVerification_.ipv4Address.isEmpty()
                    ? pendingCameraVerification_.ipAddress : pendingCameraVerification_.ipv4Address,
                device.ipv4Address.isEmpty() ? device.ipAddress : device.ipv4Address);
            if (pendingCameraVerification_.ipv4ConfigurationKnown &&
                device.ipv4ConfigurationKnown) {
                compareField(tr("Subnet mask"), pendingCameraVerification_.ipv4SubnetMask,
                             device.ipv4SubnetMask);
                compareField(tr("Gateway"), pendingCameraVerification_.ipv4Gateway,
                             device.ipv4Gateway);
                compareField(tr("DNS"), pendingCameraVerification_.ipv4DnsServer,
                             device.ipv4DnsServer);
                readback.append(tr("DHCP: %1").arg(
                    device.ipv4DhcpEnabled ? tr("Enabled") : tr("Disabled")));
                if (pendingCameraVerification_.ipv4DhcpEnabled != device.ipv4DhcpEnabled)
                    changed.append(tr("DHCP"));
            } else {
                readback.append(tr("Subnet mask / gateway / DNS / DHCP: baseline or fresh ONVIF data unavailable"));
            }
            const QString readbackSummary = tr("Fresh ONVIF network read-back: %1. %2")
                .arg(readback.join(QStringLiteral("; ")),
                     changed.isEmpty()
                         ? tr("No differences found in comparable fields.")
                         : tr("Changed fields: %1.").arg(changed.join(QStringLiteral(", "))));
            updateStatus(tr("The camera was rediscovered and matched using its previous identity evidence. %1 Initialization still requires device-side verification.")
                             .arg(readbackSummary));
            recordOperation(tr("Post-setup camera identity and network read-back"),
                            device.ipAddress, tr("Identity matched"),
                            tr("Rediscovered device matched by MAC, serial number or ONVIF endpoint. %1 Activation status is not inferred.")
                                .arg(readbackSummary));
        }
    });
    connect(discovery_, &DiscoveryService::statusChanged, this, &MainWindow::updateStatus);
    connect(discovery_, &DiscoveryService::authenticationRequested, this,
            [this](QAuthenticator *authenticator) {
        if (!authenticator) return;
        bool accepted = false;
        const QString username = QInputDialog::getText(this, tr("Camera authentication"),
            tr("Username for %1:").arg(authenticator->realm()), QLineEdit::Normal,
            QString(), &accepted);
        if (!accepted) {
            updateStatus(tr("Camera authentication cancelled; no credentials were stored."));
            return;
        }
        const QString password = QInputDialog::getText(this, tr("Camera authentication"),
            tr("Password:"), QLineEdit::Password, QString(), &accepted);
        if (!accepted) {
            updateStatus(tr("Camera authentication cancelled; no credentials were stored."));
            return;
        }
        authenticator->setUser(username);
        authenticator->setPassword(password);
        updateStatus(tr("Credentials are held for this application session only and are not saved to disk."));
    });
    connect(discovery_, &DiscoveryService::maintenanceOperationFinished, this,
            [this](const DeviceRecord &device, const QString &operation, bool succeeded,
                   const QString &message) {
        if (auto *button = findChild<QPushButton *>(QStringLiteral("factoryResetCameraButton"))) {
            button->setEnabled(false);
            button->setToolTip(tr("Disabled until factory-reset support is verified for this exact camera model and firmware."));
        }
        recordOperation(operation, device.ipAddress,
                        succeeded ? tr("Accepted") : tr("Failed"), message);
        refreshOperationHistory();
        updateStatus(message);
        if (succeeded) QMessageBox::information(this, tr("Camera maintenance request accepted"), message);
        else QMessageBox::warning(this, tr("Camera maintenance failed"), message);
    });
    connect(discovery_, &DiscoveryService::networkConfigurationFinished, this,
            [this](const DeviceRecord &updatedDevice, bool verified, const QString &message) {
        if (!bulkIpv4Running_) {
            const int row = selectedDeviceRow();
            const auto *ip = row >= 0 ? deviceTable_->item(row, 1) : nullptr;
            const bool ready = ip && deviceTable_->item(row, 8) &&
                deviceTable_->item(row, 8)->text().contains(QStringLiteral("ONVIF"), Qt::CaseInsensitive) &&
                !ip->data(Qt::UserRole + 3).toString().isEmpty() &&
                !ip->data(Qt::UserRole + 7).toString().isEmpty() &&
                ip->data(Qt::UserRole + 16).toBool();
            if (auto *button = findChild<QPushButton *>(QStringLiteral("applyStaticIpv4Button")))
                button->setEnabled(ready);
        }
        if (bulkIpv4Running_) {
            recordOperation(tr("Bulk static IPv4"), updatedDevice.ipAddress,
                            verified ? tr("Verified") : tr("Not verified"), message);
            if (verified) ++bulkIpv4Succeeded_;
            else ++bulkIpv4Failed_;
            ++bulkIpv4Next_;
            if (operationProgress_) {
                operationProgress_->setValue(bulkIpv4Next_);
                operationProgress_->setFormat(tr("Bulk IPv4 %1 / %2").arg(bulkIpv4Next_).arg(bulkIpv4Queue_.size()));
            }
            refreshOperationHistory();
            updateStatus(tr("Bulk IPv4 configuration: %1 / %2 completed.")
                             .arg(bulkIpv4Next_).arg(bulkIpv4Queue_.size()));
            startNextBulkIpv4Configuration();
            return;
        }
        recordOperation(tr("Static IPv4"), updatedDevice.ipAddress,
                        verified ? tr("Verified") : tr("Not verified"), message);
        refreshOperationHistory();
        if (!verified && message.contains(QStringLiteral("gateway change was not confirmed"),
                                             Qt::CaseInsensitive)) {
            QMessageBox recovery(this);
            recovery.setIcon(QMessageBox::Warning);
            recovery.setWindowTitle(tr("IP address verified — gateway needs attention"));
            recovery.setText(message);
            recovery.setInformativeText(
                tr("The camera is now recorded at %1. If the camera is no longer reachable from this computer, reconnect using the new address before attempting another change.")
                    .arg(updatedDevice.ipAddress));
            recovery.setDetailedText(
                tr("Suggested recovery steps:\n"
                   "1. Confirm that your computer is connected to the camera's new subnet.\n"
                   "2. Open the camera at %1 using a browser or ONVIF client.\n"
                   "3. Check the IPv4 address, subnet mask and default gateway on the camera.\n"
                   "4. Correct the gateway manually in the camera interface if it is still incorrect.\n"
                   "5. Return to this application and run discovery again.\n\n"
                   "The application does not automatically roll back a verified IP change.")
                    .arg(updatedDevice.ipAddress));
            recovery.setStandardButtons(QMessageBox::Ok);
            recovery.exec();
        } else {
            QMessageBox::information(this, verified ? tr("Network configuration verified")
                                                    : tr("Network configuration result"), message);
        }
        updateStatus(message);
    });
    connect(discovery_, &DiscoveryService::cancelled, this, [this](int count) {
        scanButton_->setText(tr("Discover cameras"));
        scanButton_->setEnabled(true);
        subnetScanButton_->setEnabled(true);
        if (operationProgress_) operationProgress_->hide();
        recordOperation(tr("Discovery"), interfaceSelector_ ? interfaceSelector_->currentText() : QString(),
                        tr("Cancelled"), tr("%1 device(s) found before cancellation").arg(count));
        refreshOperationHistory();
        if (pendingCameraVerificationActive_) {
            pendingCameraVerificationActive_ = false;
            pendingCameraIdentityMatched_ = false;
            ++pendingCameraVerificationGeneration_;
            updateStatus(tr("Post-setup discovery was cancelled. Camera initialization remains unverified."));
        } else {
            updateStatus(tr("Discovery stopped — %1 live device(s) cleared.").arg(count));
        }
    });
    connect(discovery_, &DiscoveryService::finished, this, [this](int count) {
        const bool tcpSweepRunning = subnetScanner_->isRunning();
        scanButton_->setText(tcpSweepRunning ? tr("Stop scan")
            : (discovery_->isRunning() ? tr("Stop discovery") : tr("Discover cameras")));
        scanButton_->setEnabled(true);
        subnetScanButton_->setEnabled(!discovery_->isRunning() && !tcpSweepRunning);
        if (operationProgress_ && !tcpSweepRunning) operationProgress_->hide();
        updateDeviceSummary();
        recordOperation(tr("Discovery"), interfaceSelector_ ? interfaceSelector_->currentText() : QString(), tr("Completed"), tr("%1 device(s) reported").arg(count));
        refreshOperationHistory();
        if (pendingCameraVerificationActive_) {
            const quint64 verificationGeneration = pendingCameraVerificationGeneration_;
            QTimer::singleShot(5000, this, [this, verificationGeneration] {
                if (!pendingCameraVerificationActive_ ||
                    pendingCameraVerificationGeneration_ != verificationGeneration)
                    return;
                const bool matched = pendingCameraIdentityMatched_;
                pendingCameraVerificationActive_ = false;
                pendingCameraIdentityMatched_ = false;
                updateStatus(matched
                    ? tr("Camera identity was rediscovered. Review its reported status and network details; activation is not marked complete without explicit device evidence.")
                    : tr("The selected camera could not be matched after setup. It may have changed address, be outside this interface's subnet, or not support the active discovery protocols. Initialization remains unverified."));
            });
        } else if (subnetScanner_->isRunning()) {
            updateStatus(tr("Protocol discovery cycle complete — %1 device(s) reported; subnet TCP sweep is still running.")
                             .arg(count));
        } else {
            updateStatus(tr("Discovery finished — %1 device(s) found.").arg(count));
        }
    });
    connect(subnetScanner_, &SubnetScanner::candidateFound, this, &MainWindow::upsertDevice);
    connect(subnetScanner_, &SubnetScanner::statusChanged, this, &MainWindow::updateStatus);
    connect(subnetScanner_, &SubnetScanner::phaseChanged, this, [this](const QString &phase) {
        scanPhase_ = phase;
        if (scanProgressLabel_) scanProgressLabel_->setText(phase + tr(" — preparing progress…"));
    });
    connect(subnetScanner_, &SubnetScanner::progressChanged, this,
            [this](int completed, int total, int candidates) {
        if (total > 0) {
            const qint64 elapsedSeconds = scanElapsedTimer_.isValid() ? scanElapsedTimer_.elapsed() / 1000 : 0;
            const QString elapsed = QStringLiteral("%1:%2")
                .arg(elapsedSeconds / 60, 2, 10, QLatin1Char('0'))
                .arg(elapsedSeconds % 60, 2, 10, QLatin1Char('0'));
            if (operationProgress_) {
                operationProgress_->setRange(0, total);
                operationProgress_->setValue(completed);
                operationProgress_->setFormat(tr("%1 • %2 / %3").arg(scanPhase_).arg(completed).arg(total));
            }
            if (scanProgressLabel_) {
                scanProgressLabel_->setText(tr("%1  |  %2 / %3 checks  |  %4 device(s) found  |  %5 elapsed")
                    .arg(scanPhase_).arg(completed).arg(total).arg(candidates).arg(elapsed));
            }
            updateStatus(tr("%1: %2 / %3 checks completed; %4 unverified candidate(s) found; elapsed %5.")
                             .arg(scanPhase_).arg(completed).arg(total).arg(candidates).arg(elapsed));
        }
    });
    connect(subnetScanner_, &SubnetScanner::cancelled, this, [this](int count) {
        subnetScanButton_->setText(tr("Scan selected subnet"));
        subnetScanButton_->setEnabled(true);
        scanButton_->setEnabled(true);
        if (operationProgress_) operationProgress_->hide();
        if (scanProgressLabel_) scanProgressLabel_->setText(tr("Scan cancelled — %1 device candidate(s) found so far.").arg(count));
        recordOperation(tr("Subnet scan"), interfaceSelector_ ? interfaceSelector_->currentText() : QString(),
                        tr("Cancelled"), tr("%1 unverified candidate(s) found before cancellation").arg(count));
        refreshOperationHistory();
        updateStatus(tr("Subnet scan cancelled — %1 unverified candidate(s) retained.").arg(count));
    });
    connect(subnetScanner_, &SubnetScanner::finished, this, [this](int count) {
        subnetScanButton_->setText(tr("Scan selected subnet"));
        subnetScanButton_->setEnabled(!discovery_->isRunning());
        scanButton_->setEnabled(true);
        if (operationProgress_) operationProgress_->hide();
        if (scanProgressLabel_) scanProgressLabel_->setText(tr("Scan complete — %1 device candidate(s) found.").arg(count));
        updateDeviceSummary();
        recordOperation(tr("Subnet scan"), interfaceSelector_ ? interfaceSelector_->currentText() : QString(), tr("Completed"), tr("%1 unverified candidate(s)").arg(count));
        refreshOperationHistory();
        if (count == 0 && deviceTable_ && deviceTable_->rowCount() == 0 && inventoryEmptyState_) {
            const QString diagnostic = statusLabel_ ? statusLabel_->text() : QString();
            inventoryEmptyState_->setText(
                tr("No devices replied on this scan.\n"
                   "Network scanned: %1\n%2\n\n"
                   "Check camera power/PoE and link lights. Confirm the PC and camera are on the same subnet and VLAN. "
                   "A camera using a factory static IP on a different subnet may not answer this subnet scan. "
                   "Select the camera-connected Ethernet or Wi-Fi adapter and try again.")
                    .arg(lastScanScopeSummary_.isEmpty() ? tr("No eligible IPv4 subnet") : lastScanScopeSummary_,
                         diagnostic));
            inventoryEmptyState_->show();
        }
        // The scanner status includes attempted probe counts and source-address bind failures.
    });
}

MainWindow::~MainWindow()
{
    if (discovery_) discovery_->cancel();
    if (subnetScanner_) subnetScanner_->cancel();
    if (reachabilityChecker_) reachabilityChecker_->cancel();
}

void MainWindow::populateInterfaces()
{
    if (!interfaceSelector_) return;
    const QString previousSelection = interfaceSelector_->currentData().toString();
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    QStringList fingerprintParts;
    int interfaceCount = 0;
    int activeInterfaceCount = 0;
    int activeIpv4Count = 0;
    for (const QNetworkInterface &interface : interfaces) {
        const auto flags = interface.flags();
        if (flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        ++interfaceCount;
        const bool active = flags.testFlag(QNetworkInterface::IsUp) &&
                            flags.testFlag(QNetworkInterface::IsRunning);
        if (active) ++activeInterfaceCount;
        QStringList addresses;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().isLoopback()) continue;
            addresses << QStringLiteral("%1/%2").arg(entry.ip().toString()).arg(entry.prefixLength());
            if (active && entry.ip().protocol() == QAbstractSocket::IPv4Protocol) ++activeIpv4Count;
        }
        addresses.sort();
        fingerprintParts << QStringLiteral("%1|%2|%3|%4")
            .arg(interface.name()).arg(static_cast<int>(flags))
            .arg(interface.hardwareAddress(), addresses.join(QLatin1Char(',')));
    }
    fingerprintParts.sort();
    const QString fingerprint = fingerprintParts.join(QLatin1Char(';'));
    if (fingerprint == interfaceInventoryFingerprint_) { updateLocalNetworkSummary(); return; }
    const bool changed = !interfaceInventoryFingerprint_.isEmpty();
    interfaceInventoryFingerprint_ = fingerprint;

    interfaceSelector_->clear();
    if (activeIpv4Count > 0)
        interfaceSelector_->addItem(tr("All active IPv4 interfaces"), QString());
    for (const QNetworkInterface &interface : interfaces) {
        const auto flags = interface.flags();
        if (flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
        const bool isUp = flags.testFlag(QNetworkInterface::IsUp);
        const bool isRunning = flags.testFlag(QNetworkInterface::IsRunning);
        bool hasIpv4 = false;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol &&
                !entry.ip().isLoopback() && entry.prefixLength() >= 1) {
                hasIpv4 = true;
                break;
            }
        }
        QString label = interface.humanReadableName().isEmpty()
            ? interface.name() : interface.humanReadableName();
        label += tr(" · %1").arg(interfaceTypeLabel(interface.type()));
        QStringList ipv4Summary;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol &&
                !entry.ip().isLoopback() && entry.prefixLength() >= 1) {
                ipv4Summary << QStringLiteral("%1/%2")
                    .arg(entry.ip().toString()).arg(entry.prefixLength());
            }
        }
        if (!ipv4Summary.isEmpty())
            label += tr(" · %1").arg(ipv4Summary.join(QStringLiteral(", ")));
        if (!isUp) label += tr(" (disabled)");
        else if (!isRunning) label += tr(" (link down)");
        else if (!hasIpv4) label += tr(" (link up — waiting for IPv4)");
        interfaceSelector_->addItem(label, interface.name());
        interfaceSelector_->setItemData(interfaceSelector_->count() - 1,
            tr("Adapter: %1\nInterface: %2\nIPv4: %3")
                .arg(interfaceTypeLabel(interface.type()), interface.name(),
                     ipv4Summary.isEmpty() ? tr("Not configured") : ipv4Summary.join(QStringLiteral(", "))),
            Qt::ToolTipRole);
    }
    if (interfaceCount == 0)
        interfaceSelector_->addItem(tr("No network adapters available"), QString());

    const int previousIndex = interfaceSelector_->findData(previousSelection);
    if (previousIndex >= 0) interfaceSelector_->setCurrentIndex(previousIndex);
    updateLocalNetworkSummary();
    if (changed) {
        updateStatus(tr("Network adapter state or addresses changed. Interface list refreshed; choose the camera-connected adapter if needed."));
    } else if (activeInterfaceCount == 0 && interfaceCount > 0) {
        updateStatus(tr("No network adapter currently has an active link. Connect the camera and check its power, PoE and Ethernet cable."));
    } else if (activeInterfaceCount > 0 && activeIpv4Count == 0) {
        updateStatus(tr("A network link is active but no IPv4 address is assigned yet. Check DHCP or wait for link-local addressing."));
    }
}
void MainWindow::buildUi()
{
    setWindowTitle(tr("Oxita | Camera IP Search"));
    setMinimumSize(1100, 680);
    resize(1440, 900);

    setStyleSheet(OxitaTheme::styleSheet());

    auto *central = new QWidget(this);
    central->setObjectName(QStringLiteral("appRoot"));
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(18, 16, 18, 12);
    root->setSpacing(12);

    auto *top = new QFrame(central);
    top->setObjectName(QStringLiteral("topBar"));
    auto *topLayout = new QHBoxLayout(top);
    topLayout->setContentsMargins(18, 11, 18, 11);
    topLayout->setSpacing(10);
    auto *brandLogo = new QLabel(top);
    brandLogo->setObjectName(QStringLiteral("brandLogo"));
    brandLogo->setFixedSize(158, 50);
    brandLogo->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    const QPixmap oxitaLogo(QStringLiteral(":/branding/oxita-logo.png"));
    if (!oxitaLogo.isNull())
        brandLogo->setPixmap(oxitaLogo.scaled(158, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    brandLogo->setAccessibleName(tr("Oxita — Driven by Innovation"));
    auto *productName = new QLabel(tr("CAMERA DEVICE MANAGER"), top);
    productName->setObjectName(QStringLiteral("productName"));
    topLayout->addWidget(brandLogo);
    topLayout->addSpacing(10);
    topLayout->addWidget(productName);
    topLayout->addStretch();
    auto *help = actionButton(tr("Help"), top);
    help->setObjectName(QStringLiteral("helpButton"));
    help->setToolTip(tr("Guidance for discovery, device details and safe network configuration."));
    auto *settings = actionButton(tr("Settings"), top);
    settings->setObjectName(QStringLiteral("settingsButton"));
    settings->setToolTip(tr("View local application storage and diagnostic information."));
    topLayout->addWidget(help);
    topLayout->addWidget(settings);
    root->addWidget(top);

    auto *toolbar = new QFrame(central);
    toolbar->setObjectName(QStringLiteral("toolbar"));
    auto *tools = new QVBoxLayout(toolbar);
    tools->setContentsMargins(16, 13, 16, 13);
    tools->setSpacing(11);

    auto *filterRow = new QHBoxLayout();
    filterRow->setSpacing(9);
    searchEdit_ = new QLineEdit(toolbar);
    searchEdit_->setObjectName(QStringLiteral("deviceSearch"));
    searchEdit_->setAccessibleName(tr("Search live network devices"));
    searchEdit_->setPlaceholderText(tr("Search devices by IP, name, MAC or model"));
    searchEdit_->setMinimumWidth(235);
    searchEdit_->setToolTip(tr("Search all fields in the current live scan results."));
    searchEdit_->setClearButtonEnabled(true);
    interfaceSelector_ = new QComboBox(toolbar);
    interfaceSelector_->setObjectName(QStringLiteral("interfaceSelector"));
    interfaceSelector_->setAccessibleName(tr("Network interface for discovery and scanning"));
    interfaceSelector_->setMinimumWidth(165);
    interfaceSelector_->setToolTip(tr("Choose the active network adapter used for discovery and subnet scanning."));
    deviceTypeFilter_ = new QComboBox(toolbar);
    deviceTypeFilter_->setObjectName(QStringLiteral("deviceTypeFilter"));
    deviceTypeFilter_->setAccessibleName(tr("Filter by device type"));
    deviceTypeFilter_->setToolTip(tr("Show cameras, NVRs, routers, switches, printers, computers or devices that cannot yet be identified."));
    deviceTypeFilter_->addItem(tr("All device types"), QStringLiteral("all"));
    deviceTypeFilter_->addItem(tr("Cameras"), QStringLiteral("camera"));
    deviceTypeFilter_->addItem(tr("NVRs"), QStringLiteral("nvr"));
    deviceTypeFilter_->addItem(tr("Routers"), QStringLiteral("router"));
    deviceTypeFilter_->addItem(tr("Switches"), QStringLiteral("switch"));
    deviceTypeFilter_->addItem(tr("Printers"), QStringLiteral("printer"));
    deviceTypeFilter_->addItem(tr("Computers"), QStringLiteral("computer"));
    deviceTypeFilter_->addItem(tr("Unknown"), QStringLiteral("unknown"));
    manufacturerFilter_ = new QComboBox(toolbar);
    manufacturerFilter_->setObjectName(QStringLiteral("manufacturerFilter"));
    manufacturerFilter_->setAccessibleName(tr("Filter by manufacturer or discovery protocol"));
    auto *vendorFilter = manufacturerFilter_;
    vendorFilter->addItems({tr("All manufacturers"), tr("ONVIF devices"), tr("Oxita devices"), tr("Other / unknown")});
    statusFilter_ = new QComboBox(toolbar);
    statusFilter_->setObjectName(QStringLiteral("statusFilter"));
    statusFilter_->setAccessibleName(tr("Filter by reachability and activation state"));
    auto *statusFilter = statusFilter_;
    statusFilter->addItems({tr("All statuses"), tr("Online"), tr("Offline"), tr("Stale"), tr("Activated"), tr("Not activated")});
    deviceCountValue_ = new QLabel(QStringLiteral("0 devices"), toolbar);
    deviceCountValue_->setObjectName(QStringLiteral("muted"));
    filterRow->addWidget(searchEdit_, 2);
    filterRow->addWidget(interfaceSelector_);
    connect(interfaceSelector_, &QComboBox::currentIndexChanged, this,
            [this](int) { updateLocalNetworkSummary(); });
    filterRow->addWidget(deviceTypeFilter_);
    filterRow->addWidget(vendorFilter);
    filterRow->addWidget(statusFilter);
    filterRow->addStretch();
    filterRow->addWidget(deviceCountValue_);
    tools->addLayout(filterRow);

    auto *actionRow = new QHBoxLayout();
    actionRow->setSpacing(8);
    addDeviceButton_ = actionButton(tr("Add device"), toolbar);
    addDeviceButton_->setToolTip(tr("Add a temporary IP candidate to the current live scan session."));
    addDeviceButton_->setObjectName(QStringLiteral("addDeviceButton"));
    actionRow->addWidget(addDeviceButton_);
    auto *exportButton = actionButton(tr("Export CSV"), toolbar);
    exportButton->setToolTip(tr("Export only devices currently visible in this live scan session to UTF-8 CSV."));
    exportButton->setObjectName(QStringLiteral("exportCsvButton"));
    actionRow->addWidget(exportButton);
    auto *renameButton = actionButton(tr("Rename"), toolbar);
    renameButton->setToolTip(tr("Set a friendly name for the selected camera."));
    renameButton->setEnabled(false);
    renameButton->setObjectName(QStringLiteral("renameLabelButton"));
    actionRow->addWidget(renameButton);
    auto *liveViewButton = actionButton(tr("Live view"), toolbar);
    liveViewButton->setObjectName(QStringLiteral("liveViewButton"));
    liveViewButton->setToolTip(tr("Open an RTSP stream for the selected camera. Stream path and credentials are supplied for this session only."));
    liveViewButton->setEnabled(false);
    actionRow->addWidget(liveViewButton);
    initializeSelectedButton_ = actionButton(tr("Open setup / initialize"), toolbar, true);
    initializeSelectedButton_->setObjectName(QStringLiteral("initializeSelectedDeviceButton"));
    initializeSelectedButton_->setToolTip(tr("Open the selected device's setup page. Automatic first-time activation requires an authorized vendor adapter for the exact model and firmware."));
    initializeSelectedButton_->setEnabled(false);
    actionRow->addWidget(initializeSelectedButton_);
    actionRow->addStretch();
    reachabilityButton_ = actionButton(tr("Check reachability"), toolbar);
    reachabilityButton_->setToolTip(tr("Check checked devices, selected devices or the all current live results."));
    reachabilityButton_->setObjectName(QStringLiteral("reachabilityButton"));
    actionRow->addWidget(reachabilityButton_);
    subnetScanButton_ = actionButton(tr("Scan subnet"), toolbar);
    subnetScanButton_->setToolTip(tr("Find unverified hosts on the selected interface subnet; candidates are not confirmed cameras."));
    subnetScanButton_->setObjectName(QStringLiteral("subnetScanButton"));
    actionRow->addWidget(subnetScanButton_);
    subnetRecoveryButton_ = actionButton(tr("Recover different subnet"), toolbar);
    subnetRecoveryButton_->setObjectName(QStringLiteral("subnetRecoveryButton"));
    subnetRecoveryButton_->setToolTip(tr("Build a safe temporary-IP plan and preserve the original adapter settings for manual restoration. No host network settings are changed."));
    actionRow->addWidget(subnetRecoveryButton_);
    scanButton_ = actionButton(tr("Discover cameras"), toolbar, true);
    scanButton_->setToolTip(tr("Run fast ONVIF, SSDP and Oxita discovery alongside prioritized subnet checks, then continue with a deeper service scan."));
    scanButton_->setObjectName(QStringLiteral("discoverButton"));
    actionRow->addWidget(scanButton_);

    // Keep the primary workflow visually calm. Less-frequent maintenance
    // actions remain available from one menu instead of crowding the toolbar.
    renameButton->hide();
    reachabilityButton_->hide();
    subnetScanButton_->hide();
    subnetRecoveryButton_->hide();
    auto *moreActionsButton = actionButton(tr("More actions  ▾"), toolbar);
    moreActionsButton->setObjectName(QStringLiteral("moreActionsButton"));
    auto *moreActionsMenu = new QMenu(moreActionsButton);
    auto addMoreAction = [moreActionsMenu](const QString &label, QPushButton *source) {
        QAction *action = moreActionsMenu->addAction(label);
        QObject::connect(action, &QAction::triggered, source, &QPushButton::click);
    };
    addMoreAction(tr("Rename selected device"), renameButton);
    moreActionsMenu->addSeparator();
    addMoreAction(tr("Check reachability"), reachabilityButton_);
    addMoreAction(tr("Scan selected subnet"), subnetScanButton_);
    addMoreAction(tr("Recover different subnet"), subnetRecoveryButton_);
    moreActionsButton->setMenu(moreActionsMenu);
    actionRow->addWidget(moreActionsButton);
    tools->addLayout(actionRow);
    scanProgressLabel_ = mutedLabel(tr("Ready to scan — discovered devices will appear as soon as they respond."), toolbar);
    scanProgressLabel_->setObjectName(QStringLiteral("scanProgressLabel"));
    scanProgressLabel_->setMinimumHeight(22);
    tools->addWidget(scanProgressLabel_);
    root->addWidget(toolbar);

    // A compact operational overview gives installers immediate scan context
    // without replacing the detailed, filterable live-device table.
    auto *metricsStrip = new QWidget(central);
    metricsStrip->setObjectName(QStringLiteral("metricsStrip"));
    auto *metricsLayout = new QHBoxLayout(metricsStrip);
    metricsLayout->setContentsMargins(0, 0, 0, 0);
    metricsLayout->setSpacing(10);
    auto addMetric = [metricsStrip, metricsLayout](const QString &caption,
                                                    QLabel **valueTarget) {
        auto *card = new QFrame(metricsStrip);
        card->setObjectName(QStringLiteral("metricCard"));
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(14, 9, 14, 9);
        layout->setSpacing(2);
        auto *captionLabel = new QLabel(caption, card);
        captionLabel->setObjectName(QStringLiteral("metricCaption"));
        auto *valueLabel = new QLabel(QStringLiteral("0"), card);
        valueLabel->setObjectName(QStringLiteral("metricValue"));
        layout->addWidget(captionLabel);
        layout->addWidget(valueLabel);
        metricsLayout->addWidget(card, 1);
        *valueTarget = valueLabel;
    };
    addMetric(tr("LIVE DEVICES"), &liveCountMetric_);
    addMetric(tr("REACHABLE"), &reachableMetric_);
    addMetric(tr("NOT REACHABLE"), &unreachableMetric_);
    addMetric(tr("CAMERAS / NVRs"), &cameraMetric_);
    metricsStrip->hide(); // Keep live metric values available internally without a bulky dashboard row.

    auto *left = new QFrame(central);
    left->setObjectName(QStringLiteral("deviceListPanel"));
    auto *leftLayout = new QVBoxLayout(left);
    leftLayout->setContentsMargins(12, 11, 12, 12);
    leftLayout->setSpacing(8);
    auto *listHeading = new QHBoxLayout();
    auto *listTitle = new QLabel(tr("Live network devices"), left);
    listTitle->setObjectName(QStringLiteral("sectionTitle"));
    summaryLabel_ = mutedLabel(tr("Discover cameras on your selected network"), left);
    auto *selectAllChecks = actionButton(tr("Select all"), left);
    auto *clearChecks = actionButton(tr("Clear"), left);
    selectAllChecks->setToolTip(tr("Check every device for the next reachability operation."));
    clearChecks->setToolTip(tr("Clear all device checkboxes."));
    listHeading->addWidget(listTitle);
    listHeading->addStretch();
    listHeading->addWidget(summaryLabel_);
    listHeading->addStretch();
    listHeading->addWidget(selectAllChecks);
    listHeading->addWidget(clearChecks);
    leftLayout->addLayout(listHeading);

    deviceTable_ = new QTableWidget(0, 13, left);
    deviceTable_->setObjectName(QStringLiteral("deviceTable"));
    deviceTable_->setHorizontalHeaderLabels({tr(""), tr("IP ADDRESS"), tr("DEVICE NAME"), tr("MANUFACTURER"), tr("MODEL"), tr("MAC ADDRESS"), tr("FIRMWARE"), tr("ACTIVATION"), tr("DISCOVERY SOURCE"), tr("SERIAL NUMBER"), tr("HARDWARE ID"), tr("REACHABILITY"), tr("DEVICE TYPE")});
    auto *deviceHeader = deviceTable_->horizontalHeader();
    deviceHeader->setSectionResizeMode(QHeaderView::Interactive);
    deviceHeader->setSectionResizeMode(0, QHeaderView::Fixed);
    deviceHeader->resizeSection(0, 34);
    deviceHeader->resizeSection(1, 128);
    deviceHeader->resizeSection(2, 160);
    deviceHeader->resizeSection(3, 132);
    deviceHeader->setSectionResizeMode(4, QHeaderView::Stretch);
    deviceHeader->resizeSection(5, 138);
    deviceHeader->resizeSection(6, 112);
    deviceHeader->resizeSection(7, 112);
    deviceHeader->resizeSection(8, 116);
    deviceHeader->resizeSection(9, 126);
    deviceHeader->resizeSection(10, 118);
    deviceHeader->resizeSection(11, 118);
    deviceHeader->resizeSection(12, 112);
    deviceHeader->setMinimumSectionSize(72);
    // Keep the primary live-device view scannable; technical identifiers remain
    // searchable and are available in Device details and CSV export.
    deviceTable_->setColumnHidden(5, true);
    deviceTable_->setColumnHidden(6, true);
    deviceTable_->setColumnHidden(8, true);
    deviceTable_->setColumnHidden(9, true);
    deviceTable_->setColumnHidden(10, true);
    deviceTable_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    deviceTable_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    deviceTable_->verticalHeader()->setVisible(false);
    deviceTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    deviceTable_->setAccessibleName(tr("Live network device table"));
    deviceTable_->setAccessibleDescription(tr("Select a row to inspect device details. Use the first column to include compatible cameras in bulk operations."));
    deviceTable_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    deviceTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    deviceTable_->setAlternatingRowColors(true);
    deviceTable_->setShowGrid(false);
    deviceTable_->setMinimumHeight(170);
    deviceTable_->verticalHeader()->setDefaultSectionSize(38);
    deviceTable_->setWordWrap(false);
    deviceTable_->setCornerButtonEnabled(false);
    deviceHeader->setSectionsClickable(true);
    deviceHeader->setSortIndicatorShown(true);
    deviceHeader->setSortIndicator(1, Qt::AscendingOrder);
    connect(deviceHeader, &QHeaderView::sectionClicked, this,
            [this, deviceHeader](int column) {
        if (column <= 0 || column >= deviceTable_->columnCount()) return;
        if (sortColumn_ == column) sortAscending_ = !sortAscending_;
        else {
            sortColumn_ = column;
            sortAscending_ = true;
        }
        const Qt::SortOrder order = sortAscending_ ? Qt::AscendingOrder : Qt::DescendingOrder;
        deviceTable_->sortItems(column, order);
        deviceHeader->setSortIndicator(column, order);
        updateDeviceDetailsProfile(selectedDeviceRow());
        updateSelectedDevicePanel();
    });
    deviceHeader->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(deviceHeader, &QWidget::customContextMenuRequested, this,
            [this, deviceHeader](const QPoint &position) {
        QMenu menu(deviceTable_);
        for (int column = 1; column < deviceTable_->columnCount(); ++column) {
            auto *action = menu.addAction(deviceTable_->horizontalHeaderItem(column)->text());
            action->setCheckable(true);
            action->setChecked(!deviceTable_->isColumnHidden(column));
            connect(action, &QAction::toggled, this, [this, column](bool visible) {
                deviceTable_->setColumnHidden(column, !visible);
            });
        }
        menu.exec(deviceHeader->mapToGlobal(position));
    });

    deviceTable_->setToolTip(tr("Select a row to inspect device details. The type column includes a confidence level in its tooltip. Check the first column to include devices in reachability checks."));
    auto *resultTabs = new QTabWidget(left);
    resultTabs->setObjectName(QStringLiteral("deviceResultTabs"));
    auto *livePage = new QWidget(resultTabs);
    auto *liveLayout = new QVBoxLayout(livePage);
    liveLayout->setContentsMargins(0, 6, 0, 0);
    inventoryEmptyState_ = new QLabel(
        tr("No live scan results yet.\nChoose a network interface and select Discover cameras or Scan subnet."), livePage);
    inventoryEmptyState_->setObjectName(QStringLiteral("inventoryEmptyState"));
    inventoryEmptyState_->setAlignment(Qt::AlignCenter);
    inventoryEmptyState_->setWordWrap(true);
    inventoryEmptyState_->setMinimumHeight(88);
    liveLayout->addWidget(inventoryEmptyState_);
    liveLayout->addWidget(deviceTable_, 1);
    resultTabs->addTab(livePage, tr("Live Scan Results"));
    auto *savedPage = new QWidget(resultTabs);
    auto *savedLayout = new QVBoxLayout(savedPage);
    savedLayout->setContentsMargins(0, 6, 0, 0);
    savedLayout->addWidget(mutedLabel(tr("Saved local inventory is retained across restarts. Saved entries are not live reachability results."), savedPage));
    savedInventoryTable_ = new QTableWidget(0, 7, savedPage);
    savedInventoryTable_->setObjectName(QStringLiteral("savedInventoryTable"));
    savedInventoryTable_->setHorizontalHeaderLabels({tr("IP ADDRESS"),tr("DEVICE NAME"),tr("MANUFACTURER"),tr("MODEL"),tr("MAC ADDRESS"),tr("SERIAL"),tr("LAST SEEN (UTC)")});
    savedInventoryTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    savedInventoryTable_->horizontalHeader()->setStretchLastSection(true);
    savedInventoryTable_->verticalHeader()->setVisible(false);
    savedInventoryTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    savedInventoryTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    savedInventoryTable_->setAlternatingRowColors(true);
    savedLayout->addWidget(savedInventoryTable_, 1);
    resultTabs->addTab(savedPage, tr("Saved Inventory"));

    leftLayout->addWidget(resultTabs, 1);

    auto *workspaceNavigation = new QFrame(left);
    workspaceNavigation->setObjectName(QStringLiteral("workspaceNavigation"));
    auto *navigationLayout = new QHBoxLayout(workspaceNavigation);
    navigationLayout->setContentsMargins(10, 3, 10, 3);
    navigationLayout->setSpacing(4);
    auto *workspaceTabs = new QTabBar(workspaceNavigation);
    workspaceTabs->setObjectName(QStringLiteral("workspaceTabs"));
    workspaceTabs->setDocumentMode(true);
    workspaceTabs->setExpanding(false);
    workspaceTabs->setUsesScrollButtons(true);
    workspaceTabs->setDrawBase(false);
    workspaceTabs->addTab(tr("Device Info"));
    workspaceTabs->addTab(tr("Configuration"));
    workspaceTabs->addTab(tr("Operation History"));
    navigationLayout->addWidget(workspaceTabs);
    navigationLayout->addStretch();
    leftLayout->addWidget(workspaceNavigation);

    auto *rightWorkspace = new QFrame(central);
    rightWorkspace->setObjectName(QStringLiteral("rightWorkspacePanel"));
    rightWorkspace->setMinimumWidth(340);
    rightWorkspace->setMaximumWidth(470);
    auto *rightLayout = new QVBoxLayout(rightWorkspace);
    rightLayout->setContentsMargins(6, 6, 6, 6);
    rightLayout->setSpacing(8);
    auto *workspacePages = new QStackedWidget(rightWorkspace);
    workspacePages->setObjectName(QStringLiteral("workspacePages"));
    workspacePages->addWidget(makeInfoTab(workspacePages));
    workspacePages->addWidget(makeMaintenanceTab(workspacePages));
    workspacePages->addWidget(makeHistoryTab(workspacePages));
    rightLayout->addWidget(workspacePages, 1);
    connect(workspaceTabs, &QTabBar::currentChanged,
            workspacePages, &QStackedWidget::setCurrentIndex);
    connect(workspacePages, &QStackedWidget::currentChanged,
            workspaceTabs, &QTabBar::setCurrentIndex);
    workspaceTabs->setCurrentIndex(0);

    auto *mainWorkspace = new QSplitter(Qt::Horizontal, central);
    mainWorkspace->setObjectName(QStringLiteral("mainWorkspaceSplitter"));
    mainWorkspace->setChildrenCollapsible(false);
    mainWorkspace->setHandleWidth(7);
    mainWorkspace->addWidget(left);
    mainWorkspace->addWidget(rightWorkspace);
    mainWorkspace->setStretchFactor(0, 7);
    mainWorkspace->setStretchFactor(1, 3);
    mainWorkspace->setSizes({980, 420});
    root->addWidget(mainWorkspace, 1);

    auto *footer = mutedLabel(tr("OXITA CAMERA DEVICE MANAGER  •  Device capabilities depend on the camera model, firmware and enabled services."), central);
    root->addWidget(footer);
    setCentralWidget(central);
    statusLabel_ = new QLabel(this);
    statusLabel_->setObjectName(QStringLiteral("applicationStatus"));
    statusBar()->addWidget(statusLabel_, 1);
    operationProgress_ = new QProgressBar(this);
    operationProgress_->setObjectName(QStringLiteral("operationProgress"));
    operationProgress_->setAccessibleName(tr("Current network operation progress"));
    operationProgress_->setAccessibleDescription(tr("Progress of discovery, scanning, reachability or bulk configuration."));
    operationProgress_->setMaximumWidth(220);
    operationProgress_->setMinimumWidth(130);
    operationProgress_->setTextVisible(true);
    operationProgress_->setRange(0, 0);
    operationProgress_->hide();
    statusBar()->addPermanentWidget(operationProgress_);


    connect(reachabilityButton_, &QPushButton::clicked, this, [this] {
        if (reachabilityChecker_->isRunning()) {
            reachabilityChecker_->cancel();
            return;
        }
        QVector<DeviceRecord> devices;
        // Checked rows take priority so operators can explicitly target a group.
        for (int row = 0; row < deviceTable_->rowCount(); ++row) {
            const auto *check = deviceTable_->item(row, 0);
            if (!check || check->checkState() != Qt::Checked) continue;
            const auto *ipItem = deviceTable_->item(row, 1);
            if (!ipItem) continue;
            DeviceRecord device;
            device.ipAddress = ipItem->text();
            device.interfaceName = ipItem->data(Qt::UserRole + 1).toString();
            if (device.interfaceName.isEmpty() && interfaceSelector_)
                device.interfaceName = interfaceSelector_->currentData().toString();
            if (!device.ipAddress.isEmpty()) devices.append(device);
        }
        if (devices.isEmpty()) {
            const auto selected = deviceTable_->selectionModel()->selectedRows();
            for (const QModelIndex &index : selected) {
                const auto *ipItem = deviceTable_->item(index.row(), 1);
                if (!ipItem) continue;
                DeviceRecord device;
                device.ipAddress = ipItem->text();
                device.interfaceName = ipItem->data(Qt::UserRole + 1).toString();
                if (device.interfaceName.isEmpty() && interfaceSelector_)
                    device.interfaceName = interfaceSelector_->currentData().toString();
                if (!device.ipAddress.isEmpty()) devices.append(device);
            }
        }
        if (devices.isEmpty()) {
            for (int row = 0; row < deviceTable_->rowCount(); ++row) {
                DeviceRecord device;
                device.ipAddress = deviceTable_->item(row, 1) ? deviceTable_->item(row, 1)->text() : QString();
                if (!device.ipAddress.isEmpty()) devices.append(device);
            }
        }
        if (devices.isEmpty()) { updateStatus(tr("Add or discover devices before checking reachability.")); return; }
        reachabilityButton_->setEnabled(true);
        reachabilityButton_->setText(tr("Cancel reachability check"));
        if (operationProgress_) {
            operationProgress_->setRange(0, devices.size());
            operationProgress_->setValue(0);
            operationProgress_->setFormat(tr("Reachability 0 / %1").arg(devices.size()));
            operationProgress_->show();
        }
        updateStatus(tr("Checking TCP reachability. Checked cameras take priority, then highlighted rows; if neither is selected, all devices are checked."));
        reachabilityChecker_->start(devices);
    });
    connect(reachabilityChecker_, &ReachabilityChecker::deviceChecked, this,
        [this](const QString &ip, const QString &status, const QString &checkedAt, const QString &lastSuccessAt) {
            for (int row = 0; row < deviceTable_->rowCount(); ++row) {
                if (!deviceTable_->item(row, 1) || deviceTable_->item(row, 1)->text() != ip) continue;
                auto *reachabilityItem = new QTableWidgetItem(status);
                reachabilityItem->setTextAlignment(Qt::AlignCenter);
                reachabilityItem->setFont(QFont(QStringLiteral("Segoe UI"), 10, QFont::DemiBold));
                if (status == QStringLiteral("Reachable")) {
                    reachabilityItem->setForeground(QColor(QStringLiteral("#176B4D")));
                    reachabilityItem->setBackground(QColor(QStringLiteral("#EAF5EF")));
                } else if (status == QStringLiteral("Unreachable")) {
                    reachabilityItem->setForeground(QColor(QStringLiteral("#A33A42")));
                    reachabilityItem->setBackground(QColor(QStringLiteral("#FBECEE")));
                } else {
                    reachabilityItem->setForeground(QColor(QStringLiteral("#68707C")));
                    reachabilityItem->setBackground(QColor(QStringLiteral("#F1F3F5")));
                }
                reachabilityItem->setToolTip(tr("TCP reachability check: %1").arg(status));
                deviceTable_->setItem(row, 11, reachabilityItem);
                if (auto *ipItem = deviceTable_->item(row, 1)) {
                    ipItem->setData(Qt::UserRole + 14, checkedAt);
                    ipItem->setData(Qt::UserRole + 15, lastSuccessAt);
                    if (status == QStringLiteral("Reachable"))
                        ipItem->setData(Qt::UserRole + 19, checkedAt);
                }
                if (row == selectedDeviceRow()) {
                    updateDeviceDetailsProfile(row);
                    updateSelectedDevicePanel();
                }
                const QString mac = deviceTable_->item(row, 5) ? deviceTable_->item(row, 5)->text() : QString();
                
                break;
            }
            recordOperation(tr("Reachability"), ip, status, tr("TCP connection check completed"));
            updateDeviceSummary();
            applyFilters();
        });
    connect(reachabilityChecker_, &ReachabilityChecker::finished, this, [this](int checked) {
        reachabilityButton_->setEnabled(true);
        reachabilityButton_->setText(tr("Check reachability"));
        if (operationProgress_) operationProgress_->hide();
        recordOperation(tr("Reachability batch"), QString(), tr("Completed"), tr("%1 device(s) checked").arg(checked));
        refreshOperationHistory();
        updateStatus(tr("Reachability check complete — %1 device(s). No TCP response does not prove a device is offline.").arg(checked));
    });
    connect(reachabilityChecker_, &ReachabilityChecker::progressChanged, this,
            [this](int checked, int total, const QString &ip) {
        if (total > 0 && !ip.isEmpty()) {
            if (operationProgress_) {
                operationProgress_->setRange(0, total);
                operationProgress_->setValue(checked);
                operationProgress_->setFormat(tr("Reachability %1 / %2").arg(checked + 1).arg(total));
            }
            updateStatus(tr("Checking reachability: %1 / %2 — %3")
                             .arg(checked + 1).arg(total).arg(ip));
        }
    });
    connect(reachabilityChecker_, &ReachabilityChecker::cancelled, this, [this](int checked) {
        reachabilityButton_->setEnabled(true);
        reachabilityButton_->setText(tr("Check reachability"));
        if (operationProgress_) operationProgress_->hide();
        recordOperation(tr("Reachability batch"), QString(), tr("Cancelled"), tr("%1 device(s) checked before cancellation").arg(checked));
        refreshOperationHistory();
        updateStatus(tr("Reachability check cancelled after %1 device(s).").arg(checked));
    });
    connect(subnetRecoveryButton_, &QPushButton::clicked, this, &MainWindow::planDifferentSubnetRecovery);
    connect(scanButton_, &QPushButton::clicked, this, [this] {
        if (discovery_->isRunning() || subnetScanner_->isRunning()) {
            // The primary action controls the complete discovery session, including
            // protocol probes and the bounded TCP sweep.
            subnetScanner_->cancel();
            discovery_->cancel();
            scanButton_->setText(tr("Discover cameras"));
            scanButton_->setEnabled(true);
            subnetScanButton_->setEnabled(true);
            if (operationProgress_) operationProgress_->hide();
            return;
        }

        // A fresh live scan must not inherit stale search/filter state from
        // the previous session. Otherwise the discovery counter can increase
        // while every newly inserted row remains hidden by an old filter.
        if (searchEdit_) searchEdit_->clear();
        if (deviceTypeFilter_) deviceTypeFilter_->setCurrentIndex(0);
        if (manufacturerFilter_) manufacturerFilter_->setCurrentIndex(0);
        if (statusFilter_) statusFilter_->setCurrentIndex(0);
        deviceTable_->setRowCount(0);
        updateDeviceSummary();
        applyFilters();
        scanElapsedTimer_.start();
        scanPhase_ = tr("Fast discovery");
        if (scanProgressLabel_) scanProgressLabel_->setText(tr("Starting parallel protocol and fast subnet discovery…"));
        scanButton_->setText(tr("Stop scan"));
        subnetScanButton_->setEnabled(false);
        if (operationProgress_) {
            operationProgress_->setRange(0, 0);
            operationProgress_->setFormat(tr("Discovering devices…"));
            operationProgress_->show();
        }

        // The primary Discover action always covers every eligible active
        // IPv4 adapter (Ethernet, Wi-Fi and other NICs). The selector is kept
        // for the explicit single-subnet scan action only.
        discovery_->start(QString(), true);

        QVector<SubnetScanner::InterfaceTarget> targets;
        QStringList scanScopes;
        for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
            const auto flags = interface.flags();
            if (!flags.testFlag(QNetworkInterface::IsUp) ||
                !flags.testFlag(QNetworkInterface::IsRunning) ||
                flags.testFlag(QNetworkInterface::IsLoopBack))
                continue;
            for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
                if (SubnetScanner::isUsableSubnet(entry)) {
                    targets.append({interface, entry});
                    scanScopes << tr("%1 %2/%3").arg(interface.humanReadableName(), entry.ip().toString()).arg(entry.prefixLength());
                }
            }
        }

        lastScanScopeSummary_ = scanScopes.join(QStringLiteral("; "));
        if (!targets.isEmpty()) {
            if (!subnetScanner_->start(targets, 512, false)) {
                updateStatus(tr("Protocol discovery is active, but no eligible local IPv4 subnet could be scanned. Check adapter state and IPv4 configuration."));
            } else {
                updateStatus(tr("Running ONVIF / SSDP / Oxita discovery plus a fast 512-host TCP sweep across %1 active interface subnet(s).")
                                 .arg(targets.size()));
            }
        } else {
            lastScanScopeSummary_ = tr("No active adapter has a usable IPv4 subnet");
            updateStatus(tr("Running ONVIF / SSDP / Oxita discovery. No eligible IPv4 subnet is available for the TCP sweep."));
            if (inventoryEmptyState_) {
                inventoryEmptyState_->setText(
                    tr("No scan-able IPv4 subnet is available.\nCheck that the camera-connected Ethernet or Wi-Fi adapter is enabled and has an IPv4 address and subnet mask. "
                       "If the camera uses a factory static IP on another subnet, the PC and camera must first be placed on a compatible subnet."));
                inventoryEmptyState_->show();
            }
        }

        if (!discovery_->isRunning() && !subnetScanner_->isRunning()) {
            scanButton_->setText(tr("Discover cameras"));
            subnetScanButton_->setEnabled(true);
            if (operationProgress_) operationProgress_->hide();
        }
    });
    connect(subnetScanButton_, &QPushButton::clicked, this, [this] {
        if (discovery_->isRunning()) {
            updateStatus(tr("Wait for discovery to finish or cancel it before starting a subnet scan."));
            return;
        }
        if (subnetScanner_->isRunning()) {
            subnetScanner_->cancel();
            subnetScanButton_->setText(tr("Scan selected subnet"));
            return;
        }
        const QString selectedName = interfaceSelector_->currentData().toString();
        if (selectedName.isEmpty()) {
            QMessageBox::information(this, tr("Select a network interface"),
                tr("Choose one specific IPv4 interface to scan its subnet. Discover cameras can run across all active interfaces."));
            return;
        }
        const QNetworkInterface interface = QNetworkInterface::interfaceFromName(selectedName);
        for (const auto &entry : interface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
                entry.ip().isLoopback() || entry.prefixLength() < 1)
                continue;

            const quint32 ip = entry.ip().toIPv4Address();
            const quint32 mask = 0xffffffffU << (32 - entry.prefixLength());
            const quint32 network = ip & mask;
            const quint32 broadcast = network | ~mask;
            const quint32 hostCount = broadcast - network - 1U;
            constexpr quint32 scanLimit = 1024;
            if (hostCount > scanLimit) {
                QMessageBox::warning(this, tr("Large subnet"),
                    tr("This subnet contains %1 usable hosts. To keep the scan bounded, a 1,024-address window around this computer will be scanned. Devices outside this window may not be discovered.")
                        .arg(hostCount));
            }

            scanElapsedTimer_.start();
            scanPhase_ = tr("Fast discovery");
            if (scanProgressLabel_) scanProgressLabel_->setText(tr("Starting fast subnet scan…"));
            if (subnetScanner_->start(interface, entry, scanLimit, true)) {
                deviceTable_->setRowCount(0);
                updateDeviceSummary();
                scanButton_->setEnabled(false);
                subnetScanButton_->setText(tr("Cancel subnet scan"));
                if (operationProgress_) {
                    operationProgress_->setRange(0, 0);
                    operationProgress_->setFormat(tr("Scanning subnet…"));
                    operationProgress_->show();
                }
                return;
            }
        }
        updateStatus(tr("Could not start subnet scan. Select an active IPv4 interface."));
    });
    connect(selectAllChecks, &QPushButton::clicked, this, [this] {
        for (int row = 0; row < deviceTable_->rowCount(); ++row)
            if (auto *item = deviceTable_->item(row, 0)) item->setCheckState(Qt::Checked);
        updateStatus(tr("All %1 device(s) checked for the next reachability operation.").arg(deviceTable_->rowCount()));
    });
    connect(clearChecks, &QPushButton::clicked, this, [this] {
        for (int row = 0; row < deviceTable_->rowCount(); ++row)
            if (auto *item = deviceTable_->item(row, 0)) item->setCheckState(Qt::Unchecked);
        updateStatus(tr("Device checkboxes cleared."));
    });
    connect(deviceTable_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *item) {
        if (item && item->column() == 0) updateDeviceSummary();
    });
    connect(interfaceSelector_, &QComboBox::currentIndexChanged, this, [this](int) {
        updateLocalNetworkSummary();
    });
    connect(searchEdit_, &QLineEdit::textChanged, this, &MainWindow::applyFilters);
    connect(deviceTypeFilter_, &QComboBox::currentIndexChanged, this, &MainWindow::applyFilters);
    connect(vendorFilter, &QComboBox::currentTextChanged, this, &MainWindow::applyFilters);
    connect(statusFilter, &QComboBox::currentTextChanged, this, &MainWindow::applyFilters);
    connect(renameButton, &QPushButton::clicked, this, &MainWindow::editSelectedLabel);
    connect(addDeviceButton_, &QPushButton::clicked, this, &MainWindow::addManualDevice);
    connect(exportButton, &QPushButton::clicked, this, [this] {
        QTableWidget *exportTable = deviceTable_;
        if (!exportTable || exportTable->rowCount() == 0) {
            updateStatus(tr("There are no live scan results to export."));
            return;
        }
        const int firstColumn = 1;
        const QString path = QFileDialog::getSaveFileName(
            this, tr("Export live scan results"), QStringLiteral("camera-live-scan.csv"),
            tr("CSV files (*.csv)"));
        if (path.isEmpty()) return;

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QMessageBox::warning(this, tr("Export failed"),
                                 tr("Could not write the CSV file: %1").arg(file.errorString()));
            return;
        }

        QTextStream stream(&file);
        stream.setEncoding(QStringConverter::Utf8);
        stream << QChar(0xFEFF);
        const auto csvField = [](QString value) {
            value.replace(QStringLiteral("\""), QStringLiteral("\"\""));
            return QStringLiteral("\"") + value + QStringLiteral("\"");
        };

        QStringList headers;
        for (int column = firstColumn; column < exportTable->columnCount(); ++column)
            headers << csvField(exportTable->horizontalHeaderItem(column)->text());
        stream << headers.join(QLatin1Char(',')) << Qt::endl;

        int exported = 0;
        for (int row = 0; row < exportTable->rowCount(); ++row) {
            QStringList fields;
            for (int column = firstColumn; column < exportTable->columnCount(); ++column) {
                const auto *item = exportTable->item(row, column);
                fields << csvField(item ? item->text() : QString());
            }
            stream << fields.join(QLatin1Char(',')) << Qt::endl;
            ++exported;
        }
        file.close();
        recordOperation(tr("Live scan export"), QFileInfo(path).fileName(), tr("Completed"), tr("%1 device(s) exported").arg(exported));
        refreshOperationHistory();
        updateStatus(tr("Exported %1 device(s) to %2.").arg(exported).arg(QFileInfo(path).fileName()));
    });
    connect(openWebButton_, &QPushButton::clicked, this, &MainWindow::openSelectedWebInterface);
    connect(initializeSelectedButton_, &QPushButton::clicked, this, &MainWindow::openSelectedWebInterface);
    connect(liveViewButton, &QPushButton::clicked, this, &MainWindow::openSelectedLiveView);
    connect(deviceTable_, &QTableWidget::itemSelectionChanged, this, [this, liveViewButton] {
        const int row = selectedDeviceRow();
        const bool hasSelection = row >= 0;
        const auto *ipItem = hasSelection ? deviceTable_->item(row, 1) : nullptr;
        const QString sources = hasSelection && deviceTable_->item(row, 8)
            ? deviceTable_->item(row, 8)->text() : QString();
        const bool hasOnvifService = hasSelection && ipItem &&
            sources.contains(QStringLiteral("ONVIF"), Qt::CaseInsensitive) &&
            !ipItem->data(Qt::UserRole + 3).toString().isEmpty();
        const bool hasVerifiedIpv4Interface = hasOnvifService &&
            !ipItem->data(Qt::UserRole + 7).toString().isEmpty() &&
            ipItem->data(Qt::UserRole + 16).toBool();
        openWebButton_->setEnabled(hasSelection);
        if (liveViewButton) liveViewButton->setEnabled(hasSelection);
        if (initializeSelectedButton_) initializeSelectedButton_->setEnabled(hasSelection);
        refreshDeviceButton_->setEnabled(hasOnvifService);
        if (auto *button = findChild<QPushButton *>(QStringLiteral("renameLabelButton")))
            button->setEnabled(hasSelection);
        if (auto *button = findChild<QPushButton *>(QStringLiteral("factoryResetCameraButton"))) {
            button->setEnabled(false);
            button->setToolTip(tr("Factory reset is disabled until support is verified for this exact camera model and firmware. ONVIF discovery alone is not sufficient evidence."));
        }
        if (auto *button = findChild<QPushButton *>(QStringLiteral("applyStaticIpv4Button")))
            button->setEnabled(hasVerifiedIpv4Interface);
        if (auto *button = findChild<QPushButton *>(QStringLiteral("previewStaticIpv4Button")))
            button->setEnabled(hasSelection);
        updateDeviceDetailsProfile(row);
        updateSelectedDevicePanel();
    });
    connect(help, &QPushButton::clicked, this, [this] {
        QMessageBox::information(this, tr("Oxita Camera Device Manager — Help"),
            tr("<b>Discover cameras</b><br>Runs ONVIF WS-Discovery, SSDP/UPnP, the supported Oxita discovery broadcast and a TCP sweep of up to 4,096 addresses per eligible IPv4 subnet (larger networks use a 4,096-address window) for common camera, router and printer services. "
               "Discovery results are not a guarantee that every camera on the network was found.<br><br>"
               "<b>Scan selected subnet</b><br>Checks candidate addresses on the selected IPv4 interface. "
               "A TCP response is reachability evidence, not proof of ONVIF compatibility or camera identity.<br><br>"
               "<b>Device information</b><br>Select a device and use Refresh device info to query its reachable ONVIF device service. "
                "<b>Initialize / open camera setup</b><br>Opens the selected device web interface inside Oxita. Complete activation on the camera page itself. " 
                "The Done action starts fresh discovery; it does not by itself prove that activation succeeded. "
               "Reported fields depend on the camera and its firmware.<br><br>"
               "<b>Network configuration</b><br>Static IPv4 changes require a verified ONVIF interface token and current interface details. "
               "Bulk IPv4 mode assigns a different address to each checked camera and processes them sequentially. "
               "The camera may disconnect after an address change; this operation currently has no automatic rollback.<br><br>"
               "<b>Maintenance</b><br>Factory reset sends the ONVIF SetSystemFactoryDefault request. Soft/Hard modes are destructive and may erase settings or change the camera IP. "
               "The camera must implement and authorize this ONVIF operation; unsupported vendor reset paths are not sent.<br><br>"
               "<b>Supported actions</b><br>Camera information, static IPv4 and factory reset depend on the camera's ONVIF support, firmware and account permissions."));
    });
    connect(settings, &QPushButton::clicked, this, [this] {
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Application settings"));
        dialog.setMinimumWidth(460);
        auto *layout = new QVBoxLayout(&dialog);
        auto *heading = new QLabel(tr("Local application data"), &dialog);
        heading->setObjectName(QStringLiteral("sectionTitle"));
        layout->addWidget(heading);
        layout->addWidget(mutedLabel(
            tr("Live scan results are session-only. Confirmed device metadata and recent operation history are stored in app-private JSON files (saved-inventory.json and operation-history.json). Saved inventory is historical, not a live reachability result. Camera passwords and session-scoped ONVIF interface tokens are not persisted."),
            &dialog));
        layout->addWidget(mutedLabel(
            tr("Application version: %1\nSelected scan interface: %2\nApplication data folder: %3")
                .arg(QCoreApplication::applicationVersion(),
                     interfaceSelector_ ? interfaceSelector_->currentText() : tr("Not selected"),
                     QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)),
            &dialog));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
        layout->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.exec();
    });
    // Device checkboxes are the explicit multi-select mechanism. Highlighted
    // rows remain available for single-device inspection and keyboard workflows.
    connect(deviceTable_, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { updateDeviceDetailsProfile(selectedDeviceRow()); });
    updateDeviceSummary();
}

QWidget *MainWindow::makeInfoTab(QWidget *parent)
{
    auto *page = new QScrollArea(parent);
    page->setObjectName(QStringLiteral("deviceDetailsScrollArea"));
    page->setWidgetResizable(true);
    page->setFrameShape(QFrame::NoFrame);
    page->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    auto *content = new QWidget(page);
    auto *layout = new QVBoxLayout(content);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(10);

    auto *heading = new QLabel(tr("Selected device"), content);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);

    auto *selectedPanel = panel(tr("Overview"), content);
    selectedPanel->setObjectName(QStringLiteral("selectedDeviceOverview"));
    auto *selectedLayout = new QVBoxLayout(selectedPanel);
    selectedLayout->setSpacing(8);
    selectedDeviceSummary_ = new QLabel(tr("No device selected"), selectedPanel);
    selectedDeviceSummary_->setObjectName(QStringLiteral("sectionTitle"));
    selectedDeviceSummary_->setWordWrap(true);
    selectedNetworkSummary_ = mutedLabel(
        tr("Select a device in the results table to see its IP address, identity and connection status."),
        selectedPanel);
    selectedNetworkSummary_->setObjectName(QStringLiteral("selectedDeviceDetails"));
    selectedNetworkSummary_->setWordWrap(true);
    selectedNetworkSummary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    selectedLayout->addWidget(selectedDeviceSummary_);
    selectedLayout->addWidget(selectedNetworkSummary_);
    layout->addWidget(selectedPanel);

    auto *networkPanel = panel(tr("Network adapter details"), content);
    networkPanel->setObjectName(QStringLiteral("networkAdapterDetailsPanel"));
    networkPanel->setCheckable(true);
    networkPanel->setChecked(false);
    auto *networkLayout = new QVBoxLayout(networkPanel);
    auto *networkBody = new QWidget(networkPanel);
    auto *networkBodyLayout = new QVBoxLayout(networkBody);
    networkBodyLayout->setContentsMargins(0, 0, 0, 0);
    localNetworkSummary_ = new QLabel(
        tr("Select an interface to inspect its address and link details."),
        networkBody);
    localNetworkSummary_->setWordWrap(true);
    localNetworkSummary_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    localNetworkSummary_->setObjectName(QStringLiteral("localNetworkDetails"));
    localNetworkSummary_->setAccessibleName(tr("Local network interface details"));
    networkBodyLayout->addWidget(localNetworkSummary_);
    networkLayout->addWidget(networkBody);
    networkBody->hide();
    connect(networkPanel, &QGroupBox::toggled, networkBody, &QWidget::setVisible);
    layout->addWidget(networkPanel);

    auto *technicalPanel = panel(tr("Advanced device details"), content);
    technicalPanel->setObjectName(QStringLiteral("technicalDetailsPanel"));
    technicalPanel->setCheckable(true);
    technicalPanel->setChecked(false);
    auto *technicalLayout = new QVBoxLayout(technicalPanel);
    auto *technicalBody = new QWidget(technicalPanel);
    auto *technicalBodyLayout = new QVBoxLayout(technicalBody);
    technicalBodyLayout->setContentsMargins(0, 0, 0, 0);
    deviceDetailsLabel_ = new QLabel(
        tr("Select a device to view protocol evidence, service endpoints and reported network configuration."),
        technicalBody);
    deviceDetailsLabel_->setWordWrap(true);
    deviceDetailsLabel_->setTextFormat(Qt::RichText);
    deviceDetailsLabel_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    deviceDetailsLabel_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    deviceDetailsLabel_->setObjectName(QStringLiteral("deviceDetails"));
    deviceDetailsLabel_->setAccessibleName(tr("Advanced selected device details"));
    technicalBodyLayout->addWidget(deviceDetailsLabel_);
    technicalLayout->addWidget(technicalBody);
    technicalBody->hide();
    connect(technicalPanel, &QGroupBox::toggled, technicalBody, &QWidget::setVisible);
    layout->addWidget(technicalPanel);

    layout->addStretch();
    page->setWidget(content);
    return page;
}
QWidget *MainWindow::makeMaintenanceTab(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(9);
    auto *content = page;

    auto *heading = new QLabel(tr("Device configuration"), content);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(
        tr("Choose a focused workspace below. Controls appear only for operations implemented and verified by the selected device adapter."),
        content));

    auto *configurationTabs = new QTabWidget(page);
    configurationTabs->setObjectName(QStringLiteral("configurationTabs"));
    configurationTabs->setDocumentMode(true);
    configurationTabs->setUsesScrollButtons(true);
    const auto createSectionPage = [configurationTabs](QWidget **sectionContent,
                                                        QVBoxLayout **sectionLayout) {
        auto *scroll = new QScrollArea(configurationTabs);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto *inner = new QWidget(scroll);
        auto *innerLayout = new QVBoxLayout(inner);
        innerLayout->setContentsMargins(10, 10, 10, 10);
        innerLayout->setSpacing(10);
        scroll->setWidget(inner);
        *sectionContent = inner;
        *sectionLayout = innerLayout;
        return scroll;
    };
    QWidget *deviceContent = nullptr;
    QWidget *networkContent = nullptr;
    QWidget *storageContent = nullptr;
    QVBoxLayout *devicePageLayout = nullptr;
    QVBoxLayout *networkPageLayout = nullptr;
    QVBoxLayout *storagePageLayout = nullptr;
    configurationTabs->addTab(createSectionPage(&deviceContent, &devicePageLayout), tr("Device"));
    configurationTabs->addTab(createSectionPage(&networkContent, &networkPageLayout), tr("Network"));
    configurationTabs->addTab(createSectionPage(&storageContent, &storagePageLayout), tr("Storage"));
    layout->addWidget(configurationTabs, 1);

    auto *devicePanel = panel(tr("Device access & diagnostics"), deviceContent);
    auto *deviceLayout = new QVBoxLayout(devicePanel);
    deviceLayout->setSpacing(8);
    auto *deviceDescription = mutedLabel(
        tr("Select a discovered camera or IP candidate and choose Open setup / initialize. Oxita opens its setup page inside the app. Automatic activation is only available when an authorized adapter supports the exact model and firmware; opening a web page does not verify activation."),
        devicePanel);
    deviceLayout->addWidget(deviceDescription);
    auto *deviceActions = new QGridLayout();
    deviceActions->setHorizontalSpacing(8);
    deviceActions->setVerticalSpacing(8);
    refreshDeviceButton_ = actionButton(tr("Refresh device info"), devicePanel);
    refreshDeviceButton_->setEnabled(false);
    openWebButton_ = actionButton(tr("Open setup / initialize"), devicePanel, true);
    openWebButton_->setObjectName(QStringLiteral("initializeCameraButton"));
    openWebButton_->setToolTip(tr("Open the selected camera web interface inside Oxita. Automatic first-time activation requires an authorized vendor adapter for the exact model and firmware."));
    openWebButton_->setEnabled(false);
    deviceActions->addWidget(refreshDeviceButton_, 0, 0);
    deviceActions->addWidget(openWebButton_, 0, 1);
    deviceLayout->addLayout(deviceActions);
    devicePageLayout->addWidget(devicePanel);

    auto *maintenancePanel = panel(tr("Camera maintenance"), deviceContent);
    auto *maintenanceLayout = new QVBoxLayout(maintenancePanel);
    maintenanceLayout->setSpacing(8);
    maintenanceLayout->addWidget(mutedLabel(
        tr("Factory reset is a destructive camera-side operation. It is available only when the selected device exposes a verified ONVIF device service and accepts the operation."),
        maintenancePanel));
    auto *factoryResetButton = actionButton(tr("Factory reset camera"), maintenancePanel);
    factoryResetButton->setObjectName(QStringLiteral("factoryResetCameraButton"));
    factoryResetButton->setEnabled(false);
    factoryResetButton->setAccessibleName(tr("Factory reset selected camera"));
    factoryResetButton->setToolTip(tr("Disabled until support is verified for this exact camera model and firmware. ONVIF discovery alone does not prove factory-reset support."));
    factoryResetButton->setEnabled(false);
    maintenanceLayout->addWidget(factoryResetButton);
    devicePageLayout->addWidget(maintenancePanel);
    connect(factoryResetButton, &QPushButton::clicked, this, [this, factoryResetButton] {
        const int row = deviceTable_ ? selectedDeviceRow() : -1;
        if (row < 0) {
            QMessageBox::information(this, tr("Factory reset"), tr("Select one camera first."));
            return;
        }
        const auto cell = [this, row](int column) {
            const auto *item = deviceTable_->item(row, column);
            return item ? item->text().trimmed() : QString();
        };
        const auto *ipItem = deviceTable_->item(row, 1);
        DeviceRecord device;
        device.ipAddress = cell(1);
        device.macAddress = cell(5);
        device.manufacturer = cell(3);
        device.model = cell(4);
        device.onvifEndpoint = ipItem ? ipItem->data(Qt::UserRole + 2).toString() : QString();
        device.deviceServiceUrl = ipItem ? ipItem->data(Qt::UserRole + 3).toString() : QString();
        device.discoverySources = cell(8).split(QStringLiteral(", "), Qt::SkipEmptyParts);
        if (device.deviceServiceUrl.isEmpty() || device.ipAddress.isEmpty() ||
            !ipItem || !ipItem->data(Qt::UserRole + 20).toBool()) {
            QMessageBox::warning(this, tr("Factory reset unavailable"),
                tr("Refresh this camera first. A verified ONVIF device-service URL is required."));
            return;
        }

        QDialog dialog(this);
        dialog.setWindowTitle(tr("Confirm camera factory reset"));
        dialog.setMinimumWidth(470);
        auto *form = new QFormLayout(&dialog);
        auto *target = new QLabel(
            tr("%1 · %2\n%3").arg(device.manufacturer.isEmpty() ? tr("Unknown manufacturer") : device.manufacturer,
                                   device.model.isEmpty() ? tr("Unknown model") : device.model,
                                   device.ipAddress), &dialog);
        target->setWordWrap(true);
        auto *mode = new QComboBox(&dialog);
        mode->setObjectName(QStringLiteral("factoryResetMode"));
        mode->addItem(tr("Soft — restore user configuration defaults"), QStringLiteral("Soft"));
        mode->addItem(tr("Hard — restore factory defaults"), QStringLiteral("Hard"));
        auto *warning = mutedLabel(
            tr("This request is sent to the camera, not just removed from the current live results. The camera may reboot, erase users/settings, disable network services or return to a different IP address. The result depends on the camera firmware and account permissions. Make sure you have physical/network recovery access."),
            &dialog);
        warning->setStyleSheet(QStringLiteral("color:#FFD8DD;background:#3A2229;border:1px solid #75404A;border-radius:7px;padding:10px;"));
        form->addRow(tr("Target camera"), target);
        form->addRow(tr("Reset mode"), mode);
        form->addRow(warning);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Yes | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Yes)->setText(tr("Send factory reset"));
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog] {
            const auto answer = QMessageBox::warning(&dialog, QObject::tr("Final confirmation"),
                QObject::tr("This can erase the camera configuration and disconnect it from the network. Continue?"),
                QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer == QMessageBox::Yes) dialog.accept();
        });
        if (dialog.exec() != QDialog::Accepted) return;
        factoryResetButton->setEnabled(false);
        discovery_->factoryReset(device, mode->currentData().toString());
    });


    auto *networkPanel = panel(tr("IPv4 network configuration"), networkContent);
    auto *networkLayout = new QVBoxLayout(networkPanel);
    networkLayout->setSpacing(8);
    networkLayout->addWidget(mutedLabel(
        tr("Preview validates proposed values locally and does not contact the camera. Apply sends an ONVIF static IPv4 request only when the camera exposes the required verified interface details."),
        networkPanel));
    auto *networkActions = new QGridLayout();
    networkActions->setHorizontalSpacing(8);
    auto *previewNetworkButton = actionButton(tr("Preview IP configuration"), networkPanel);
    previewNetworkButton->setObjectName(QStringLiteral("previewStaticIpv4Button"));
    previewNetworkButton->setEnabled(false);
    auto *applyNetworkButton = actionButton(tr("Apply static IPv4 (ONVIF)"), networkPanel, true);
    applyNetworkButton->setObjectName(QStringLiteral("applyStaticIpv4Button"));
    applyNetworkButton->setEnabled(false);
    networkActions->addWidget(previewNetworkButton, 0, 0);
    networkActions->addWidget(applyNetworkButton, 0, 1);
    networkLayout->addLayout(networkActions);
    networkPageLayout->addWidget(networkPanel);

    auto *onvifOpsPanel = panel(tr("Automatic network and maintenance operations"), networkContent);
    auto *onvifOpsLayout = new QVBoxLayout(onvifOpsPanel);
    onvifOpsLayout->addWidget(mutedLabel(
        tr("These actions use standard ONVIF operations when the camera firmware supports them. Every change is read back before the app reports success. A camera may disconnect after DHCP or reboot."),
        onvifOpsPanel));
    auto *onvifOpsGrid = new QGridLayout();
    auto *enableDhcpButton = actionButton(tr("Enable DHCP"), onvifOpsPanel);
    enableDhcpButton->setObjectName(QStringLiteral("enableDhcpButton"));
    auto *disableDhcpButton = actionButton(tr("Disable DHCP"), onvifOpsPanel);
    disableDhcpButton->setObjectName(QStringLiteral("disableDhcpButton"));
    disableDhcpButton->setEnabled(false);
    disableDhcpButton->setToolTip(tr("Use Apply static IPv4 (ONVIF), which disables DHCP and applies a verified manual address together."));
    auto *configureDnsButton = actionButton(tr("Configure DNS"), onvifOpsPanel);
    configureDnsButton->setObjectName(QStringLiteral("configureDnsButton"));
    auto *rebootButton = actionButton(tr("Reboot camera"), onvifOpsPanel);
    rebootButton->setObjectName(QStringLiteral("rebootCameraButton"));
    onvifOpsGrid->addWidget(enableDhcpButton, 0, 0);
    onvifOpsGrid->addWidget(disableDhcpButton, 0, 1);
    onvifOpsGrid->addWidget(configureDnsButton, 1, 0);
    onvifOpsGrid->addWidget(rebootButton, 1, 1);
    onvifOpsLayout->addLayout(onvifOpsGrid);
    networkPageLayout->addWidget(onvifOpsPanel);

    const auto selectedOnvifDevice = [this]() {
        DeviceRecord device;
        const int row = selectedDeviceRow();
        if (row < 0 || !deviceTable_ || !deviceTable_->item(row, 1)) return device;
        const auto *ip = deviceTable_->item(row, 1);
        const auto cell = [this, row](int column) {
            const auto *item = deviceTable_->item(row, column);
            return item ? item->text().trimmed() : QString();
        };
        device.ipAddress = cell(1);
        device.manufacturer = cell(3);
        device.model = cell(4);
        device.macAddress = cell(5);
        device.deviceServiceUrl = ip->data(Qt::UserRole + 3).toString();
        device.onvifEndpoint = ip->data(Qt::UserRole + 2).toString();
        device.networkInterfaceToken = ip->data(Qt::UserRole + 7).toString();
        device.ipv4Address = ip->data(Qt::UserRole + 8).toString();
        device.ipv4SubnetMask = ip->data(Qt::UserRole + 9).toString();
        device.ipv4Gateway = ip->data(Qt::UserRole + 10).toString();
        device.ipv4DnsServer = ip->data(Qt::UserRole + 11).toString();
        device.discoverySources = cell(8).split(QStringLiteral(", "), Qt::SkipEmptyParts);
        return device;
    };
    const auto requireSelectedOnvifService = [this, selectedOnvifDevice]() {
        const DeviceRecord device = selectedOnvifDevice();
        const QUrl endpoint(device.deviceServiceUrl);
        const bool validEndpoint = endpoint.isValid() &&
            (endpoint.scheme() == QStringLiteral("http") || endpoint.scheme() == QStringLiteral("https")) &&
            endpoint.host().compare(device.ipAddress, Qt::CaseInsensitive) == 0 &&
            endpoint.userInfo().isEmpty() && endpoint.query().isEmpty() && endpoint.fragment().isEmpty();
        if (device.ipAddress.isEmpty() || !validEndpoint) {
            QMessageBox::warning(this, tr("ONVIF service unavailable"),
                tr("Select a camera and refresh its device information first. A valid ONVIF device-service URL on the camera's current IP address is required."));
            return DeviceRecord{};
        }
        return device;
    };
    const auto requireSelectedOnvifInterface = [this, requireSelectedOnvifService]() {
        DeviceRecord device = requireSelectedOnvifService();
        if (device.ipAddress.isEmpty()) return DeviceRecord{};
        if (device.networkInterfaceToken.isEmpty()) {
            QMessageBox::warning(this, tr("ONVIF network interface unavailable"),
                tr("The camera answered ONVIF, but Oxita could not verify a network interface matching its current IP address. Refresh the device and check that the camera exposes GetNetworkInterfaces with an IPv4 address and prefix length. Static IP and DHCP changes remain disabled until this evidence is available."));
            return DeviceRecord{};
        }
        return device;
    };
    connect(enableDhcpButton, &QPushButton::clicked, this, [this, requireSelectedOnvifInterface] {
        const DeviceRecord device = requireSelectedOnvifInterface();
        if (device.ipAddress.isEmpty()) return;
        if (QMessageBox::question(this, tr("Enable DHCP"),
                tr("Enable DHCP on %1? Its IP address may change and the camera may disconnect. You may need to run discovery again.")
                    .arg(device.ipAddress), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        discovery_->configureDhcp(device, true);
    });
    connect(configureDnsButton, &QPushButton::clicked, this, [this, requireSelectedOnvifService] {
        const DeviceRecord device = requireSelectedOnvifService();
        if (device.ipAddress.isEmpty()) return;
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Configure camera DNS"));
        dialog.setMinimumWidth(430);
        auto *form = new QFormLayout(&dialog);
        auto *mode = new QComboBox(&dialog);
        mode->addItem(tr("Obtain DNS automatically (DHCP)"), true);
        mode->addItem(tr("Use manual DNS servers"), false);
        auto *primary = new QLineEdit(&dialog);
        primary->setPlaceholderText(QStringLiteral("8.8.8.8"));
        auto *secondary = new QLineEdit(&dialog);
        secondary->setPlaceholderText(QStringLiteral("1.1.1.1 (optional)"));
        form->addRow(tr("DNS mode"), mode);
        form->addRow(tr("Primary DNS"), primary);
        form->addRow(tr("Secondary DNS"), secondary);
        form->addRow(mutedLabel(tr("Manual DNS is verified against the camera's primary reported IPv4 DNS server. Some models expose only DHCP-provided DNS."), &dialog));
        const auto updateDnsFields = [mode, primary, secondary] {
            const bool manual = !mode->currentData().toBool();
            primary->setEnabled(manual);
            secondary->setEnabled(manual);
        };
        connect(mode, &QComboBox::currentIndexChanged, &dialog, updateDnsFields);
        updateDnsFields();
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog] { dialog.accept(); });
        if (dialog.exec() != QDialog::Accepted) return;
        const bool fromDhcp = mode->currentData().toBool();
        QStringList servers;
        if (!fromDhcp) {
            servers << primary->text().trimmed();
            if (!secondary->text().trimmed().isEmpty()) servers << secondary->text().trimmed();
        }
        discovery_->configureDns(device, fromDhcp, servers);
    });
    connect(rebootButton, &QPushButton::clicked, this, [this, requireSelectedOnvifService] {
        const DeviceRecord device = requireSelectedOnvifService();
        if (device.ipAddress.isEmpty()) return;
        if (QMessageBox::warning(this, tr("Reboot camera"),
                tr("Reboot %1? Live streams and connections will be interrupted temporarily.")
                    .arg(device.ipAddress), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
        discovery_->rebootDevice(device);
    });

    auto *bulkPanel = panel(tr("Bulk IPv4 configuration"), networkContent);
    auto *bulkLayout = new QVBoxLayout(bulkPanel);
    bulkLayout->addWidget(mutedLabel(tr("Configure checked cameras with a different static IPv4 address per device. Each camera must first be refreshed so its ONVIF interface token and current subnet are verified. Devices are changed sequentially and verified individually."), bulkPanel));
    auto *bulkButton = actionButton(tr("Configure checked cameras"), bulkPanel, true);
    bulkButton->setObjectName(QStringLiteral("bulkIpv4ConfigureButton"));
    bulkLayout->addWidget(bulkButton);
    networkPageLayout->addWidget(bulkPanel);
    connect(bulkButton, &QPushButton::clicked, this, [this, bulkButton] {
        if (bulkIpv4Running_) return;
        QVector<int> rows;
        for (int row = 0; row < deviceTable_->rowCount(); ++row) {
            const auto *check = deviceTable_->item(row, 0);
            if (check && check->checkState() == Qt::Checked && !deviceTable_->isRowHidden(row))
                rows.append(row);
        }
        if (rows.isEmpty()) {
            for (const QModelIndex &index : deviceTable_->selectionModel()->selectedRows()) rows.append(index.row());
        }
        if (rows.size() < 2) {
            QMessageBox::information(this, tr("Bulk IPv4 configuration"), tr("Check at least two cameras in the first column, or select at least two rows."));
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Review bulk IPv4 assignments"));
        dialog.setMinimumSize(900, 420);
        auto *form = new QVBoxLayout(&dialog);
        form->addWidget(mutedLabel(tr("Enter a unique new IPv4 address for each camera. Existing network values are prefilled where available."), &dialog));
        auto *table = new QTableWidget(rows.size(), 4, &dialog);
        table->setObjectName(QStringLiteral("bulkIpv4Assignments"));
        table->setHorizontalHeaderLabels({tr("CURRENT IP"), tr("NEW IP"), tr("SUBNET MASK"), tr("GATEWAY")});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->setVisible(false);
        QVector<BulkIpv4Target> targets;
        for (int i = 0; i < rows.size(); ++i) {
            const int row = rows.at(i);
            const auto *ipItem = deviceTable_->item(row, 1);
            const auto value = [this, row](int col) { const auto *item = deviceTable_->item(row, col); return item ? item->text().trimmed() : QString(); };
            DeviceRecord device;
            device.ipAddress = value(1); device.macAddress = value(5); device.manufacturer = value(3); device.model = value(4);
            device.deviceServiceUrl = ipItem ? ipItem->data(Qt::UserRole + 3).toString() : QString();
            device.onvifEndpoint = ipItem ? ipItem->data(Qt::UserRole + 2).toString() : QString();
            device.networkInterfaceToken = ipItem ? ipItem->data(Qt::UserRole + 7).toString() : QString();
            device.ipv4Address = ipItem ? ipItem->data(Qt::UserRole + 8).toString() : QString();
            device.ipv4SubnetMask = ipItem ? ipItem->data(Qt::UserRole + 9).toString() : QString();
            device.ipv4Gateway = ipItem ? ipItem->data(Qt::UserRole + 10).toString() : QString();
            device.discoverySources = value(8).split(QStringLiteral(", "), Qt::SkipEmptyParts);
            if (device.deviceServiceUrl.isEmpty() || device.networkInterfaceToken.isEmpty() || device.ipv4Address.isEmpty() || device.ipv4SubnetMask.isEmpty()) {
                QMessageBox::warning(this, tr("Bulk configuration unavailable"), tr("Camera %1 needs a successful Refresh device info before it can be configured.").arg(device.ipAddress));
                return;
            }
            targets.append({device, QString(), device.ipv4SubnetMask, device.ipv4Gateway});
            auto *current = new QTableWidgetItem(device.ipAddress); current->setFlags(current->flags() & ~Qt::ItemIsEditable); table->setItem(i, 0, current);
            table->setItem(i, 1, new QTableWidgetItem());
            table->setItem(i, 2, new QTableWidgetItem(device.ipv4SubnetMask));
            table->setItem(i, 3, new QTableWidgetItem(device.ipv4Gateway));
        }
        form->addWidget(table, 1);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
        form->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            QSet<QString> addresses;
            for (int i = 0; i < table->rowCount(); ++i) {
                const QString address = table->item(i, 1)->text().trimmed();
                const QString mask = table->item(i, 2)->text().trimmed();
                const QString gateway = table->item(i, 3)->text().trimmed();
                QString error;
                if (!NetworkConfigValidator::validateStaticIpv4(address, mask, gateway, QString(), &error)) {
                    QMessageBox::warning(&dialog, tr("Invalid IPv4 assignment"), error); table->setCurrentCell(i, 1); return;
                }
                if (address == targets.at(i).device.ipAddress) {
                    QMessageBox::warning(&dialog, tr("No IP change"), tr("Enter a new address for camera %1.").arg(address));
                    table->setCurrentCell(i, 1);
                    return;
                }
                if (addresses.contains(address)) { QMessageBox::warning(&dialog, tr("Duplicate address"), tr("Each camera must have a unique new IPv4 address.")); table->setCurrentCell(i, 1); return; }
                addresses.insert(address);
                const QString reservation = reservedIpv4Reason(address, deviceTable_, rows.at(i));
                if (!reservation.isEmpty()) {
                    QMessageBox::warning(&dialog, tr("Address is already reserved"), reservation);
                    table->setCurrentCell(i, 1);
                    return;
                }
                targets[i].address = address; targets[i].subnetMask = mask; targets[i].gateway = gateway;
            }
            const auto answer = QMessageBox::warning(&dialog, tr("Confirm bulk configuration"), tr("Apply the reviewed IPv4 settings to %1 cameras sequentially? Each camera may disconnect when its address changes.").arg(targets.size()), QMessageBox::Apply | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer == QMessageBox::Apply) dialog.accept();
        });
        if (dialog.exec() != QDialog::Accepted) return;
        bulkIpv4Queue_ = targets; bulkIpv4Next_ = 0; bulkIpv4Succeeded_ = 0; bulkIpv4Failed_ = 0; bulkIpv4Running_ = true;
        bulkButton->setEnabled(false);
        for (auto *button : findChildren<QPushButton *>()) {
            if (button->text() == tr("Apply static IPv4 (ONVIF)") ||
                button->objectName() == QStringLiteral("factoryResetCameraButton"))
                button->setEnabled(false);
        }
        if (operationProgress_) {
            operationProgress_->setRange(0, bulkIpv4Queue_.size());
            operationProgress_->setValue(0);
            operationProgress_->setFormat(tr("Bulk IPv4 0 / %1").arg(bulkIpv4Queue_.size()));
            operationProgress_->show();
        }
        startNextBulkIpv4Configuration();
    });

    auto *firmwarePanel = panel(tr("Firmware information"), deviceContent);
    auto *firmwareLayout = new QVBoxLayout(firmwarePanel);
    firmwareStatusSummary_ = new QLabel(
        tr("Select a camera to inspect its reported firmware version."),
        firmwarePanel);
    firmwareStatusSummary_->setWordWrap(true);
    firmwareStatusSummary_->setObjectName(QStringLiteral("firmwareDetailsSummary"));
    firmwareLayout->addWidget(firmwareStatusSummary_);
    firmwareLayout->addWidget(mutedLabel(
        tr("This workspace displays firmware details reported by the camera. Firmware installation is not available in this release."),
        firmwarePanel));
    devicePageLayout->addWidget(firmwarePanel);

    auto *safetyNote = new QLabel(
        tr("Network changes can interrupt camera connectivity. Confirm the new address is reachable from this computer before applying. This build does not provide automatic rollback."),
        networkContent);
    safetyNote->setWordWrap(true);
    safetyNote->setStyleSheet(QStringLiteral("color:#F5D89A;background:#302A20;border:1px solid #665538;border-radius:7px;padding:9px;"));
    networkPageLayout->addWidget(safetyNote);
    devicePageLayout->addStretch();
    networkPageLayout->addStretch();
    storagePageLayout->addStretch();
    connect(applyNetworkButton, &QPushButton::clicked, this, [this, applyNetworkButton] {
        const int row = selectedDeviceRow();
        if (row < 0) {
            QMessageBox::information(this, tr("IP configuration"), tr("Select one camera first."));
            return;
        }
        const auto *ipItem = deviceTable_->item(row, 1);
        if (!ipItem) return;
        DeviceRecord device;
        // The device-service URL is bound to the discovered host address.
        // The ONVIF-reported interface address is kept separately in ipv4Address.
        device.ipAddress = ipItem->text().trimmed();
        device.networkInterfaceToken = ipItem->data(Qt::UserRole + 7).toString();
        device.onvifEndpoint = ipItem->data(Qt::UserRole + 2).toString();
        device.discoverySources = deviceTable_->item(row, 8)
            ? deviceTable_->item(row, 8)->text().split(QStringLiteral(", "), Qt::SkipEmptyParts)
            : QStringList{};
        device.ipv4Address = ipItem->data(Qt::UserRole + 8).toString();
        device.ipv4SubnetMask = ipItem->data(Qt::UserRole + 9).toString();
        device.ipv4Gateway = ipItem->data(Qt::UserRole + 10).toString();
        device.ipv4DnsServer = ipItem->data(Qt::UserRole + 11).toString();
        device.deviceServiceUrl = ipItem->data(Qt::UserRole + 3).toString();
        device.macAddress = deviceTable_->item(row, 5) ? deviceTable_->item(row, 5)->text() : QString();
        device.manufacturer = deviceTable_->item(row, 3) ? deviceTable_->item(row, 3)->text() : QString();
        device.model = deviceTable_->item(row, 4) ? deviceTable_->item(row, 4)->text() : QString();
        if (device.networkInterfaceToken.isEmpty() || device.deviceServiceUrl.isEmpty() ||
            device.ipv4Address.isEmpty() || device.ipv4SubnetMask.isEmpty()) {
            QMessageBox::warning(this, tr("ONVIF configuration unavailable"),
                tr("Refresh this camera first. A verified ONVIF interface token, service URL, current IP and subnet mask are required."));
            return;
        }
        QDialog dialog(this);
        dialog.setWindowTitle(tr("Apply static IPv4 configuration"));
        dialog.setMinimumWidth(440);
        auto *form = new QFormLayout(&dialog);
        auto *address = new QLineEdit(device.ipv4Address, &dialog);
        auto *mask = new QLineEdit(device.ipv4SubnetMask, &dialog);
        auto *gateway = new QLineEdit(device.ipv4Gateway, &dialog);
        form->addRow(tr("Current camera IP"), new QLabel(device.ipAddress, &dialog));
        form->addRow(tr("New IPv4 address"), address);
        form->addRow(tr("Subnet mask"), mask);
        form->addRow(tr("Gateway (optional)"), gateway);
        form->addRow(mutedLabel(tr("DNS is not modified by this operation. The app will reconnect to the new IP and verify the reported interface address. A failed reconnect may require manual network recovery or a camera reset."), &dialog));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel, &dialog);
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
            QString error;
            if (!NetworkConfigValidator::validateStaticIpv4(address->text(), mask->text(),
                    gateway->text(), QString(), &error)) {
                QMessageBox::warning(&dialog, tr("Invalid network configuration"), error);
                return;
            }
            if (address->text().trimmed() == device.ipAddress) {
                QMessageBox::information(&dialog, tr("No IP change"), tr("The new address is the same as the current address."));
                return;
            }
            const QString reservation = reservedIpv4Reason(address->text(), deviceTable_, row);
            if (!reservation.isEmpty()) {
                QMessageBox::warning(&dialog, tr("Address is already reserved"), reservation);
                return;
            }
            const auto answer = QMessageBox::warning(&dialog, tr("Confirm camera IP change"),
                tr("Change camera %1 to %2?\n\nThe camera may disconnect immediately. Ensure your computer can reach the new subnet. This action has no automatic rollback.")
                    .arg(device.ipAddress, address->text().trimmed()),
                QMessageBox::Apply | QMessageBox::Cancel, QMessageBox::Cancel);
            if (answer != QMessageBox::Apply) return;
            const QString requestedInterface = interfaceSelector_
                ? interfaceSelector_->currentData().toString() : QString();
            const QString proposedAddress = address->text().trimmed();
            const QString proposedMask = mask->text().trimmed();
            const QString proposedGateway = gateway->text().trimmed();
            dialog.accept();
            applyNetworkButton->setEnabled(false);
            updateStatus(tr("Checking %1 for an IP conflict on the selected network…").arg(proposedAddress));
            QPointer<MainWindow> guard(this);
            QPointer<QPushButton> guardedButton(applyNetworkButton);
            QThread *probeThread = QThread::create([guard, guardedButton, device,
                requestedInterface, proposedAddress, proposedMask, proposedGateway] {
                const QString interfaceName = interfaceForConflictProbe(requestedInterface, proposedAddress);
                const IpAssignmentTarget target{
                    device.macAddress.isEmpty() ? device.ipAddress : device.macAddress,
                    device.ipAddress, proposedAddress
                };
                const auto results = IpAssignmentPreflight::evaluate(
                    {target}, {}, {}, [interfaceName](const QString &candidate) {
                        if (interfaceName.isEmpty()) {
                            return IpAddressProbeResult{IpAddressProbeState::Unknown,
                                QObject::tr("No unambiguous attached interface contains the proposed address.")};
                        }
                        return IpConflictProbe::probe(candidate, interfaceName);
                    });
                const IpAssignmentPreflightResult preflight = results.isEmpty()
                    ? IpAssignmentPreflightResult{} : results.first();
                const bool clear = preflight.state == IpAssignmentPreflightState::Ready;
                const IpAddressProbeResult probe{
                    clear ? IpAddressProbeState::Clear : IpAddressProbeState::Unknown,
                    preflight.message
                };
                if (!guard) return;
                QMetaObject::invokeMethod(guard.data(), [guard, guardedButton, device,
                    proposedAddress, proposedMask, proposedGateway, probe, clear] {
                    if (!guard) return;
                    if (!clear) {
                        if (guardedButton) guardedButton->setEnabled(true);
                        const QString reason = guard->tr("%1\n\nStatic IP changes are blocked unless the selected interface's live conflict probe explicitly reports clear.").arg(probe.evidence);
                        guard->recordOperation(guard->tr("Static IPv4 preflight"), device.ipAddress,
                                               guard->tr("Blocked"), reason);
                        QMessageBox::warning(guard, guard->tr("IP address availability not verified"), reason);
                        guard->updateStatus(reason);
                        return;
                    }
                    guard->discovery_->applyStaticIpv4(device, proposedAddress, proposedMask, proposedGateway);
                }, Qt::QueuedConnection);
            });
            connect(probeThread, &QThread::finished, probeThread, &QObject::deleteLater);
            probeThread->start();
        });
        dialog.exec();
    });
    connect(previewNetworkButton, &QPushButton::clicked, this, [this] {
        const int row = selectedDeviceRow();
        if (row < 0) {
            QMessageBox::information(this, tr("IP configuration"), tr("Select one camera first."));
            return;
        }
        const auto *ipItem = deviceTable_->item(row, 1);
        if (!ipItem) return;
        const QString token = ipItem->data(Qt::UserRole + 7).toString();
        const QString currentIp = ipItem->data(Qt::UserRole + 8).toString();
        const QString currentMask = ipItem->data(Qt::UserRole + 9).toString();
        if (token.isEmpty() || currentIp.isEmpty() || currentMask.isEmpty()) {
            QMessageBox::warning(this, tr("IP configuration unavailable"),
                tr("Refresh this camera and confirm it exposes ONVIF network-interface details before preparing a configuration."));
            return;
        }

        QDialog dialog(this);
        dialog.setWindowTitle(tr("Preview static IPv4 configuration"));
        dialog.setMinimumWidth(430);
        auto *form = new QFormLayout(&dialog);
        auto *current = new QLabel(
            tr("Current: %1 / %2\nGateway: %3\nDNS: %4\nInterface token: %5")
                .arg(currentIp, currentMask,
                     ipItem->data(Qt::UserRole + 10).toString().isEmpty()
                         ? tr("not reported") : ipItem->data(Qt::UserRole + 10).toString(),
                     ipItem->data(Qt::UserRole + 11).toString().isEmpty()
                         ? tr("not reported") : ipItem->data(Qt::UserRole + 11).toString(),
                     token), &dialog);
        current->setWordWrap(true);
        auto *address = new QLineEdit(currentIp, &dialog);
        auto *mask = new QLineEdit(currentMask, &dialog);
        auto *gateway = new QLineEdit(ipItem->data(Qt::UserRole + 10).toString(), &dialog);
        auto *dns = new QLineEdit(ipItem->data(Qt::UserRole + 11).toString(), &dialog);
        form->addRow(tr("Current camera settings"), current);
        form->addRow(tr("Proposed IPv4 address"), address);
        form->addRow(tr("Subnet mask"), mask);
        form->addRow(tr("Gateway (optional)"), gateway);
        form->addRow(tr("DNS server (optional)"), dns);
        form->addRow(mutedLabel(tr("This is a validation and preview only. It does not send SetNetworkInterfaces or change the camera."), &dialog));
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("Validate preview"));
        form->addRow(buttons);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, address, mask, gateway, dns] {
            QString error;
            if (!NetworkConfigValidator::validateStaticIpv4(
                    address->text(), mask->text(), gateway->text(), dns->text(), &error)) {
                QMessageBox::warning(&dialog, QObject::tr("Invalid network configuration"), error);
                return;
            }
            QMessageBox::information(&dialog, QObject::tr("Configuration validated"),
                QObject::tr("The proposed static IPv4 values passed local validation. No network request was sent and the camera has not been changed."));
        });
        dialog.exec();
    });
    connect(refreshDeviceButton_, &QPushButton::clicked, this, [this] {
        const int row = selectedDeviceRow();
        if (row < 0) return;
        const auto *ip = deviceTable_->item(row, 1);
        if (!ip) return;
        DeviceRecord device;
        device.ipAddress = ip->text();
        device.interfaceName = ip->data(Qt::UserRole + 1).toString();
        device.onvifEndpoint = ip->data(Qt::UserRole + 2).toString();
        device.deviceServiceUrl = ip->data(Qt::UserRole + 3).toString();
        device.networkSummary = ip->data(Qt::UserRole + 4).toString();
        device.capabilities = ip->data(Qt::UserRole + 5).toString().split(QStringLiteral(", "), Qt::SkipEmptyParts);
        device.openPorts = ip->data(Qt::UserRole + 6).toString().split(QStringLiteral(", "), Qt::SkipEmptyParts);
        device.networkInterfaceToken = ip->data(Qt::UserRole + 7).toString();
        device.ipv4Address = ip->data(Qt::UserRole + 8).toString();
        device.ipv4SubnetMask = ip->data(Qt::UserRole + 9).toString();
        device.ipv4Gateway = ip->data(Qt::UserRole + 10).toString();
        device.ipv4DnsServer = ip->data(Qt::UserRole + 11).toString();
        device.ipv4DhcpEnabled = ip->data(Qt::UserRole + 12).toString() == QStringLiteral("true");
        device.ipv4ConfigurationKnown = !device.networkInterfaceToken.isEmpty();
        device.userLabel = deviceTable_->item(row, 2) ? deviceTable_->item(row, 2)->text() : QString();
        device.manufacturer = deviceTable_->item(row, 3) ? deviceTable_->item(row, 3)->text() : QString();
        device.model = deviceTable_->item(row, 4) ? deviceTable_->item(row, 4)->text() : QString();
        device.macAddress = deviceTable_->item(row, 5) ? deviceTable_->item(row, 5)->text() : QString();
        device.firmwareVersion = deviceTable_->item(row, 6) ? deviceTable_->item(row, 6)->text() : QString();
        device.activationState = deviceTable_->item(row, 7) ? deviceTable_->item(row, 7)->text() : QStringLiteral("Unknown");
        device.discoverySources = deviceTable_->item(row, 8)
            ? deviceTable_->item(row, 8)->text().split(QStringLiteral(", "), Qt::SkipEmptyParts) : QStringList{};
        device.serialNumber = deviceTable_->item(row, 9) ? deviceTable_->item(row, 9)->text() : QString();
        device.hardwareId = deviceTable_->item(row, 10) ? deviceTable_->item(row, 10)->text() : QString();
        recordOperation(tr("Refresh device information"), device.ipAddress, tr("Requested"), tr("ONVIF information refresh requested"));
        refreshOperationHistory();
        discovery_->refreshDeviceInfo(device);
    });
    return page;
}

QWidget *MainWindow::makeHistoryTab(QWidget *parent)
{
    auto *page = new QWidget(parent);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);
    auto *heading = new QLabel(tr("Recent application activity"), page);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(
        tr("Local history of discovery, scanning, reachability, live discovery and network-configuration outcomes. Credentials and ONVIF interface tokens are not intentionally recorded."),
        page));
    auto *actions = new QHBoxLayout();
    auto *refresh = actionButton(tr("Refresh history"), page);
    auto *exportButton = actionButton(tr("Export diagnostics"), page, true);
    actions->addWidget(refresh);
    actions->addWidget(exportButton);
    actions->addStretch();
    layout->addLayout(actions);
    historyTable_ = new QTableWidget(0, 5, page);
    historyTable_->setHorizontalHeaderLabels({
        tr("TIME (UTC)"), tr("OPERATION"), tr("TARGET"), tr("RESULT"), tr("DETAILS")
    });
    historyTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    historyTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    historyTable_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    historyTable_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    historyTable_->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    historyTable_->verticalHeader()->setVisible(false);
    historyTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    historyTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    historyTable_->setAlternatingRowColors(true);
    historyTable_->setMinimumHeight(260);
    layout->addWidget(historyTable_, 1);
    layout->addWidget(mutedLabel(
        tr("Diagnostic exports include OS/application details, selected interface addresses and recent operation history. Review the file before sharing it."),
        page));
    connect(refresh, &QPushButton::clicked, this, &MainWindow::refreshOperationHistory);
    connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportDiagnosticBundle);
    refreshOperationHistory();
    return page;
}

void MainWindow::recordOperation(const QString &operation, const QString &target,
                                 const QString &outcome, const QString &details)
{
    if (!historyTable_) return;
    const auto safe = [](QString value) {
        return DiagnosticLog::redactSensitiveData(value).left(2000);
    };
    const QStringList values{
        QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs),
        safe(operation), safe(target), safe(outcome), safe(details)
    };
    historyTable_->insertRow(0);
    for (int column = 0; column < values.size(); ++column) {
        auto *item = new QTableWidgetItem(values.at(column));
        item->setToolTip(item->text());
        historyTable_->setItem(0, column, item);
    }
    while (historyTable_->rowCount() > 250)
        historyTable_->removeRow(historyTable_->rowCount() - 1);
    persistOperationHistory();
}

void MainWindow::refreshOperationHistory()
{
    if (!historyTable_) return;
    historyTable_->setRowCount(0);
    QJsonArray history;
    if (!readLocalArray(QStringLiteral("operation-history.json"), &history)) {
        qWarning() << "Could not read operation history; the existing file was preserved";
        return;
    }
    for (const auto &value : history) {
        if (!value.isArray()) continue;
        const QJsonArray fields=value.toArray(); if(fields.size()!=5) continue;
        const int row=historyTable_->rowCount(); historyTable_->insertRow(row);
        for(int column=0;column<5;++column){auto *item=new QTableWidgetItem(fields.at(column).toString());item->setToolTip(item->text());historyTable_->setItem(row,column,item);}
    }
}
void MainWindow::persistOperationHistory()
{
    if(!historyTable_) return;
    QJsonArray entries;
    for(int row=0;row<historyTable_->rowCount()&&row<250;++row){QJsonArray fields;for(int column=0;column<5;++column)fields.append(historyTable_->item(row,column)?historyTable_->item(row,column)->text():QString());entries.append(fields);}
    if(!writeLocalArray(QStringLiteral("operation-history.json"),entries)) qWarning()<<"Could not persist local operation history";
}
void MainWindow::loadSavedInventory()
{
    if(!savedInventoryTable_) return;
    savedInventory_.clear(); savedInventoryTable_->setRowCount(0);
    QJsonArray inventory;
    if (!readLocalArray(QStringLiteral("saved-inventory.json"), &inventory)) {
        qWarning() << "Could not read saved inventory; the existing file was preserved";
        return;
    }
    for (const auto &value : inventory) {
        if (!value.isObject()) continue;
        const DeviceRecord d = deviceFromJson(value.toObject());
        if (d.ipAddress.isEmpty()) continue;
        savedInventory_.push_back(d);
        const int row = savedInventoryTable_->rowCount();
        savedInventoryTable_->insertRow(row);
        const QStringList cells{d.ipAddress, d.userLabel, d.manufacturer, d.model,
                                d.macAddress, d.serialNumber, d.lastSeenAt};
        for (int col = 0; col < cells.size(); ++col)
            savedInventoryTable_->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
}
void MainWindow::saveInventoryRecord(const DeviceRecord &device)
{
    if(device.ipAddress.trimmed().isEmpty() || device.isCandidate ||
       device.discoverySources.contains(QStringLiteral("Manual"))) return;
    QHash<QString, DeviceRecord> existingInventory;
    for (const DeviceRecord &saved : savedInventory_)
        existingInventory.insert(inventoryIdentity(saved), saved);
    const QString matchedIdentity = DeviceIdentity::findMatchingKey(existingInventory, device);
    int match = -1;
    if (!matchedIdentity.isEmpty()) {
        for (int i = 0; i < savedInventory_.size(); ++i) {
            if (inventoryIdentity(savedInventory_.at(i)) == matchedIdentity) {
                match = i;
                break;
            }
        }
    }
    DeviceRecord safe = match >= 0
        ? DeviceIdentity::mergeObservations(savedInventory_.at(match), device)
        : device;
    if (match >= 0 && safe.userLabel.trimmed().isEmpty())
        safe.userLabel = savedInventory_.at(match).userLabel;
    safe.networkInterfaceToken.clear();
    safe.reachabilityStatus = QStringLiteral("Not checked");
    safe.reachabilityCheckedAt.clear();

    QVector<DeviceRecord> nextInventory = savedInventory_;
    if (match >= 0) nextInventory[match] = safe;
    else nextInventory.push_back(safe);
    QJsonArray entries;
    for (const auto &item : nextInventory) entries.append(deviceToJson(item));
    if (!writeLocalArray(QStringLiteral("saved-inventory.json"), entries)) {
        qWarning() << "Could not persist saved camera inventory; the previous file was preserved";
        updateStatus(tr("Saved inventory was not changed because its local file could not be safely updated."));
        return;
    }
    savedInventory_ = nextInventory;
    if (savedInventoryTable_) {
        const int row = match >= 0 ? match : savedInventoryTable_->rowCount();
        if (match < 0) savedInventoryTable_->insertRow(row);
        const QStringList cells{safe.ipAddress, safe.userLabel, safe.manufacturer,
                                safe.model, safe.macAddress, safe.serialNumber, safe.lastSeenAt};
        for (int col = 0; col < cells.size(); ++col)
            savedInventoryTable_->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
}

void MainWindow::exportDiagnosticBundle()
{
    const auto answer = QMessageBox::warning(this, tr("Export diagnostic bundle"),
        tr("The bundle includes OS/application details, selected interface addresses and recent operation history. "
           "It excludes saved device records, passwords and ONVIF interface tokens. Review the file before sharing it."),
        QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Save) return;
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save diagnostic bundle"), QStringLiteral("oxita-diagnostics.txt"),
        tr("Text files (*.txt)"));
    if (path.isEmpty()) return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, tr("Diagnostics export failed"), file.errorString());
        return;
    }
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << "OXITA CAMERA DEVICE MANAGER - DIAGNOSTIC BUNDLE\n";
    stream << "Generated UTC: " << QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs) << "\n";
    stream << "Application: " << QCoreApplication::applicationName() << " "
           << QCoreApplication::applicationVersion() << "\n";
    stream << "Qt: " << qVersion() << "\n";
    stream << "OS: " << QSysInfo::prettyProductName() << " ("
           << QSysInfo::kernelType() << " " << QSysInfo::kernelVersion() << ")\n";
    stream << "Architecture: " << QSysInfo::currentCpuArchitecture() << "\n\n";
    stream << "RECENT REDACTED APPLICATION LOGS\n";
    const QString logDirectory = DiagnosticLog::directoryPath();
    for (const QString &logName : {QStringLiteral("application.log"), QStringLiteral("application.log.1"),
                                   QStringLiteral("application.log.2"), QStringLiteral("application.log.3")}) {
        QFile logFile(logDirectory + QLatin1Char('/') + logName);
        if (!logFile.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
        const QStringList lines = QString::fromUtf8(logFile.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        stream << "--- " << logName << " ---\n";
        const int first = qMax(0, lines.size() - 250);
        for (int index = first; index < lines.size(); ++index) stream << lines.at(index) << "\n";
    }
    stream << "\nNETWORK INTERFACES (IPv4 ONLY)\n";
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        if (!(interface.flags() & QNetworkInterface::IsUp) ||
            (interface.flags() & QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;
            stream << "- " << interface.humanReadableName() << ": "
                   << entry.ip().toString() << "/" << entry.prefixLength() << "\n";
        }
    }
    stream << "\nLIVE SESSION SUMMARY\n";
    stream << "Devices currently displayed: " << (deviceTable_ ? deviceTable_->rowCount() : 0) << "\n";
    stream << "\nRECENT OPERATIONS (CURRENT PROCESS ONLY)\n";
    if (historyTable_) {
        for (int row = 0; row < historyTable_->rowCount(); ++row) {
            QStringList values;
            for (int column = 0; column < historyTable_->columnCount(); ++column) {
                const auto *item = historyTable_->item(row, column);
                values << (item ? item->text() : QString());
            }
            stream << values.join(QStringLiteral(" | ")) << "\n";
        }
    }
    stream.flush();
    if (!file.commit()) {
        QMessageBox::warning(this, tr("Diagnostics export failed"), file.errorString());
        return;
    }
    recordOperation(tr("Diagnostic export"), QFileInfo(path).fileName(), tr("Completed"),
                    tr("Support bundle created"));
    refreshOperationHistory();
    QMessageBox::information(this, tr("Diagnostics exported"),
        tr("The support bundle was saved. Review it before sharing; network addresses and operation details may be sensitive."));
}

void MainWindow::startNextBulkIpv4Configuration()
{
    if (!bulkIpv4Running_) return;
    if (bulkIpv4Next_ >= bulkIpv4Queue_.size()) {
        bulkIpv4Running_ = false;
        if (auto *button = findChild<QPushButton *>(QStringLiteral("bulkIpv4ConfigureButton"))) button->setEnabled(true);
        const int selected = selectedDeviceRow();
        const auto *selectedIp = selected >= 0 ? deviceTable_->item(selected, 1) : nullptr;
        const bool selectedOnvif = selected >= 0 && selectedIp &&
            deviceTable_->item(selected, 8) &&
            deviceTable_->item(selected, 8)->text().contains(QStringLiteral("ONVIF"), Qt::CaseInsensitive) &&
            !selectedIp->data(Qt::UserRole + 3).toString().isEmpty();
        const bool selectedIpv4Ready = selectedOnvif &&
            !selectedIp->data(Qt::UserRole + 7).toString().isEmpty() &&
            selectedIp->data(Qt::UserRole + 16).toBool();
        if (auto *button = findChild<QPushButton *>(QStringLiteral("applyStaticIpv4Button")))
            button->setEnabled(selectedIpv4Ready);
        if (auto *button = findChild<QPushButton *>(QStringLiteral("factoryResetCameraButton")))
            button->setEnabled(false);
        if (auto *button = findChild<QPushButton *>(QStringLiteral("previewStaticIpv4Button")))
            button->setEnabled(selected >= 0);
        if (operationProgress_) operationProgress_->hide();
        const QString summary = tr("Bulk IPv4 configuration finished: %1 verified, %2 failed, %3 total.")
            .arg(bulkIpv4Succeeded_).arg(bulkIpv4Failed_).arg(bulkIpv4Queue_.size());
        recordOperation(tr("Bulk static IPv4"), QString(),
                        bulkIpv4Failed_ == 0 ? tr("Completed") : tr("Completed with failures"), summary);
        refreshOperationHistory();
        updateStatus(summary);
        QMessageBox::information(this, tr("Bulk configuration results"), summary + tr("\nReview Operation history for each camera's result. Rediscover cameras after network changes."));
        bulkIpv4Queue_.clear();
        return;
    }
    if (bulkIpv4PreflightRunning_) return;
    bulkIpv4PreflightRunning_ = true;
    const BulkIpv4Target target = bulkIpv4Queue_.at(bulkIpv4Next_);
    const QString requestedInterface = interfaceSelector_
        ? interfaceSelector_->currentData().toString() : QString();
    updateStatus(tr("Checking %1 for an IP conflict before camera %2 of %3…")
        .arg(target.address).arg(bulkIpv4Next_ + 1).arg(bulkIpv4Queue_.size()));
    QPointer<MainWindow> guard(this);
    QThread *probeThread = QThread::create([guard, target, requestedInterface] {
        const QString interfaceName = interfaceForConflictProbe(requestedInterface, target.address);
        const IpAssignmentTarget planned{
            target.device.macAddress.isEmpty() ? target.device.ipAddress : target.device.macAddress,
            target.device.ipAddress, target.address
        };
        const auto results = IpAssignmentPreflight::evaluate(
            {planned}, {}, {}, [interfaceName](const QString &candidate) {
                if (interfaceName.isEmpty()) {
                    return IpAddressProbeResult{IpAddressProbeState::Unknown,
                        QObject::tr("No unambiguous attached interface contains the proposed address.")};
                }
                return IpConflictProbe::probe(candidate, interfaceName);
            });
        const IpAssignmentPreflightResult preflight = results.isEmpty()
            ? IpAssignmentPreflightResult{} : results.first();
        const bool clear = preflight.state == IpAssignmentPreflightState::Ready;
        const IpAddressProbeResult probe{
            clear ? IpAddressProbeState::Clear : IpAddressProbeState::Unknown,
            preflight.message
        };
        if (!guard) return;
        QMetaObject::invokeMethod(guard, [guard, target, probe, clear] {
            if (!guard) return;
            guard->bulkIpv4PreflightRunning_ = false;
            if (!guard->bulkIpv4Running_) return;
            if (!clear) {
                ++guard->bulkIpv4Failed_;
                ++guard->bulkIpv4Next_;
                const QString reason = guard->tr("Skipped %1: %2").arg(target.address, probe.evidence);
                guard->recordOperation(guard->tr("Bulk static IPv4 preflight"), target.device.ipAddress,
                                       guard->tr("Blocked"), reason);
                guard->updateStatus(reason);
                QTimer::singleShot(0, guard, &MainWindow::startNextBulkIpv4Configuration);
                return;
            }
            guard->updateStatus(guard->tr("Configuring camera %1 of %2 at %3…")
                .arg(guard->bulkIpv4Next_ + 1).arg(guard->bulkIpv4Queue_.size()).arg(target.device.ipAddress));
            guard->discovery_->applyStaticIpv4(target.device, target.address, target.subnetMask, target.gateway);
        }, Qt::QueuedConnection);
    });
    connect(probeThread, &QThread::finished, probeThread, &QObject::deleteLater);
    probeThread->start();
}
int MainWindow::selectedDeviceRow() const
{
    if (!deviceTable_ || !deviceTable_->selectionModel()) return -1;
    const QModelIndexList selected = deviceTable_->selectionModel()->selectedRows();
    if (selected.isEmpty()) return -1;
    const int current = deviceTable_->currentRow();
    for (const QModelIndex &index : selected)
        if (index.row() == current) return current;
    return selected.first().row();
}

void MainWindow::updateDeviceDetailsProfile(int row)
{
    if (!deviceDetailsLabel_ || !deviceTable_) return;
    if (row < 0 || row >= deviceTable_->rowCount()) {
        deviceDetailsLabel_->setText(
            tr("No device selected. Select a camera in the live results above to inspect its reported information."));
        return;
    }

    QStringList details;
    for (int column = 1; column < deviceTable_->columnCount(); ++column) {
        const auto *item = deviceTable_->item(row, column);
        const QString value = item && !item->text().trimmed().isEmpty()
            ? item->text() : tr("Not reported");
        details << deviceTable_->horizontalHeaderItem(column)->text() +
                   QStringLiteral(": ") + value;
    }
    const auto *ipItem = deviceTable_->item(row, 1);
    if (ipItem) {
        const auto addDetail = [&details, ipItem](int role, const QString &title) {
            const QString value = ipItem->data(role).toString();
            details << title + QStringLiteral(": ") +
                (value.isEmpty() ? QObject::tr("Not reported") : value);
        };
        addDetail(Qt::UserRole + 1, tr("Network interface"));
        addDetail(Qt::UserRole + 2, tr("ONVIF endpoint"));
        addDetail(Qt::UserRole + 3, tr("Device service URL"));
        addDetail(Qt::UserRole + 4, tr("Network interfaces"));
        addDetail(Qt::UserRole + 5, tr("Reported ONVIF categories and services"));
        addDetail(Qt::UserRole + 6, tr("Open TCP ports (candidate evidence)"));
        addDetail(Qt::UserRole + 7, tr("ONVIF interface token"));
        addDetail(Qt::UserRole + 8, tr("Camera IPv4 address"));
        addDetail(Qt::UserRole + 9, tr("Camera subnet mask"));
        addDetail(Qt::UserRole + 10, tr("Camera gateway"));
        addDetail(Qt::UserRole + 11, tr("Camera DNS server"));
        addDetail(Qt::UserRole + 12, tr("Camera DHCP enabled"));
        addDetail(Qt::UserRole + 14, tr("Last reachability check"));
        addDetail(Qt::UserRole + 15, tr("Last successful response"));
        addDetail(Qt::UserRole + 16, tr("IPv4 configuration verified"));
        addDetail(Qt::UserRole + 19, tr("Last seen (UTC)"));
    }

    if (ipItem) {
        DeviceRecord compatibilityDevice;
        compatibilityDevice.ipAddress = ipItem->text();
        compatibilityDevice.deviceServiceUrl = ipItem->data(Qt::UserRole + 3).toString();
        compatibilityDevice.capabilities = ipItem->data(Qt::UserRole + 5).toString()
            .split(QStringLiteral(", "), Qt::SkipEmptyParts);
        if (const auto *sourcesItem = deviceTable_->item(row, 8))
            compatibilityDevice.discoverySources = sourcesItem->text().split(QStringLiteral(", "), Qt::SkipEmptyParts);
        details << tr("OPERATION COMPATIBILITY (evidence-based)");
        for (const auto &entry : OperationCompatibility::evaluate(compatibilityDevice)) {
            details << tr("%1: %2. %3")
                .arg(entry.operation, OperationCompatibility::statusLabel(entry.status), entry.evidence);
        }
    }

    QString html = QStringLiteral("<html><body style='margin:2px;font-family:Segoe UI, sans-serif;color:#E7EDF4;'>"
        "<table width='100%' cellspacing='0' cellpadding='8' style='table-layout:fixed;'>");
    for (const QString &detail : details) {
        const int separator = detail.indexOf(QStringLiteral(": "));
        const QString key = (separator >= 0 ? detail.left(separator) : detail).toHtmlEscaped();
        const QString value = (separator >= 0 ? detail.mid(separator + 2) : QString()).toHtmlEscaped();
        html += QStringLiteral("<tr><td width='32%' valign='top' style='color:#A0ADBB;border-bottom:1px solid #2B3948;font-size:12px;'>%1</td>"
            "<td width='68%' valign='top' style='color:#E7EDF4;border-bottom:1px solid #2B3948;font-size:12px;font-weight:600;white-space:normal;overflow-wrap:anywhere;word-break:break-all;'>%2</td></tr>")
            .arg(key, value);
    }
    html += QStringLiteral("</table></body></html>");
    deviceDetailsLabel_->setText(html);
}

void MainWindow::updateSelectedDevicePanel()
{
    if (!selectedDeviceSummary_ || !selectedNetworkSummary_ || !deviceTable_) return;
    const int row = selectedDeviceRow();
    if (row < 0) {
        selectedDeviceSummary_->setText(tr("No device selected"));
        selectedNetworkSummary_->setText(
            tr("Select a device in the results table to see its IP address, identity and connection status."));
        if (firmwareStatusSummary_)
            firmwareStatusSummary_->setText(tr("Select a camera to inspect its reported firmware version."));
        return;
    }

    const auto cell = [this, row](int column) {
        const auto *item = deviceTable_->item(row, column);
        return item ? item->text().trimmed() : QString();
    };
    const auto *ipItem = deviceTable_->item(row, 1);
    const QString deviceType = ipItem
        ? ipItem->data(Qt::UserRole + 17).toString() : QStringLiteral("unknown");
    const QString typeConfidence = ipItem
        ? ipItem->data(Qt::UserRole + 18).toString() : QStringLiteral("Unverified");
    DeviceRecord selectedDevice;
    selectedDevice.manufacturer = cell(3);
    selectedDevice.model = cell(4);
    selectedDevice.discoverySources = cell(8).split(QStringLiteral(", "), Qt::SkipEmptyParts);
    selectedDevice.openPorts = ipItem
        ? ipItem->data(Qt::UserRole + 6).toString().split(QStringLiteral(", "), Qt::SkipEmptyParts)
        : QStringList{};
    selectedDevice.isCandidate = deviceType == QStringLiteral("unknown");
    const DeviceClassifier::Result classification = DeviceClassifier::classify(selectedDevice);
    const QString displayName = cell(2).isEmpty() ? cell(1) : cell(2);
    selectedDeviceSummary_->setText(
        tr("%1\n%2 · %3")
            .arg(displayName, classification.displayLabel(), typeConfidence));

    const QString manufacturer = cell(3).isEmpty() ? tr("Unknown manufacturer") : cell(3);
    const QString model = cell(4).isEmpty() ? tr("Model not reported") : cell(4);
    const QString status = cell(11).isEmpty() ? tr("Not checked") : cell(11);
    const QString source = cell(8).isEmpty() ? tr("Network candidate") : cell(8);
    const QString interfaceName = ipItem
        ? ipItem->data(Qt::UserRole + 1).toString() : QString();
    QStringList overview{
        tr("IP address: %1").arg(cell(1)),
        tr("Manufacturer: %1").arg(manufacturer),
        tr("Model: %1").arg(model),
        tr("Status: %1").arg(status),
        tr("Found via: %1").arg(source)
    };
    if (!interfaceName.isEmpty())
        overview << tr("Network: %1").arg(interfaceName);
    if (status.compare(QStringLiteral("Unreachable"), Qt::CaseInsensitive) == 0 ||
        status.compare(QStringLiteral("Not reachable"), Qt::CaseInsensitive) == 0) {
        overview << tr("Check camera power, cable/PoE, adapter selection and subnet.");
    }
    selectedNetworkSummary_->setText(overview.join(QLatin1Char('\n')));

    if (firmwareStatusSummary_) {
        const QString firmware = cell(6);
        firmwareStatusSummary_->setText(
            tr("Reported firmware: %1")
                .arg(firmware.isEmpty() ? tr("Not reported") : firmware));
    }
}

void MainWindow::updateLocalNetworkSummary()
{
    if (!localNetworkSummary_ || !interfaceSelector_) return;
    const QString interfaceName = interfaceSelector_->currentData().toString();
    if (interfaceName.isEmpty()) {
        QStringList details{tr("Discovery scope: all active IPv4 interfaces")};
        int interfaceCount = 0;
        for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
            const auto flags = interface.flags();
            if (!flags.testFlag(QNetworkInterface::IsUp) ||
                !flags.testFlag(QNetworkInterface::IsRunning) ||
                flags.testFlag(QNetworkInterface::IsLoopBack)) continue;
            QStringList addresses;
            for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
                if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol && !entry.ip().isLoopback())
                    addresses << QStringLiteral("%1/%2").arg(entry.ip().toString()).arg(entry.prefixLength());
            }
            if (addresses.isEmpty()) continue;
            ++interfaceCount;
            details << tr("%1 (%2): %3")
                .arg(interface.humanReadableName(), interface.name(), addresses.join(QStringLiteral(", ")));
        }
        details << tr("Subnet scanning requires selecting one specific interface.");
        localNetworkSummary_->setText(details.join(QLatin1Char('\n')));
        if (interfaceCount == 0)
            localNetworkSummary_->setText(tr("No active IPv4 interfaces are available."));
        return;
    }
    const QNetworkInterface interface = QNetworkInterface::interfaceFromName(interfaceName);
    if (!interface.isValid()) {
        localNetworkSummary_->setText(tr("No active network interface is selected."));
        return;
    }

    QStringList details;
    details << tr("Interface: %1").arg(interface.humanReadableName());
    details << tr("System name: %1").arg(interface.name());
    details << tr("Hardware address: %1").arg(
        interface.hardwareAddress().isEmpty() ? tr("Not reported") : interface.hardwareAddress());
    details << tr("MTU: %1").arg(tr("Not reported"));
    bool foundIpv4 = false;
    QStringList ipv6Addresses;
    for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
        if (entry.ip().isLoopback()) continue;
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
            foundIpv4 = true;
            details << tr("IPv4 address: %1").arg(entry.ip().toString());
            details << tr("Subnet prefix: /%1").arg(entry.prefixLength());
            if (!entry.broadcast().isNull())
                details << tr("Broadcast: %1").arg(entry.broadcast().toString());
        } else if (entry.ip().protocol() == QAbstractSocket::IPv6Protocol) {
            ipv6Addresses << QStringLiteral("%1/%2").arg(entry.ip().toString()).arg(entry.prefixLength());
        }
    }
    if (!ipv6Addresses.isEmpty())
        details << tr("IPv6 addresses: %1").arg(ipv6Addresses.join(QStringLiteral(", ")));
    const auto interfaceFlags = interface.flags();
    const QString linkState = !interfaceFlags.testFlag(QNetworkInterface::IsUp)
        ? tr("Disabled")
        : (interfaceFlags.testFlag(QNetworkInterface::IsRunning) ? tr("Up") : tr("Link down"));
    details << tr("Link state: %1").arg(linkState);
    details << systemRouteDiagnostics(interface);
    if (!foundIpv4) {
        details << tr("IPv4 address: Not available");
        if (!interfaceFlags.testFlag(QNetworkInterface::IsRunning)) {
            details << tr("Check the Ethernet cable, camera power/PoE and selected PC adapter.");
        } else {
            details << tr("Wait for DHCP or automatic link-local addressing. If the camera uses a factory static IP, consult its exact model manual and set a temporary PC adapter address in the same subnet yourself. Oxita will not change PC network settings silently.");
        }
    }
    localNetworkSummary_->setText(details.join(QLatin1Char('\n')));
}

void MainWindow::updateStatus(const QString &message)
{
    if (statusLabel_) statusLabel_->setText(message);
}
void MainWindow::updateDeviceSummary()
{
    const int count = deviceTable_ ? deviceTable_->rowCount() : 0;
    int reachable = 0;
    int unreachable = 0;
    int cameras = 0;
    if (deviceTable_) {
        for (int row = 0; row < count; ++row) {
            const auto *reachability = deviceTable_->item(row, 11);
            const QString status = reachability ? reachability->text().trimmed() : QString();
            if (status.compare(QStringLiteral("Reachable"), Qt::CaseInsensitive) == 0)
                ++reachable;
            else if (status.compare(QStringLiteral("Unreachable"), Qt::CaseInsensitive) == 0 ||
                     status.compare(QStringLiteral("Not reachable"), Qt::CaseInsensitive) == 0 ||
                     status.compare(QStringLiteral("No response"), Qt::CaseInsensitive) == 0)
                ++unreachable;
            const auto *type = deviceTable_->item(row, 12);
            if (type && (type->text().contains(QStringLiteral("camera"), Qt::CaseInsensitive) ||
                         type->text().contains(QStringLiteral("NVR"), Qt::CaseInsensitive)))
                ++cameras;
        }
    }
    if (deviceCountValue_)
        deviceCountValue_->setText(tr("%1 devices").arg(count));
    if (liveCountMetric_) liveCountMetric_->setText(QString::number(count));
    if (reachableMetric_) reachableMetric_->setText(QString::number(reachable));
    if (unreachableMetric_) unreachableMetric_->setText(QString::number(unreachable));
    if (cameraMetric_) cameraMetric_->setText(QString::number(cameras));
    if (summaryLabel_) {
        int checked = 0;
        for (int row = 0; row < count; ++row) {
            const auto *item = deviceTable_->item(row, 0);
            if (item && item->checkState() == Qt::Checked) ++checked;
        }
        summaryLabel_->setText(tr("%1 devices · %2 selected").arg(count).arg(checked));
    }
    if (inventoryEmptyState_ && count == 0) {
        inventoryEmptyState_->setText(
            tr("No live scan results yet.\nChoose a network interface above and select Discover cameras to find devices on your LAN."));
        inventoryEmptyState_->show();
    }
}

void MainWindow::upsertDevice(DeviceRecord device)
{
    int row = -1;
    for (int i = 0; i < deviceTable_->rowCount(); ++i) {
        const auto *macItem = deviceTable_->item(i, 5);
        const auto *ipItem = deviceTable_->item(i, 1);
        const auto *serialItem = deviceTable_->item(i, 9);
        const auto *manufacturerItem = deviceTable_->item(i, 3);
        const QString existingMac = macItem ? macItem->text().trimmed() : QString();
        const QString existingIp = ipItem ? ipItem->text().trimmed() : QString();
        const QString existingEndpoint = ipItem
            ? ipItem->data(Qt::UserRole + 2).toString().trimmed() : QString();
        const QString incomingMac = device.macAddress.trimmed();
        const QString incomingEndpoint = device.onvifEndpoint.trimmed();
        const QString normalizedExistingMac = DeviceIdentity::normalizeMacAddress(existingMac);
        const QString normalizedIncomingMac = DeviceIdentity::normalizeMacAddress(incomingMac);
        const bool compatibleMac = normalizedExistingMac.isEmpty() ||
            normalizedIncomingMac.isEmpty() ||
            normalizedExistingMac == normalizedIncomingMac;
        const bool sameMac = !normalizedIncomingMac.isEmpty() &&
            normalizedIncomingMac == normalizedExistingMac;
        const auto knownIdentityValue = [](const QString &value) {
            const QString normalized = value.trimmed().toLower();
            return !normalized.isEmpty() && normalized != QStringLiteral("n/a") &&
                !normalized.contains(QStringLiteral("unknown")) &&
                !normalized.contains(QStringLiteral("unverified"));
        };
        const QString existingSerial = serialItem ? serialItem->text().trimmed() : QString();
        const QString existingManufacturer = manufacturerItem ? manufacturerItem->text().trimmed() : QString();
        const bool existingSerialKnown = knownIdentityValue(existingSerial);
        const bool incomingSerialKnown = knownIdentityValue(device.serialNumber);
        const bool existingManufacturerKnown = knownIdentityValue(existingManufacturer);
        const bool incomingManufacturerKnown = knownIdentityValue(device.manufacturer);
        const bool serialConflict = existingSerialKnown && incomingSerialKnown &&
            (existingSerial.compare(device.serialNumber.trimmed(), Qt::CaseInsensitive) != 0 ||
             (existingManufacturerKnown && incomingManufacturerKnown &&
              existingManufacturer.compare(device.manufacturer.trimmed(), Qt::CaseInsensitive) != 0));
        const bool sameSerial = compatibleMac && existingSerialKnown && incomingSerialKnown &&
            existingManufacturerKnown && incomingManufacturerKnown &&
            existingSerial.compare(device.serialNumber.trimmed(), Qt::CaseInsensitive) == 0 &&
            existingManufacturer.compare(device.manufacturer.trimmed(), Qt::CaseInsensitive) == 0;
        const bool existingHasStrongIdentity = !normalizedExistingMac.isEmpty() ||
            (existingSerialKnown && existingManufacturerKnown);
        const bool incomingHasStrongIdentity = !normalizedIncomingMac.isEmpty() ||
            (incomingSerialKnown && incomingManufacturerKnown);
        const bool sameMacWithoutSerialConflict = sameMac && !serialConflict;
        const bool unrelatedStrongIdentities = existingHasStrongIdentity &&
            incomingHasStrongIdentity && !sameMacWithoutSerialConflict && !sameSerial;
        const bool sameEndpoint = compatibleMac && !serialConflict &&
            !unrelatedStrongIdentities && !incomingEndpoint.isEmpty() &&
            !existingEndpoint.isEmpty() &&
            incomingEndpoint.compare(existingEndpoint, Qt::CaseInsensitive) == 0;
        const bool sameInterface = existing.interfaceName.trimmed().isEmpty() ||
            device.interfaceName.trimmed().isEmpty() ||
            existing.interfaceName.trimmed() == device.interfaceName.trimmed();
        const bool sameIpWithoutIdentityConflict = sameInterface &&
            compatibleMac && !serialConflict && !unrelatedStrongIdentities &&
            !device.ipAddress.trimmed().isEmpty() &&
            existingIp.compare(device.ipAddress.trimmed(), Qt::CaseInsensitive) == 0;
        if (sameMacWithoutSerialConflict || sameEndpoint || sameSerial || sameIpWithoutIdentityConflict) {
            row = i;
            break;
        }
    }
    {
        const bool observedOnNetwork = device.isCandidate ||
            device.discoverySources.contains(QStringLiteral("ONVIF WS-Discovery")) ||
            device.discoverySources.contains(QStringLiteral("ONVIF GetDeviceInformation")) ||
            device.discoverySources.contains(QStringLiteral("Project UDP 9988")) ||
            device.discoverySources.contains(QStringLiteral("SSDP/UPnP"));
        if (observedOnNetwork) {
            device.lastSeenAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            device.reachabilityStatus = QStringLiteral("Reachable");
            device.reachabilityCheckedAt = device.lastSeenAt;
            device.lastSuccessfulResponseAt = device.lastSeenAt;
        }
    }
    device.lastSeenAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    if (row >= 0) {
        DeviceRecord existing;
        const auto *ipItem = deviceTable_->item(row, 1);
        const auto cellText = [this, row](int column) {
            const auto *item = deviceTable_->item(row, column);
            return item ? item->text() : QString();
        };
        existing.ipAddress = cellText(1);
        existing.userLabel = cellText(2);
        if (existing.userLabel == QStringLiteral("Unverified candidate"))
            existing.userLabel.clear();
        existing.manufacturer = cellText(3);
        existing.model = cellText(4);
        existing.macAddress = cellText(5);
        existing.firmwareVersion = cellText(6);
        existing.activationState = cellText(7);
        existing.discoverySources = cellText(8).split(QStringLiteral(", "), Qt::SkipEmptyParts);
        existing.serialNumber = cellText(9);
        existing.hardwareId = cellText(10);
        existing.reachabilityStatus = cellText(11);
        if (existing.reachabilityStatus.isEmpty())
            existing.reachabilityStatus = QStringLiteral("Not checked");
        if (existing.activationState.isEmpty())
            existing.activationState = QStringLiteral("Unknown");
        if (ipItem) {
            existing.interfaceName = ipItem->data(Qt::UserRole + 1).toString();
            existing.onvifEndpoint = ipItem->data(Qt::UserRole + 2).toString();
            existing.deviceServiceUrl = ipItem->data(Qt::UserRole + 3).toString();
            existing.networkSummary = ipItem->data(Qt::UserRole + 4).toString();
            existing.capabilities = ipItem->data(Qt::UserRole + 5).toString().split(QStringLiteral(", "), Qt::SkipEmptyParts);
            existing.openPorts = ipItem->data(Qt::UserRole + 6).toString().split(QStringLiteral(", "), Qt::SkipEmptyParts);
            existing.networkInterfaceToken = ipItem->data(Qt::UserRole + 7).toString();
            existing.ipv4Address = ipItem->data(Qt::UserRole + 8).toString();
            existing.ipv4SubnetMask = ipItem->data(Qt::UserRole + 9).toString();
            existing.ipv4Gateway = ipItem->data(Qt::UserRole + 10).toString();
            existing.ipv4DnsServer = ipItem->data(Qt::UserRole + 11).toString();
            const QString dhcp = ipItem->data(Qt::UserRole + 12).toString();
            existing.ipv4ConfigurationKnown = dhcp == QStringLiteral("true") ||
                                               dhcp == QStringLiteral("false");
            existing.ipv4DhcpEnabled = dhcp == QStringLiteral("true");
            existing.isCandidate = ipItem->data(Qt::UserRole + 13).toBool();
        }
        device = DeviceIdentity::mergeObservations(existing, device);
    }
    if (row < 0) { row = deviceTable_->rowCount(); deviceTable_->insertRow(row); }
    QString oldLabel = deviceTable_->item(row, 2) ? deviceTable_->item(row, 2)->text() : QString();
    if (oldLabel == QStringLiteral("Unverified candidate"))
        oldLabel.clear();
    const auto *previousCheck = deviceTable_->item(row, 0);
    const Qt::CheckState previousCheckState = previousCheck ? previousCheck->checkState() : Qt::Unchecked;
    auto *check = new QTableWidgetItem();
    check->setFlags(check->flags() | Qt::ItemIsUserCheckable);
    check->setCheckState(previousCheckState);
    deviceTable_->setItem(row, 0, check);
    const auto *previousIpItem = deviceTable_->item(row, 1);
    auto *ipItem = new QTableWidgetItem(device.ipAddress);
    // Keep scanned IPv4 addresses readable even if a platform palette overrides the table text colour.
    ipItem->setForeground(QColor(QStringLiteral("#F4F4F4")));
    const bool networkInterfacesUpdated =
        device.discoverySources.contains(QStringLiteral("ONVIF GetNetworkInterfaces"));
    const bool addressChanged = previousIpItem &&
        previousIpItem->text().trimmed().compare(device.ipAddress.trimmed(), Qt::CaseInsensitive) != 0;
    const bool clearStaleAddressBoundState = addressChanged ||
        (networkInterfacesUpdated && !device.ipv4ConfigurationKnown);
    const auto keepExistingWhenEmpty = [previousIpItem, ipItem](int role, const QString &incoming) {
        const QString value = incoming.isEmpty() && previousIpItem
            ? previousIpItem->data(role).toString() : incoming;
        ipItem->setData(role, value);
    };
    const auto keepNetworkWhenEmpty = [previousIpItem, ipItem, clearStaleAddressBoundState](int role, const QString &incoming) {
        const QString value = incoming.isEmpty() && previousIpItem && !clearStaleAddressBoundState
            ? previousIpItem->data(role).toString() : incoming;
        ipItem->setData(role, value);
    };
    keepNetworkWhenEmpty(Qt::UserRole + 1, device.interfaceName);
    keepExistingWhenEmpty(Qt::UserRole + 2, device.onvifEndpoint);
    keepNetworkWhenEmpty(Qt::UserRole + 3, device.deviceServiceUrl);
    keepNetworkWhenEmpty(Qt::UserRole + 4, device.networkSummary);
    keepExistingWhenEmpty(Qt::UserRole + 5, device.capabilities.join(QStringLiteral(", ")));
    keepNetworkWhenEmpty(Qt::UserRole + 6, device.openPorts.join(QStringLiteral(", ")));
    if (networkInterfacesUpdated && !device.ipv4ConfigurationKnown) {
        // An unmatched ONVIF interface response must revoke stale write data.
        ipItem->setData(Qt::UserRole + 7, QString());
        ipItem->setData(Qt::UserRole + 8, QString());
        ipItem->setData(Qt::UserRole + 9, QString());
        ipItem->setData(Qt::UserRole + 10, QString());
    } else {
        keepNetworkWhenEmpty(Qt::UserRole + 7, device.networkInterfaceToken);
        keepNetworkWhenEmpty(Qt::UserRole + 8, device.ipv4Address);
        keepNetworkWhenEmpty(Qt::UserRole + 9, device.ipv4SubnetMask);
        keepNetworkWhenEmpty(Qt::UserRole + 10, device.ipv4Gateway);
    }
    keepNetworkWhenEmpty(Qt::UserRole + 11, device.ipv4DnsServer);
    keepExistingWhenEmpty(Qt::UserRole + 14, device.reachabilityCheckedAt);
    keepExistingWhenEmpty(Qt::UserRole + 15, device.lastSuccessfulResponseAt);
    ipItem->setData(Qt::UserRole + 19, device.lastSeenAt);
    if (networkInterfacesUpdated) {
        ipItem->setData(Qt::UserRole + 12, device.ipv4ConfigurationKnown
            ? (device.ipv4DhcpEnabled ? QStringLiteral("true") : QStringLiteral("false"))
            : QString());
    } else if (clearStaleAddressBoundState) {
        ipItem->setData(Qt::UserRole + 12, QString());
    } else {
        ipItem->setData(Qt::UserRole + 12, device.ipv4ConfigurationKnown
            ? (device.ipv4DhcpEnabled ? QStringLiteral("true") : QStringLiteral("false"))
            : (previousIpItem ? previousIpItem->data(Qt::UserRole + 12) : QVariant()));
    }
    ipItem->setData(Qt::UserRole + 13, device.isCandidate);
    ipItem->setData(Qt::UserRole + 16, networkInterfacesUpdated
        ? device.ipv4ConfigurationKnown
        : clearStaleAddressBoundState
            ? false
            : (device.ipv4ConfigurationKnown ||
               (previousIpItem && previousIpItem->data(Qt::UserRole + 16).toBool())));
    const DeviceClassifier::Result classification = DeviceClassifier::classify(device);
    ipItem->setData(Qt::UserRole + 17, classification.key());
    ipItem->setData(Qt::UserRole + 18, classification.confidenceLabel());
    ipItem->setToolTip(tr("Device type: %1 (%2)\n%3")
        .arg(classification.displayLabel(), classification.confidenceLabel(), classification.reason));
    const QStringList values = {
        device.ipAddress, !device.userLabel.isEmpty() ? device.userLabel : (oldLabel.isEmpty() && device.isCandidate ? QStringLiteral("Unverified candidate") : oldLabel),
        device.manufacturer, device.model, device.macAddress,
        device.firmwareVersion, device.activationState,
        device.discoverySources.join(QStringLiteral(", ")), device.serialNumber, device.hardwareId,
        (device.reachabilityStatus == QStringLiteral("Not checked") && deviceTable_->item(row, 11)
            ? deviceTable_->item(row, 11)->text()
            : (device.reachabilityStatus == QStringLiteral("Unreachable")
                ? QStringLiteral("Not reachable") : device.reachabilityStatus)),
        classification.displayLabel()
    };
    for (int col = 0; col < values.size(); ++col)
        deviceTable_->setItem(row, col + 1, col == 0 ? ipItem : new QTableWidgetItem(values.at(col)));

    // Give operational states a restrained visual treatment so users can scan
    // the inventory quickly without relying on colour alone.
    for (int column : {7, 11}) {
        auto *stateItem = deviceTable_->item(row, column);
        if (!stateItem) continue;
        stateItem->setTextAlignment(Qt::AlignCenter);
        stateItem->setFont(QFont(QStringLiteral("Segoe UI"), 9, QFont::DemiBold));
        const QString state = stateItem->text();
        if ((column == 11 && state.compare(QStringLiteral("Reachable"), Qt::CaseInsensitive) == 0) ||
            (column == 7 && state.compare(QStringLiteral("Activated"), Qt::CaseInsensitive) == 0)) {
            stateItem->setForeground(QColor(QStringLiteral("#7FE0AE")));
            stateItem->setBackground(QColor(QStringLiteral("#18392B")));
        } else if ((column == 11 && (state.compare(QStringLiteral("Unreachable"), Qt::CaseInsensitive) == 0 ||
                                    state.compare(QStringLiteral("Not reachable"), Qt::CaseInsensitive) == 0)) ||
                   (column == 7 && state.compare(QStringLiteral("Not activated"), Qt::CaseInsensitive) == 0)) {
            stateItem->setForeground(column == 11 ? QColor(QStringLiteral("#FF929A")) : QColor(QStringLiteral("#F2C46D")));
            stateItem->setBackground(column == 11 ? QColor(QStringLiteral("#452329")) : QColor(QStringLiteral("#40351F")));
        } else {
            stateItem->setForeground(QColor(QStringLiteral("#C5C5C5")));
            stateItem->setBackground(QColor(QStringLiteral("#303030")));
        }
        if (column == 11 && state.compare(QStringLiteral("Reachable"), Qt::CaseInsensitive) == 0)
            stateItem->setToolTip(tr("Reachable: at least one tested TCP service accepted a connection. Streaming and login are not implied."));
        else if (column == 11 && (state.compare(QStringLiteral("Unreachable"), Qt::CaseInsensitive) == 0 ||
                                  state.compare(QStringLiteral("Not reachable"), Qt::CaseInsensitive) == 0))
            stateItem->setToolTip(tr("Not reachable: no tested TCP service responded. Check power, cabling, subnet, IP address, firewall and service ports."));
        else
            stateItem->setToolTip(state);
    }
    for (int column = 1; column < deviceTable_->columnCount(); ++column) {
        if (column == 11) continue; // Preserve the evidence-based reachability help above.
        if (auto *item = deviceTable_->item(row, column))
            item->setToolTip(item->text().isEmpty() ? tr("Not reported by this device") : item->text());
    }
    updateDeviceSummary();
    applyFilters();
    if (row == selectedDeviceRow()) {
        updateDeviceDetailsProfile(row);
        updateSelectedDevicePanel();
    }
    saveInventoryRecord(device);
}









void MainWindow::planDifferentSubnetRecovery()
{
    const QString selectedName = interfaceSelector_ ? interfaceSelector_->currentData().toString() : QString();
    QNetworkInterface selectedInterface;
    for (const QNetworkInterface &candidate : QNetworkInterface::allInterfaces()) {
        if ((!selectedName.isEmpty() && candidate.name() == selectedName) ||
            (selectedName.isEmpty() && interfaceSelector_ &&
             candidate.humanReadableName() == interfaceSelector_->currentText())) {
            selectedInterface = candidate;
            break;
        }
    }
    if (!selectedInterface.isValid()) {
        QMessageBox::warning(this, tr("Select camera network"),
            tr("Select the Ethernet or Wi-Fi adapter connected to the camera network first."));
        return;
    }
    QNetworkAddressEntry hostEntry;
    bool foundAddress = false;
    for (const QNetworkAddressEntry &entry : selectedInterface.addressEntries()) {
        if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol &&
            entry.prefixLength() >= 1 && entry.prefixLength() <= 30) {
            hostEntry = entry;
            foundAddress = true;
            break;
        }
    }
    if (!foundAddress) {
        QMessageBox::warning(this, tr("Host prefix unavailable"),
            tr("The selected adapter has no verified IPv4 address/prefix. Recovery planning is blocked rather than guessing."));
        return;
    }
    bool ok = false;
    const QString cameraAddress = QInputDialog::getText(this, tr("Different-subnet recovery"),
        tr("Camera IPv4 address:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || cameraAddress.isEmpty()) return;
    const int cameraPrefix = QInputDialog::getInt(this, tr("Camera subnet"),
        tr("Camera IPv4 prefix length (1–30):"), 24, 1, 30, 1, &ok);
    if (!ok) return;
    const QString gateway = QInputDialog::getText(this, tr("Original adapter settings"),
        tr("Current default gateway (leave blank if unknown):"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok) return;
    const QStringList modes{tr("DHCP"), tr("Static"), tr("Unknown")};
    const QString mode = QInputDialog::getItem(this, tr("Original adapter settings"),
        tr("Current host configuration mode:"), modes, 2, false, &ok);
    if (!ok) return;

    const auto plan = SafeSubnetRecovery::buildPlan(cameraAddress, cameraPrefix,
        {hostEntry.ip().toString(), hostEntry.prefixLength(), gateway, mode},
        gateway.isEmpty() ? QSet<QString>{} : QSet<QString>{gateway});
    QStringList report{plan.diagnostic};
    if (!plan.temporaryHostAddress.isEmpty())
        report << tr("Suggested temporary host address: %1/%2")
            .arg(plan.temporaryHostAddress).arg(plan.temporaryHostPrefixLength);
    if (!plan.manualSteps.isEmpty())
        report << tr("\nMANUAL STEPS\n%1").arg(plan.manualSteps.join(QStringLiteral("\n")));
    if (!plan.restorationSteps.isEmpty())
        report << tr("\nRESTORATION STEPS\n%1").arg(plan.restorationSteps.join(QStringLiteral("\n")));
    report << tr("\nNo OS network settings are changed by this workflow. A suggested address is not proof of vacancy; verify it independently before applying it.");
    recordOperation(tr("Different-subnet recovery plan"), cameraAddress,
        QString::number(static_cast<int>(plan.state)), report.join(QLatin1Char('\n')));
    QMessageBox::information(this, tr("Recovery plan · manual only"), report.join(QLatin1Char('\n')));
}

void MainWindow::addManualDevice()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Add temporary device candidate"));
    dialog.setMinimumWidth(480);
    auto *layout = new QVBoxLayout(&dialog);
    auto *heading = new QLabel(tr("Add a device manually"), &dialog);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(
        tr("Add an IP candidate to this live session. It is not saved and does not prove that a camera is present or reachable."),
        &dialog));

    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    auto *addressEdit = new QLineEdit(&dialog);
    addressEdit->setObjectName(QStringLiteral("manualAddress"));
    addressEdit->setPlaceholderText(tr("192.168.1.100 or camera.local"));
    auto *nameEdit = new QLineEdit(&dialog);
    nameEdit->setObjectName(QStringLiteral("manualDeviceName"));
    nameEdit->setPlaceholderText(tr("e.g. Front entrance"));
    auto *manufacturerEdit = new QLineEdit(&dialog);
    manufacturerEdit->setObjectName(QStringLiteral("manualManufacturer"));
    manufacturerEdit->setPlaceholderText(tr("Optional"));
    auto *modelEdit = new QLineEdit(&dialog);
    modelEdit->setObjectName(QStringLiteral("manualModel"));
    modelEdit->setPlaceholderText(tr("Optional"));
    form->addRow(tr("IP address or hostname *"), addressEdit);
    form->addRow(tr("Device name"), nameEdit);
    form->addRow(tr("Manufacturer"), manufacturerEdit);
    form->addRow(tr("Model"), modelEdit);
    layout->addLayout(form);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveManualDeviceButton"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&dialog, addressEdit] {
        const QString input = addressEdit->text().trimmed();
        QHostAddress address;
        const bool validIpv4 = address.setAddress(input) &&
            address.protocol() == QAbstractSocket::IPv4Protocol &&
            !address.isNull() && !address.isLoopback() && !address.isMulticast();
        static const QRegularExpression hostnamePattern(
            QStringLiteral("^(?=.{1,253}$)(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?)(?:\\.(?:[A-Za-z0-9](?:[A-Za-z0-9-]{0,61}[A-Za-z0-9])?))*\\.?$"));
        const bool numericAddress = QRegularExpression(QStringLiteral("^[0-9.]+$"))
                                        .match(input).hasMatch();
        const bool validHostname = !numericAddress && hostnamePattern.match(input).hasMatch();
        if (!validIpv4 && !validHostname) {
            QMessageBox::warning(&dialog, QObject::tr("Check the device address"),
                QObject::tr("Enter a valid IPv4 address or hostname, such as 192.168.1.100 or camera.local."));
            addressEdit->setFocus();
            return;
        }
        dialog.accept();
    });
    addressEdit->setFocus();
    if (dialog.exec() != QDialog::Accepted) return;

    const QString input = addressEdit->text().trimmed();
    QHostAddress address(input);
    DeviceRecord device;
    device.ipAddress = address.isNull() ? input : address.toString();
    device.userLabel = nameEdit->text().trimmed();
    device.manufacturer = manufacturerEdit->text().trimmed();
    device.model = modelEdit->text().trimmed();
    device.discoverySources << QStringLiteral("Manual");
    device.activationState = QStringLiteral("Unknown");
    upsertDevice(device);
    recordOperation(tr("Manual device entry"), device.ipAddress, tr("Completed"),
                    tr("Manually added to this live session; camera identity and reachability are not verified."));
    refreshOperationHistory();
    updateStatus(tr("Added temporary candidate %1 to the current session. Reachability and identity remain unverified.")
                     .arg(device.ipAddress));
}


void MainWindow::applyFilters()
{
    const QString needle = searchEdit_ ? searchEdit_->text().trimmed() : QString();
    const QString vendor = manufacturerFilter_ ? manufacturerFilter_->currentText() : tr("All manufacturers");
    const QString status = statusFilter_ ? statusFilter_->currentText() : tr("All statuses");
    const QString deviceType = deviceTypeFilter_ ? deviceTypeFilter_->currentData().toString()
                                                  : QStringLiteral("all");
    int visible = 0;
    for (int row = 0; row < deviceTable_->rowCount(); ++row) {
        bool textMatch = needle.isEmpty();
        for (int col = 1; col < deviceTable_->columnCount() && !textMatch; ++col) {
            const auto *item = deviceTable_->item(row, col);
            textMatch = item && item->text().contains(needle, Qt::CaseInsensitive);
        }
        const QString source = deviceTable_->item(row, 8) ? deviceTable_->item(row, 8)->text() : QString();
        const QString activation = deviceTable_->item(row, 7) ? deviceTable_->item(row, 7)->text() : QString();
        const QString manufacturer = deviceTable_->item(row, 3)
            ? deviceTable_->item(row, 3)->text() : QString();
        const bool isOnvif = source.contains(QStringLiteral("ONVIF"), Qt::CaseInsensitive);
        const bool isOxita = manufacturer.compare(QStringLiteral("Oxita"), Qt::CaseInsensitive) == 0 ||
            source.contains(QStringLiteral("Oxita"), Qt::CaseInsensitive) ||
            source.contains(QStringLiteral("Project UDP 9988"), Qt::CaseInsensitive);
        const bool vendorMatch = vendor == tr("All manufacturers") ||
            (vendor == tr("ONVIF devices") && isOnvif) ||
            (vendor == tr("Oxita devices") && isOxita) ||
            (vendor == tr("Other / unknown") && !isOnvif && !isOxita);
        const QString reachability = deviceTable_->item(row, 11) ? deviceTable_->item(row, 11)->text() : QStringLiteral("Not checked");
        const QString classifiedType = deviceTable_->item(row, 1)
            ? deviceTable_->item(row, 1)->data(Qt::UserRole + 17).toString()
            : QStringLiteral("unknown");
        const bool typeMatch = deviceType == QStringLiteral("all") || classifiedType == deviceType;
        const bool statusMatch = status == tr("All statuses") ||
            (status == tr("Online") && reachability == QStringLiteral("Reachable")) ||
            (status == tr("Offline") && (reachability == QStringLiteral("Unreachable") ||
                                                reachability == QStringLiteral("Not reachable"))) ||
            (status == tr("Stale") && reachability == QStringLiteral("Stale")) ||
            (status == tr("Activated") && activation.compare(QStringLiteral("Activated"), Qt::CaseInsensitive) == 0) ||
            (status == tr("Not activated") && activation.compare(QStringLiteral("Not activated"), Qt::CaseInsensitive) == 0);
        const bool show = textMatch && vendorMatch && typeMatch && statusMatch;
        deviceTable_->setRowHidden(row, !show);
        if (show) ++visible;
    }
    const int selectedRow = selectedDeviceRow();
    if (selectedRow >= 0 && deviceTable_->isRowHidden(selectedRow)) {
        deviceTable_->clearSelection();
        deviceTable_->setCurrentCell(-1, -1);
    }
    if (deviceCountValue_) deviceCountValue_->setText(tr("%1 of %2 devices").arg(visible).arg(deviceTable_->rowCount()));
    if (inventoryEmptyState_) {
        if (deviceTable_->rowCount() == 0) {
            inventoryEmptyState_->setText(
                tr("No live scan results yet.\nChoose a network interface above and select Discover cameras to find devices on your LAN."));
            inventoryEmptyState_->show();
        } else if (visible == 0) {
            inventoryEmptyState_->setText(
                tr("No devices match these filters.\nClear your search or choose different device type, manufacturer or status filters."));
            inventoryEmptyState_->show();
        } else {
            inventoryEmptyState_->hide();
        }
    }
}

void MainWindow::editSelectedLabel()
{
    const int row = selectedDeviceRow();
    if (row < 0) {
        updateStatus(tr("Select a device before renaming its label."));
        return;
    }
    const QString current = deviceTable_->item(row, 2) ? deviceTable_->item(row, 2)->text() : QString();
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Rename camera"));
    dialog.setMinimumWidth(420);
    auto *layout = new QVBoxLayout(&dialog);
    auto *heading = new QLabel(tr("Give this camera a recognizable name"), &dialog);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    layout->addWidget(heading);
    layout->addWidget(mutedLabel(tr("This name is stored in the current scan session and does not change the camera's own configuration."), &dialog));
    auto *form = new QFormLayout();
    auto *nameEdit = new QLineEdit(current, &dialog);
    nameEdit->setObjectName(QStringLiteral("deviceFriendlyName"));
    nameEdit->setPlaceholderText(tr("e.g. Warehouse loading bay"));
    form->addRow(tr("Device name"), nameEdit);
    layout->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveDeviceNameButton"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    nameEdit->setFocus();
    nameEdit->selectAll();
    if (dialog.exec() != QDialog::Accepted) return;
    const QString label = nameEdit->text().trimmed();
    if (deviceTable_->item(row, 2)) deviceTable_->item(row, 2)->setText(label);
    updateStatus(tr("Device name changed for this live scan session only."));
    applyFilters();
}


QUrl MainWindow::selectedCameraWebUrl() const
{
    const int row = selectedDeviceRow();
    if (row < 0 || !deviceTable_) return {};
    const auto *item = deviceTable_->item(row, 1);
    if (!item || item->text().trimmed().isEmpty()) return {};

    const QString host = item->text().trimmed();
    const QStringList observedPorts = item->data(Qt::UserRole + 6).toString()
        .split(QStringLiteral(", "), Qt::SkipEmptyParts);
    const CameraWebEndpointDetector detector;
    const auto endpoint = detector.detect(host, observedPorts);
    return endpoint.has_value() ? endpoint->url : QUrl{};
}

void MainWindow::openSelectedLiveView()
{
    const int row = selectedDeviceRow();
    if (row < 0 || !deviceTable_) return;
    const auto *ipItem = deviceTable_->item(row, 1);
    const QString cameraIp = ipItem ? ipItem->text().trimmed() : QString();
    QHostAddress parsedAddress;
    if (!parsedAddress.setAddress(cameraIp) ||
        parsedAddress.protocol() != QAbstractSocket::IPv4Protocol) {
        QMessageBox::warning(this, tr("Camera address unavailable"),
            tr("Select a discovered device with a valid IPv4 address before opening live view."));
        return;
    }
    if (subnetScanner_ && subnetScanner_->isRunning()) {
        updateStatus(tr("Stop the subnet scan before opening camera live view."));
        return;
    }
    CameraLiveViewDialog dialog(cameraIp, this);
    dialog.exec();
}

void MainWindow::openSelectedWebInterface()
{
    const int row = selectedDeviceRow();
    if (row < 0) return;
    const QUrl url = selectedCameraWebUrl();
    if (!url.isValid()) {
        QMessageBox::warning(this, tr("Invalid address"),
                             tr("No validated HTTP(S) setup endpoint responded on the selected device's observed or common web ports. Use supported ONVIF network-management actions where available; otherwise follow the camera's documented setup method. Initialization remains unverified."));
        return;
    }

    const QString label = deviceTable_->item(row, 2)
        ? deviceTable_->item(row, 2)->text().trimmed() : QString();
    const auto *ipItem = deviceTable_->item(row, 1);
    DeviceRecord expectedDevice;
    expectedDevice.id = ipItem ? ipItem->text().trimmed() : url.host();
    expectedDevice.ipAddress = ipItem ? ipItem->text().trimmed() : url.host();
    expectedDevice.userLabel = label;
    expectedDevice.manufacturer = deviceTable_->item(row, 3)
        ? deviceTable_->item(row, 3)->text().trimmed() : QString();
    expectedDevice.model = deviceTable_->item(row, 4)
        ? deviceTable_->item(row, 4)->text().trimmed() : QString();
    expectedDevice.macAddress = deviceTable_->item(row, 5)
        ? deviceTable_->item(row, 5)->text().trimmed() : QString();
    expectedDevice.firmwareVersion = deviceTable_->item(row, 6)
        ? deviceTable_->item(row, 6)->text().trimmed() : QString();
    expectedDevice.serialNumber = deviceTable_->item(row, 9)
        ? deviceTable_->item(row, 9)->text().trimmed() : QString();
    expectedDevice.hardwareId = deviceTable_->item(row, 10)
        ? deviceTable_->item(row, 10)->text().trimmed() : QString();
    expectedDevice.discoverySources = deviceTable_->item(row, 8)
        ? deviceTable_->item(row, 8)->text().split(QStringLiteral(", "), Qt::SkipEmptyParts)
        : QStringList{};
    if (ipItem) {
        expectedDevice.onvifEndpoint = ipItem->data(Qt::UserRole + 2).toString();
        expectedDevice.deviceServiceUrl = ipItem->data(Qt::UserRole + 3).toString();
        expectedDevice.openPorts = ipItem->data(Qt::UserRole + 6).toString()
            .split(QStringLiteral(", "), Qt::SkipEmptyParts);
        expectedDevice.networkInterfaceToken = ipItem->data(Qt::UserRole + 7).toString();
    }
    if (subnetScanner_ && subnetScanner_->isRunning()) {
        updateStatus(tr("Stop the subnet scan before opening camera initialization."));
        return;
    }

    QStringList evidence;
    const InitializationAssessment assessment = initializationEngine_.assess(expectedDevice);
    QString assessmentStatus;
    switch (assessment.status) {
    case InitializationStatus::Unsupported: assessmentStatus = tr("Unsupported"); break;
    case InitializationStatus::PartiallySupported: assessmentStatus = tr("Partially supported"); break;
    case InitializationStatus::ReadyForConfiguration: assessmentStatus = tr("Ready for configuration"); break;
    case InitializationStatus::Initialized: assessmentStatus = tr("Initialized"); break;
    case InitializationStatus::Failed: assessmentStatus = tr("Failed"); break;
    }
    const QString assessmentDetails = tr("Protocol adapter: %1; activation adapter: %2; verified reads: %3; available writes: %4; activation verified: %5.")
        .arg(assessment.adapterId.isEmpty() ? tr("none") : assessment.adapterId,
             assessment.activationAdapterId.isEmpty() ? tr("none") : assessment.activationAdapterId,
             assessment.verifiedReadOperations.isEmpty() ? tr("none") : assessment.verifiedReadOperations.join(QStringLiteral(", ")),
             assessment.implementedWriteOperations.isEmpty() ? tr("none") : assessment.implementedWriteOperations.join(QStringLiteral(", ")),
             assessment.activationVerified ? tr("yes") : tr("no"));
    recordOperation(tr("Initialization capability assessment"), expectedDevice.ipAddress,
                    assessmentStatus, assessmentDetails);
    evidence << tr("Capability assessment: %1").arg(assessmentStatus);
    evidence << tr("Protocol adapter: %1").arg(assessment.adapterId.isEmpty() ? tr("No matching adapter") : assessment.adapterId);
    evidence << tr("Verified read operations: %1").arg(
        assessment.verifiedReadOperations.isEmpty() ? tr("None") : assessment.verifiedReadOperations.join(QStringLiteral(", ")));
    evidence << tr("Implemented write operations: %1").arg(
        assessment.implementedWriteOperations.isEmpty() ? tr("None") : assessment.implementedWriteOperations.join(QStringLiteral(", ")));
    evidence << tr("Activation adapter: %1").arg(
        assessment.activationAdapterId.isEmpty() ? tr("No authorized vendor adapter") : assessment.activationAdapterId);
    evidence << tr("Activation verified: %1").arg(assessment.activationVerified ? tr("Yes") : tr("No"));
    if (!assessment.diagnostics.isEmpty())
        evidence << tr("Notes: %1").arg(assessment.diagnostics.join(QStringLiteral(" | ")));

    QMessageBox preflight(this);
    preflight.setWindowTitle(tr("Open setup / initialize — preflight"));
    preflight.setIcon(QMessageBox::Information);
    preflight.setText(tr("Review the selected camera before opening its setup page."));
    evidence << tr("Device: %1").arg(label.isEmpty() ? expectedDevice.ipAddress : label);
    evidence << tr("Address: %1").arg(expectedDevice.ipAddress);
    evidence << tr("Manufacturer / model: %1 / %2")
                    .arg(expectedDevice.manufacturer.isEmpty() ? tr("Unknown") : expectedDevice.manufacturer,
                         expectedDevice.model.isEmpty() ? tr("Unknown") : expectedDevice.model);
    evidence << tr("Network interface: %1")
                    .arg(interfaceSelector_ && !interfaceSelector_->currentText().isEmpty()
                        ? interfaceSelector_->currentText() : tr("All active interfaces"));
    evidence << tr("Setup endpoint: %1").arg(url.toString());
    evidence << tr("Observed TCP ports: %1")
                    .arg(expectedDevice.openPorts.isEmpty()
                        ? tr("Not reported") : expectedDevice.openPorts.join(QStringLiteral(", ")));
    preflight.setInformativeText(evidence.join(QLatin1Char('\n')) +
        tr("\n\nThe camera's own documented setup process performs activation. Oxita will not guess credentials or report activation as successful merely because the page opens."));
    auto *openSetup = preflight.addButton(tr("Open camera setup"), QMessageBox::AcceptRole);
    preflight.addButton(QMessageBox::Cancel);
    preflight.setDefaultButton(openSetup);
    preflight.exec();
    if (preflight.clickedButton() != openSetup) {
        updateStatus(tr("Camera initialization cancelled before opening the setup page."));
        return;
    }

    // Keep the selected camera identity in the local stack, then end the
    // live scan so setup and the subsequent verification scan are separate
    // sessions with no stale discovery rows mixed together.
    if (discovery_ && discovery_->isRunning())
        discovery_->cancel();
    CameraBrowserDialog browser(url, label, this);
    recordOperation(tr("Camera setup opened"), url.host(), tr("Started"),
                    tr("Opened the camera's own web interface in Oxita. Camera activation is not assumed."));
    const int result = browser.exec();
    if (result != QDialog::Accepted) {
        updateStatus(tr("Camera setup window closed. Initialization has not been verified."));
        return;
    }

    pendingCameraVerification_ = expectedDevice;
    ++pendingCameraVerificationGeneration_;
    pendingCameraVerificationActive_ = true;
    pendingCameraIdentityMatched_ = false;
    recordOperation(tr("Camera setup completed by user"), url.host(), tr("Verification pending"),
                    tr("User indicated setup is complete. A fresh discovery and strong identity match are required; web-page completion alone is not proof of activation."));
    updateStatus(tr("Setup page closed. Rediscovering on the selected network interface to verify the camera…"));
    // Reuse the normal discovery action so Live Scan Results are cleared
    // before the new scan; never leave the pre-initialization snapshot mixed in.
    if (scanButton_ && scanButton_->isEnabled() &&
        discovery_ && !discovery_->isRunning() && !subnetScanner_->isRunning()) {
        scanButton_->click();
    } else {
        pendingCameraVerificationActive_ = false;
        pendingCameraIdentityMatched_ = false;
        ++pendingCameraVerificationGeneration_;
        updateStatus(tr("Could not start verification discovery because another network operation is active. Run Discover cameras when it finishes; setup remains unverified."));
    }
}
