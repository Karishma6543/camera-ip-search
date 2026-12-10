#include "initialization_engine.h"

namespace {
bool known(const QString &value) {
    const QString v = value.trimmed().toLower();
    return !v.isEmpty() && v != QStringLiteral("unknown") &&
           v != QStringLiteral("n/a") && v != QStringLiteral("unverified");
}
QString detectedVendor(const DeviceRecord &device) {
    const QString identity = (device.manufacturer + QLatin1Char(' ') + device.model).toLower();
    if (identity.contains(QStringLiteral("cp plus")) || identity.contains(QStringLiteral("cp-plus"))) return QStringLiteral("CP PLUS");
    if (identity.contains(QStringLiteral("prama"))) return QStringLiteral("Prama");
    if (identity.contains(QStringLiteral("hikvision"))) return QStringLiteral("Hikvision");
    if (identity.contains(QStringLiteral("dahua"))) return QStringLiteral("Dahua");
    return known(device.manufacturer) ? device.manufacturer : QStringLiteral("Unknown");
}
}
InitializationEngine::InitializationEngine(const AdapterRegistry &registry,
                                           const InitializationAdapterRegistry &activationRegistry)
    : registry_(registry), activationRegistry_(activationRegistry) {}
InitializationAssessment InitializationEngine::assess(const DeviceRecord &device) const {
    InitializationAssessment result;
    result.vendor = detectedVendor(device);
    result.model = device.model;
    result.firmwareVersion = device.firmwareVersion;
    result.stableIdentityAvailable = known(device.macAddress) ||
        (known(device.serialNumber) && known(device.manufacturer));
    const DeviceAdapter *adapter = registry_.adapterFor(device);
    if (!adapter) {
        result.status = InitializationStatus::Unsupported;
        result.unavailableOperations = {QStringLiteral("ONVIF device information"),
            QStringLiteral("ONVIF network configuration"), QStringLiteral("Vendor-specific activation")};
        result.diagnostics << QStringLiteral("No unambiguous protocol adapter matched. Keep the device discoverable; do not infer support from its IP address or open ports.");
        return result;
    }
    result.adapterId = adapter->id();
    result.verifiedReadOperations = adapter->verifiedReadOperations();
    result.implementedWriteOperations = adapter->implementedWriteOperations();
    if (!result.stableIdentityAvailable)
        result.diagnostics << QStringLiteral("Stable identity is incomplete. Sensitive network writes must remain blocked until a MAC address or manufacturer/serial pair is confirmed.");
    const CameraInitializationAdapter *activationAdapter = activationRegistry_.adapterFor(device);
    if (activationAdapter) {
        result.activationAdapterId = activationAdapter->id();
        const InitializationContext context;
        const ActivationProbeResult probe = activationAdapter->probeActivation(device, context);
        result.activationProbeStatus = QString::number(static_cast<int>(probe.status));
        if (!probe.isAuthoritative()) {
            result.diagnostics << QStringLiteral("The vendor activation adapter did not return authoritative activation evidence.");
        } else if (probe.status == ActivationStatus::AlreadyInitialized) {
            result.activationVerified = true;
        } else if (probe.status == ActivationStatus::ActivationRequired) {
            result.diagnostics << QStringLiteral("The vendor adapter authoritatively reports that first-time activation is required.");
        } else if (probe.status == ActivationStatus::AuthenticationRequired) {
            result.diagnostics << QStringLiteral("The device requires credentials before activation status can be established.");
        }
    } else {
        result.unavailableOperations << QStringLiteral("First-time activation")
            << QStringLiteral("Initial password creation");
        result.diagnostics << QStringLiteral("No authorized vendor activation adapter matched this device.");
    }
    result.unavailableOperations << QStringLiteral("Vendor-specific firmware operations");
    if (result.verifiedReadOperations.isEmpty()) {
        result.status = InitializationStatus::Unsupported;
        result.diagnostics << QStringLiteral("The adapter matched, but no verified read operations are registered.");
    } else {
        result.status = InitializationStatus::PartiallySupported;
        result.diagnostics << QStringLiteral("Protocol operations are available, but activation is not verified. Discovery or a SOAP acknowledgement alone never marks a camera initialized.");
    }
    return result;
}
