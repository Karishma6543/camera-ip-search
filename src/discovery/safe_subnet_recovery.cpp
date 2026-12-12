#include "safe_subnet_recovery.h"
#include <QHostAddress>
#include <QAbstractSocket>
namespace {
bool parseV4(const QString &text, quint32 *value) { QHostAddress a; if (!a.setAddress(text.trimmed()) || a.protocol()!=QAbstractSocket::IPv4Protocol) return false; if(value)*value=a.toIPv4Address(); return true; }
bool validPrefix(int p) { return p>=1 && p<=30; }
quint32 maskFor(int p) { return 0xffffffffU << (32-p); }
}
SafeSubnetRecovery::Plan SafeSubnetRecovery::buildPlan(const QString &cameraAddress,int prefix,const HostNetworkSnapshot &host,const QSet<QString>& reservedAddresses) {
 Plan p; p.cameraAddress=cameraAddress.trimmed(); p.cameraPrefixLength=prefix; p.originalHost=host;
 quint32 camera=0, local=0;
 if(!parseV4(cameraAddress,&camera)||!validPrefix(prefix)||!parseV4(host.address,&local)||!validPrefix(host.prefixLength)) {
  p.state=State::InvalidInput; p.diagnostic=QStringLiteral("Provide valid IPv4 camera and current-host addresses with prefixes from /1 through /30. No network settings were changed."); return p;
 }
 const quint32 mask=maskFor(prefix), network=camera&mask, broadcast=network|~mask;
 if(camera==network||camera==broadcast) { p.state=State::InvalidInput; p.diagnostic=QStringLiteral("Camera address is the network or broadcast address for the supplied prefix."); return p; }
 if((local&mask)==network) { p.state=State::AlreadyOnCameraSubnet; p.diagnostic=QStringLiteral("The host is already configured in the camera subnet. Try discovery before changing settings."); return p; }
 QSet<quint32> reserved{camera,local};
 for(const QString &s:reservedAddresses) { quint32 v=0; if(!parseV4(s,&v)){p.state=State::InvalidInput;p.diagnostic=QStringLiteral("Reserved-address input contains an invalid IPv4 address.");return p;} reserved.insert(v); }
 quint32 candidate=network+1U; const quint32 last=broadcast-1U; int examined=0;
 while(candidate<=last&&examined<4096&&reserved.contains(candidate)){++candidate;++examined;}
 if(candidate>last||examined>=4096){p.state=State::NoSafeHostAddress;p.diagnostic=QStringLiteral("No unreserved temporary host address was found in the bounded candidate range. Do not guess.");return p;}
 p.state=State::ReadyForManualChange; p.temporaryHostAddress=QHostAddress(candidate).toString(); p.temporaryHostPrefixLength=prefix;
 p.diagnostic=QStringLiteral("Dry-run only. Confirm the camera subnet and candidate address are unused before making any manual host-network change.");
 p.manualSteps={
  QStringLiteral("Record the current host address, prefix, gateway and DHCP/static mode shown in this plan."),
  QStringLiteral("Disconnect other networks if routing could send camera traffic through the wrong adapter."),
  QStringLiteral("Manually set only the selected adapter to %1/%2; do not configure a gateway or DNS unless required.").arg(p.temporaryHostAddress).arg(prefix),
  QStringLiteral("Connect to the camera network, rediscover and verify MAC/serial identity before any write."),
  QStringLiteral("Never assign the camera address to the host; this is a temporary host address only.")};
 const QString mode = host.configurationMode.trimmed().toLower();
 QString restorationModeStep;
 if (mode == QStringLiteral("dhcp")) {
  restorationModeStep = QStringLiteral("Re-enable DHCP and renew the lease.");
 } else if (mode == QStringLiteral("static")) {
  restorationModeStep = QStringLiteral("Restore the recorded static address, prefix, gateway and DNS.");
 } else {
  restorationModeStep = QStringLiteral("The original configuration mode is unknown; do not assume DHCP or static. Check the adapter's original settings and restore the exact recorded mode and values manually.");
 }
 p.restorationSteps={
  QStringLiteral("Restore the exact original host configuration recorded above."),
  restorationModeStep,
  QStringLiteral("Verify the original gateway, routes and connectivity before closing recovery.")};
 return p;
}
