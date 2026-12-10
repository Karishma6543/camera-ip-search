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
    // ONVIF does not define universal first-time activation or password creation.
    result.unavailableOperations << QStringLiteral("First-time activation")
        << QStringLiteral("Initial password creation")
        << QStringLiteral("Vendor-specific firmware operations");
    if (result.verifiedReadOperations.isEmpty()) {
        result.status = InitializationStatus::Unsupported;
        result.diagnostics << QStringLiteral("The adapter matched, but no verified read operations are registered.");
    } else {
        result.status = InitializationStatus::PartiallySupported;
        result.diagnostics << QStringLiteral("Protocol operations are available, but activation is not verified. Discovery or a SOAP acknowledgement alone never marks a camera initialized.");
    }
    return result;
}
