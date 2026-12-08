#include "adapter_registry.h"

#include "adapters/onvif_adapter.h"

#include <limits>
#include <utility>

AdapterRegistry::AdapterRegistry()
{
    registerAdapter(std::make_unique<OnvifAdapter>());
}

bool AdapterRegistry::registerAdapter(std::unique_ptr<DeviceAdapter> adapter)
{
    if (!adapter)
        return false;

    const QString adapterId = adapter->id().trimmed();
    if (adapterId.isEmpty())
        return false;

    for (const auto &registered : adapters_) {
        if (registered->id().trimmed().compare(adapterId, Qt::CaseInsensitive) == 0)
            return false;
    }

    adapters_.push_back(std::move(adapter));
    return true;
}

const DeviceAdapter *AdapterRegistry::adapterFor(const DeviceRecord &device) const
{
    const DeviceAdapter *best = nullptr;
    int bestPriority = std::numeric_limits<int>::min();
    bool ambiguous = false;
    for (const auto &adapter : adapters_) {
        if (!adapter->canHandle(device))
            continue;
        const int priority = adapter->matchPriority(device);
        if (!best || priority > bestPriority) {
            best = adapter.get();
            bestPriority = priority;
            ambiguous = false;
        } else if (priority == bestPriority) {
            ambiguous = true;
        }
    }
    return ambiguous ? nullptr : best;
}

QStringList AdapterRegistry::supportedReadOperations(const DeviceRecord &device) const
{
    const DeviceAdapter *adapter = adapterFor(device);
    return adapter ? adapter->verifiedReadOperations() : QStringList{};
}

QStringList AdapterRegistry::implementedWriteOperations(const DeviceRecord &device) const
{
    const DeviceAdapter *adapter = adapterFor(device);
    return adapter ? adapter->implementedWriteOperations() : QStringList{};
}
