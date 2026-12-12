#pragma once
#include <QString>
#include <QStringList>
#include <QSet>
namespace SafeSubnetRecovery {
enum class State { InvalidInput, AlreadyOnCameraSubnet, ReadyForManualChange, NoSafeHostAddress };
struct HostNetworkSnapshot { QString address; int prefixLength{-1}; QString gateway; QString configurationMode{QStringLiteral("unknown")}; };
struct Plan {
 State state{State::InvalidInput}; QString cameraAddress; int cameraPrefixLength{-1};
 QString temporaryHostAddress; int temporaryHostPrefixLength{-1}; HostNetworkSnapshot originalHost;
 QString diagnostic; QStringList manualSteps; QStringList restorationSteps;
 bool changesHostNetwork{false};
};
Plan buildPlan(const QString &cameraAddress, int cameraPrefixLength,
 const HostNetworkSnapshot &originalHost, const QSet<QString> &reservedAddresses = {});
}
