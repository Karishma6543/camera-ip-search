#include "app/ip_assignment_preflight.h"

#include <QtTest>
#include <stdexcept>

class IpAssignmentPreflightTest final : public QObject
{
    Q_OBJECT
private slots:
    void allowsOnlyVerifiedClearAddresses();
    void blocksInventoryConflicts();
    void blocksLocalInfrastructureAddresses();
    void blocksLiveConflicts();
    void blocksUnknownProbeResults();
    void blocksMissingProbe();
    void blocksProbeExceptions();
    void rejectsDuplicateTargets();
    void rejectsNonCanonicalAndReservedTargets();
    void rejectsNonCanonicalReservedAddressRepresentations();
};

void IpAssignmentPreflightTest::allowsOnlyVerifiedClearAddresses()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), QStringLiteral("192.168.1.10"), QStringLiteral("192.168.1.20")},
        {QStringLiteral("cam-b"), QStringLiteral("192.168.1.11"), QStringLiteral("192.168.1.21")}
    };
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {}, [](const QString &) {
            return IpAddressProbeResult{IpAddressProbeState::Clear, QStringLiteral("ARP probe: no response")};
        });
    QCOMPARE(results.size(), 2);
    for (const auto &result : results)
        QCOMPARE(result.state, IpAssignmentPreflightState::Ready);
}

void IpAssignmentPreflightTest::blocksInventoryConflicts()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    bool probeCalled = false;
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {QStringLiteral("192.168.1.20")}, {}, [&probeCalled](const QString &) {
            probeCalled = true;
            return IpAddressProbeResult{IpAddressProbeState::Clear, {}};
        });
    QCOMPARE(results.first().state, IpAssignmentPreflightState::AddressConflict);
    QVERIFY(!probeCalled);
}

void IpAssignmentPreflightTest::blocksLocalInfrastructureAddresses()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.1")}
    };
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {QStringLiteral("192.168.1.1")}, {});
    QCOMPARE(results.first().state, IpAssignmentPreflightState::AddressConflict);
}

void IpAssignmentPreflightTest::blocksLiveConflicts()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {}, [](const QString &) {
            return IpAddressProbeResult{IpAddressProbeState::Conflict, QStringLiteral("ARP reply received")};
        });
    QCOMPARE(results.first().state, IpAssignmentPreflightState::AddressConflict);
    QCOMPARE(results.first().message, QStringLiteral("ARP reply received"));
}

void IpAssignmentPreflightTest::blocksUnknownProbeResults()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {}, [](const QString &) {
            return IpAddressProbeResult{IpAddressProbeState::Unknown, QStringLiteral("Probe timed out ambiguously")};
        });
    QCOMPARE(results.first().state, IpAssignmentPreflightState::ProbeUnavailable);
}

void IpAssignmentPreflightTest::blocksMissingProbe()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    const auto results = IpAssignmentPreflight::evaluate(plan, {}, {}, {});
    QCOMPARE(results.first().state, IpAssignmentPreflightState::ProbeUnavailable);
}

void IpAssignmentPreflightTest::blocksProbeExceptions()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {}, [](const QString &) -> IpAddressProbeResult {
            throw std::runtime_error("native probe failed");
        });
    QCOMPARE(results.size(), 1);
    QCOMPARE(results.first().state, IpAssignmentPreflightState::ProbeUnavailable);
    QVERIFY(results.first().message.contains(QStringLiteral("assignment is blocked")));
}

void IpAssignmentPreflightTest::rejectsDuplicateTargets()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")},
        {QStringLiteral("cam-b"), {}, QStringLiteral("192.168.1.20")}
    };
    bool probeCalled = false;
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {}, {}, [&probeCalled](const QString &) {
            probeCalled = true;
            return IpAddressProbeResult{IpAddressProbeState::Clear, {}};
        });
    QCOMPARE(results.size(), 2);
    QVERIFY(!probeCalled);
    for (const auto &result : results)
        QCOMPARE(result.state, IpAssignmentPreflightState::InvalidPlan);
}

void IpAssignmentPreflightTest::rejectsNonCanonicalAndReservedTargets()
{
    bool probeCalled = false;
    for (const QString &address : {
             QStringLiteral("192.168.001.20"),
             QStringLiteral("169.254.1.20"),
             QStringLiteral("224.0.0.10"),
             QStringLiteral("127.0.0.1")}) {
        const QList<IpAssignmentTarget> plan{
            {QStringLiteral("cam-a"), {}, address}
        };
        const auto results = IpAssignmentPreflight::evaluate(
            plan, {}, {}, [&probeCalled](const QString &) {
                probeCalled = true;
                return IpAddressProbeResult{IpAddressProbeState::Clear, {}};
            });
        QCOMPARE(results.first().state, IpAssignmentPreflightState::InvalidPlan);
    }
    QVERIFY(!probeCalled);
}

void IpAssignmentPreflightTest::rejectsNonCanonicalReservedAddressRepresentations()
{
    const QList<IpAssignmentTarget> plan{
        {QStringLiteral("cam-a"), {}, QStringLiteral("192.168.1.20")}
    };
    bool probeCalled = false;
    const auto results = IpAssignmentPreflight::evaluate(
        plan, {QStringLiteral("192.168.001.020")}, {},
        [&probeCalled](const QString &) {
            probeCalled = true;
            return IpAddressProbeResult{IpAddressProbeState::Clear, {}};
        });
    QCOMPARE(results.first().state, IpAssignmentPreflightState::InvalidPlan);
    QVERIFY(!probeCalled);
}

QTEST_MAIN(IpAssignmentPreflightTest)
#include "ip_assignment_preflight_test.moc"
