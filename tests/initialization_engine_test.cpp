#include "core/initialization_engine.h"
#include <QtTest>
class InitializationEngineTest final : public QObject {
    Q_OBJECT
private slots:
    void unknownDeviceRemainsDiscoverableButUnsupported();
    void onvifDeviceIsNeverClaimedActivated();
};
void InitializationEngineTest::unknownDeviceRemainsDiscoverableButUnsupported() {
    AdapterRegistry registry; InitializationAdapterRegistry activationRegistry; InitializationEngine engine(registry, activationRegistry); DeviceRecord device;
    device.ipAddress = QStringLiteral("192.0.2.20");
    const auto result = engine.assess(device);
    QCOMPARE(result.status, InitializationStatus::Unsupported);
    QCOMPARE(result.vendor, QStringLiteral("Unknown"));
    QVERIFY(!result.activationVerified);
    QVERIFY(!result.diagnostics.isEmpty());
}
void InitializationEngineTest::onvifDeviceIsNeverClaimedActivated() {
    AdapterRegistry registry; InitializationAdapterRegistry activationRegistry; InitializationEngine engine(registry, activationRegistry); DeviceRecord device;
    device.ipAddress = QStringLiteral("192.0.2.21");
    device.manufacturer = QStringLiteral("ExampleCam"); device.model = QStringLiteral("XC-1");
    device.serialNumber = QStringLiteral("SERIAL-1"); device.macAddress = QStringLiteral("00:11:22:33:44:55");
    device.deviceServiceUrl = QStringLiteral("http://192.0.2.21/onvif/device_service");
    device.discoverySources << QStringLiteral("ONVIF WS-Discovery");
    const auto result = engine.assess(device);
    QCOMPARE(result.status, InitializationStatus::PartiallySupported);
    QCOMPARE(result.adapterId, QStringLiteral("onvif"));
    QVERIFY(result.stableIdentityAvailable);
    QVERIFY(!result.activationVerified);
    QVERIFY(result.unavailableOperations.contains(QStringLiteral("First-time activation")));
}
QTEST_APPLESS_MAIN(InitializationEngineTest)
#include "initialization_engine_test.moc"
