#pragma once
#include "adapters/adapter_registry.h"
#include "core/device_record.h"
#include <QStringList>

enum class InitializationStatus { Unsupported, PartiallySupported, ReadyForConfiguration, Initialized, Failed };
struct InitializationAssessment {
    InitializationStatus status{InitializationStatus::Unsupported};
    QString vendor, adapterId, model, firmwareVersion;
    QStringList verifiedReadOperations, implementedWriteOperations, unavailableOperations, diagnostics;
    bool stableIdentityAvailable{false};
    bool activationVerified{false};
};
// Non-mutating readiness assessment. Writes remain explicit user actions and
// must perform identity preflight plus independent device-side read-back.
class InitializationEngine final {
public:
    explicit InitializationEngine(const AdapterRegistry &registry);
    InitializationAssessment assess(const DeviceRecord &device) const;
private:
    const AdapterRegistry &registry_;
};
