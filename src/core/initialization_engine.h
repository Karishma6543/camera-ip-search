#pragma once
#include "adapters/adapter_registry.h"
#include "adapters/initialization_adapter_registry.h"
#include "core/device_record.h"
#include <QStringList>

enum class InitializationStatus { Unsupported, PartiallySupported, ReadyForConfiguration, Initialized, Failed };
struct InitializationAssessment {
    InitializationStatus status{InitializationStatus::Unsupported};
    QString vendor, adapterId, activationAdapterId, activationProbeStatus, model, firmwareVersion;
    QStringList verifiedReadOperations, implementedWriteOperations, unavailableOperations, diagnostics;
    bool stableIdentityAvailable{false};
    bool activationVerified{false};
};
// Non-mutating readiness assessment. Writes remain explicit user actions and
// must perform identity preflight plus independent device-side read-back.
class InitializationEngine final {
public:
    InitializationEngine(const AdapterRegistry &registry, const InitializationAdapterRegistry &activationRegistry);
    InitializationAssessment assess(const DeviceRecord &device) const;
    ActivationResult initialize(const DeviceRecord &device,
                                 const InitializationCredentials &credentials,
                                 const InitializationContext &context) const;
private:
    const AdapterRegistry &registry_;
    const InitializationAdapterRegistry &activationRegistry_;
};
