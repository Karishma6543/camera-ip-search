#include "core/initialization_engine.h"

// Qt 6.11 moc emits references to QtMocHelpers in generated test metadata.
// Keep this conditional so the project remains compatible with its Qt 6.5 minimum.
#if __has_include(<QtCore/qtmochelpers.h>)
#include <QtCore/qtmochelpers.h>
#endif

#include <QtTest>
class InitializationEngineTest final : public QObject {
    Q_OBJECT
private slots:
    void unknownDeviceRemainsDiscoverableButUnsupported();
    void onvifDeviceIsNeverClaimedActivated();
    void activationRequiresStableIdentityAndAuthorizedAdapter();
    void knownVendorsAreNotMisrepresentedAsActivatedWithoutVendorAdapters();
    void invalidMacDoesNotAuthorizeInitialization();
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

void InitializationEngineTest::activationRequiresStableIdentityAndAuthorizedAdapter() {
    AdapterRegistry registry;
    InitializationAdapterRegistry activationRegistry;
    InitializationEngine engine(registry, activationRegistry);
    DeviceRecord device;
    device.ipAddress = QStringLiteral("192.0.2.22");
    QByteArray secret("temporary-secret");
    InitializationCredentials credentials;
    credentials.username = QStringLiteral("operator");
    credentials.secret = QByteArrayView(secret);
    InitializationContext context;
    // A default QDeadlineTimer is already expired; give this test an active deadline
    // so it exercises adapter selection rather than the timeout guard.
    context.deadline = QDeadlineTimer(QDeadlineTimer::Forever);
    const auto withoutIdentity = engine.initialize(device, credentials, context);
    QCOMPARE(withoutIdentity.outcome, ActivationOutcome::Rejected);
    device.macAddress = QStringLiteral("00:11:22:33:44:55");
    const auto withoutAdapter = engine.initialize(device, credentials, context);
    QCOMPARE(withoutAdapter.outcome, ActivationOutcome::Unsupported);
}


void InitializationEngineTest::invalidMacDoesNotAuthorizeInitialization()
{
    AdapterRegistry registry;
    InitializationAdapterRegistry activationRegistry;
    InitializationEngine engine(registry, activationRegistry);
    DeviceRecord device;
    device.ipAddress = QStringLiteral("192.0.2.23");
    device.manufacturer = QStringLiteral("ExampleCam");
    device.model = QStringLiteral("XC-1");
    device.macAddress = QStringLiteral("00:00:00:00:00:00");
    device.deviceServiceUrl = QStringLiteral("http://192.0.2.23/onvif/device_service");
    device.discoverySources << QStringLiteral("ONVIF WS-Discovery");
    const auto assessment = engine.assess(device);
    QVERIFY(!assessment.stableIdentityAvailable);
    InitializationCredentials credentials;
    InitializationContext context;
    context.deadline = QDeadlineTimer(QDeadlineTimer::Forever);
    QCOMPARE(engine.initialize(device, credentials, context).outcome,
             ActivationOutcome::Rejected);
}

void InitializationEngineTest::knownVendorsAreNotMisrepresentedAsActivatedWithoutVendorAdapters() {
    const QStringList vendors{QStringLiteral("CP PLUS"), QStringLiteral("Prama"), QStringLiteral("Hikvision")};
    for (const QString &vendor : vendors) {
        AdapterRegistry registry;
        InitializationAdapterRegistry activationRegistry;
        InitializationEngine engine(registry, activationRegistry);
        DeviceRecord device;
        device.ipAddress = QStringLiteral("192.0.2.30");
        device.manufacturer = vendor;
        device.model = QStringLiteral("Test model");
        device.macAddress = QStringLiteral("00:11:22:33:44:55");
        device.deviceServiceUrl = QStringLiteral("http://192.0.2.30/onvif/device_service");
        device.discoverySources << QStringLiteral("ONVIF WS-Discovery");
        const auto assessment = engine.assess(device);
        QCOMPARE(assessment.vendor, vendor);
        QVERIFY(!assessment.activationVerified);
        QVERIFY(assessment.activationAdapterId.isEmpty());
        QVERIFY(assessment.unavailableOperations.contains(QStringLiteral("First-time activation")));
        QVERIFY(assessment.unavailableOperations.contains(QStringLiteral("Initial password creation")));
        InitializationCredentials credentials;
        InitializationContext context;
        context.deadline = QDeadlineTimer(QDeadlineTimer::Forever);
        const auto result = engine.initialize(device, credentials, context);
        QCOMPARE(result.outcome, ActivationOutcome::Unsupported);
        QVERIFY(!result.isVerifiedSuccess());
    }
}

QTEST_APPLESS_MAIN(InitializationEngineTest)
#include "initialization_engine_test.moc"
