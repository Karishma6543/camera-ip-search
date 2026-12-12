#include "discovery/safe_subnet_recovery.h"
#include <QtTest>
class SafeSubnetRecoveryTest final:public QObject { Q_OBJECT
private slots:
 void plansDryRun(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,QStringLiteral("192.168.1.1"),QStringLiteral("dhcp")};auto p=SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.50"),24,h);QCOMPARE(p.state,SafeSubnetRecovery::State::ReadyForManualChange);QCOMPARE(p.temporaryHostAddress,QStringLiteral("10.0.0.1"));QVERIFY(!p.changesHostNetwork);QVERIFY(!p.restorationSteps.isEmpty());}
 void skipsReserved(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,{},QStringLiteral("static")};auto p=SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.1"),24,h,{QStringLiteral("10.0.0.2")});QCOMPARE(p.temporaryHostAddress,QStringLiteral("10.0.0.3"));}
 void alreadyOnSubnet(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("10.0.0.20"),24,{},QStringLiteral("static")};QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.50"),24,h).state,SafeSubnetRecovery::State::AlreadyOnCameraSubnet);}
 void unknownModeDoesNotAssumeStatic(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,{},QStringLiteral("unknown")};auto p=SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.50"),24,h);QVERIFY(p.restorationSteps.join(QStringLiteral(" ")).contains(QStringLiteral("mode is unknown")));}
 void rejectsInvalid(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,{},QStringLiteral("unknown")};QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.0"),24,h).state,SafeSubnetRecovery::State::InvalidInput);QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("bad"),24,h).state,SafeSubnetRecovery::State::InvalidInput);}
}; QTEST_MAIN(SafeSubnetRecoveryTest)
#include "safe_subnet_recovery_test.moc"
#include "discovery/safe_subnet_recovery.h"
#include <QtTest>
class SafeSubnetRecoveryTest final:public QObject { Q_OBJECT
private slots:
 void plansDryRun(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,QStringLiteral("192.168.1.1"),QStringLiteral("dhcp")};auto p=SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.50"),24,h);QCOMPARE(p.state,SafeSubnetRecovery::State::ReadyForManualChange);QCOMPARE(p.temporaryHostAddress,QStringLiteral("10.0.0.1"));QVERIFY(!p.changesHostNetwork);QVERIFY(!p.restorationSteps.isEmpty());}
 void skipsReserved(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,{},QStringLiteral("static")};auto p=SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.1"),24,h,{QStringLiteral("10.0.0.2")});QCOMPARE(p.temporaryHostAddress,QStringLiteral("10.0.0.3"));}
 void alreadyOnSubnet(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("10.0.0.20"),24,{},QStringLiteral("static")};QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.50"),24,h).state,SafeSubnetRecovery::State::AlreadyOnCameraSubnet);}
 void rejectsInvalid(){SafeSubnetRecovery::HostNetworkSnapshot h{QStringLiteral("192.168.1.20"),24,{},QStringLiteral("unknown")};QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("10.0.0.0"),24,h).state,SafeSubnetRecovery::State::InvalidInput);QCOMPARE(SafeSubnetRecovery::buildPlan(QStringLiteral("bad"),24,h).state,SafeSubnetRecovery::State::InvalidInput);}
}; QTEST_MAIN(SafeSubnetRecoveryTest)
#include "safe_subnet_recovery_test.moc"
