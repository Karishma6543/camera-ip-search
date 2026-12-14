#include "discovery/subnet_scanner.h"

#include <QtTest>

class SubnetScannerTest final : public QObject
{
    Q_OBJECT
private slots:
    void rejectsInvalidInterface();
    void rejectsEmptyInterfaceTargetList();
    void rejectsNetmaskPrefixMismatch();
    void rejectsPointToPointAndHostOnlySubnets();
    void validatesSubnetBoundaryAddresses();
    void aggregatesMultipleOpenPortsWithoutDuplicates();
    void overlappingInterfacesKeepDistinctHostKeys();
    void cancelsAnActiveSubnetScan();
};

void SubnetScannerTest::rejectsEmptyInterfaceTargetList()
{
    SubnetScanner scanner;
    QVERIFY(!scanner.start(QVector<SubnetScanner::InterfaceTarget>{}, 256));
    QVERIFY(!scanner.isRunning());
}

void SubnetScannerTest::rejectsInvalidInterface()
{
    QNetworkAddressEntry entry;
    entry.setIp(QHostAddress(QStringLiteral("192.0.2.10")));
    entry.setNetmask(QHostAddress(QStringLiteral("255.255.255.0")));
    entry.setPrefixLength(24);

    SubnetScanner scanner;
    QVERIFY(!scanner.start(QNetworkInterface(), entry));
    QVERIFY(!scanner.isRunning());
}

void SubnetScannerTest::rejectsNetmaskPrefixMismatch()
{
    QNetworkAddressEntry entry;
    entry.setIp(QHostAddress(QStringLiteral("192.0.2.10")));
    entry.setPrefixLength(24);
    entry.setNetmask(QHostAddress(QStringLiteral("255.0.255.0")));
    QVERIFY(!SubnetScanner::isUsableSubnet(entry));
}

void SubnetScannerTest::rejectsPointToPointAndHostOnlySubnets()
{
    QNetworkAddressEntry pointToPoint;
    pointToPoint.setIp(QHostAddress(QStringLiteral("192.0.2.10")));
    pointToPoint.setNetmask(QHostAddress(QStringLiteral("255.255.255.254")));
    pointToPoint.setPrefixLength(31);
    QVERIFY(!SubnetScanner::isUsableSubnet(pointToPoint));

    QNetworkAddressEntry hostOnly;
    hostOnly.setIp(QHostAddress(QStringLiteral("192.0.2.10")));
    hostOnly.setNetmask(QHostAddress(QStringLiteral("255.255.255.255")));
    hostOnly.setPrefixLength(32);
    QVERIFY(!SubnetScanner::isUsableSubnet(hostOnly));

    // A /32 at the maximum unsigned IPv4 value must not wrap arithmetic and
    // accidentally turn into a scan of 0.0.0.0/24.
    QNetworkAddressEntry maximumAddress;
    maximumAddress.setIp(QHostAddress(QStringLiteral("255.255.255.255")));
    maximumAddress.setNetmask(QHostAddress(QStringLiteral("255.255.255.255")));
    maximumAddress.setPrefixLength(32);
    QVERIFY(!SubnetScanner::isUsableSubnet(maximumAddress));

    QNetworkAddressEntry validHost;
    validHost.setIp(QHostAddress(QStringLiteral("192.0.2.10")));
    validHost.setNetmask(QHostAddress(QStringLiteral("255.255.255.0")));
    validHost.setPrefixLength(24);
    QVERIFY(SubnetScanner::isUsableSubnet(validHost));
}


void SubnetScannerTest::validatesSubnetBoundaryAddresses()
{
    const auto makeEntry = [](const QString &ip, const QString &mask, int prefix) {
        QNetworkAddressEntry entry;
        entry.setIp(QHostAddress(ip));
        entry.setNetmask(QHostAddress(mask));
        entry.setPrefixLength(prefix);
        return entry;
    };

    QVERIFY(!SubnetScanner::isUsableSubnet(
        makeEntry(QStringLiteral("192.0.2.0"), QStringLiteral("255.255.255.0"), 24)));
    QVERIFY(!SubnetScanner::isUsableSubnet(
        makeEntry(QStringLiteral("192.0.2.255"), QStringLiteral("255.255.255.0"), 24)));
    QVERIFY(SubnetScanner::isUsableSubnet(
        makeEntry(QStringLiteral("192.0.2.1"), QStringLiteral("255.255.255.0"), 24)));
    QVERIFY(SubnetScanner::isUsableSubnet(
        makeEntry(QStringLiteral("192.0.2.2"), QStringLiteral("255.255.255.252"), 30)));
    QVERIFY(SubnetScanner::isUsableSubnet(
        makeEntry(QStringLiteral("192.0.2.1"), QStringLiteral("255.255.255.252"), 30)));
}


void SubnetScannerTest::aggregatesMultipleOpenPortsWithoutDuplicates()
{
    DeviceRecord candidate;
    candidate.ipAddress = QStringLiteral("192.0.2.55");
    QVERIFY(SubnetScanner::appendOpenPort(candidate, 80));
    QVERIFY(SubnetScanner::appendOpenPort(candidate, 554));
    QVERIFY(SubnetScanner::appendOpenPort(candidate, 25001));
    QVERIFY(!SubnetScanner::appendOpenPort(candidate, 80));
    QVERIFY(!SubnetScanner::appendOpenPort(candidate, 25001));
    QCOMPARE(candidate.openPorts, QStringList({QStringLiteral("80"), QStringLiteral("554"), QStringLiteral("25001")}));
}

void SubnetScannerTest::overlappingInterfacesKeepDistinctHostKeys()
{
    const QString ethernet = SubnetScanner::hostIdentityKey(
        QStringLiteral("192.0.2.55"), QStringLiteral("eth0"));
    const QString wifi = SubnetScanner::hostIdentityKey(
        QStringLiteral("192.0.2.55"), QStringLiteral("wlan0"));
    QVERIFY(ethernet != wifi);
    QCOMPARE(ethernet, SubnetScanner::hostIdentityKey(
        QStringLiteral("192.0.2.55"), QStringLiteral("eth0")));

    const QString first = SubnetScanner::probeIdentityKey(QStringLiteral("192.0.2.55"), 554);
    const QString overlapping = SubnetScanner::probeIdentityKey(QStringLiteral("192.0.2.55"), 554);
    const QString differentPort = SubnetScanner::probeIdentityKey(QStringLiteral("192.0.2.55"), 80);
    const QString differentHost = SubnetScanner::probeIdentityKey(QStringLiteral("192.0.2.56"), 554);
    QCOMPARE(first, overlapping);
    QVERIFY(first != differentPort);
    QVERIFY(first != differentHost);
}

void SubnetScannerTest::cancelsAnActiveSubnetScan()
{
    SubnetScanner scanner;
    QSignalSpy cancelled(&scanner, &SubnetScanner::cancelled);
    QSignalSpy phases(&scanner, &SubnetScanner::phaseChanged);
    QSignalSpy progress(&scanner, &SubnetScanner::progressChanged);
    bool started = false;
    for (const QNetworkInterface &interface : QNetworkInterface::allInterfaces()) {
        const auto flags = interface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
            continue;
        for (const QNetworkAddressEntry &entry : interface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol ||
                !SubnetScanner::isUsableSubnet(entry))
                continue;
            if (scanner.start(interface, entry)) {
                started = true;
                break;
            }
        }
        if (started) break;
    }
    if (!started) QSKIP("No eligible non-loopback IPv4 subnet is available on this runner.");

    QVERIFY(scanner.isRunning());
    QVERIFY(!phases.isEmpty());
    QCOMPARE(phases.first().first().toString(), QStringLiteral("Fast discovery"));
    QVERIFY(!progress.isEmpty());
    scanner.cancel();
    QVERIFY(!scanner.isRunning());
    QCOMPARE(cancelled.count(), 1);
}

QTEST_GUILESS_MAIN(SubnetScannerTest)
#include "subnet_scanner_test.moc"
