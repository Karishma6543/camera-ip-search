#pragma once

#include "core/device_record.h"

#include <QObject>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QNetworkAddressEntry>
#include <QPointer>
#include <QHash>
#include <QTimer>
#include <QTcpSocket>
#include <QProcess>
#include <QVector>

class SubnetScanner final : public QObject
{
    Q_OBJECT
public:
    explicit SubnetScanner(QObject *parent = nullptr);
    struct InterfaceTarget {
        QNetworkInterface interface;
        QNetworkAddressEntry address;
    };
    // maxHosts selects the per-subnet window (capped at 1024). Larger
    // subnets scan a window around the interface address. maxHosts=0 requests
    // a full scan only when the subnet has at most 1024 usable hosts.
    // includeDeepScan=false is used by the primary Discover action; the
    // explicit Scan subnet action enables the broader service-port phase.
    bool start(const QNetworkInterface &interface, const QNetworkAddressEntry &entry,
               quint32 maxHosts = 1024, bool includeDeepScan = true);
    bool start(const QVector<InterfaceTarget> &targets, quint32 maxHosts = 1024,
               bool includeDeepScan = true);
    static QString probeIdentityKey(const QString &ipv4Address, quint16 port);
    static QString hostIdentityKey(const QString &ipv4Address, const QString &interfaceName);
    static bool isUsableSubnet(const QNetworkAddressEntry &entry);
    // Adds a discovered TCP port once; useful when several probes identify one host.
    static bool appendOpenPort(DeviceRecord &device, quint16 port);
    void cancel();
    bool isRunning() const;

signals:
    void candidateFound(const DeviceRecord &device);
    void statusChanged(const QString &message);
    void progressChanged(int completedProbes, int totalProbes, int candidateCount);
    void phaseChanged(const QString &phase);
    void finished(int candidateCount);
    void cancelled(int candidateCount);

private:
    struct PendingProbe {
        QString ip;
        quint16 port{0};
        QHostAddress sourceAddress;
        QString interfaceName;
    };
    struct PendingIcmpProbe {
        QString ip;
        QHostAddress sourceAddress;
        QString interfaceName;
    };
    struct IcmpProbe {
        QPointer<QProcess> process;
        QString ip;
        QString interfaceName;
    };
    struct Probe {
        QPointer<QTcpSocket> socket;
        QPointer<QTimer> timeout;
        QString ip;
        quint16 port{0};
        QString interfaceName;
    };
    void schedule();
    void launchProbe(const PendingProbe &task);
    void launchIcmpProbe(const PendingIcmpProbe &task);
    void completeIcmpProbe(QProcess *process, bool responded);
    void completeProbe(QTcpSocket *socket, bool connected);
    void finishIfDone();

    QVector<Probe> active_;
    QVector<IcmpProbe> activeIcmp_;
    QVector<PendingIcmpProbe> pendingIcmp_;
    QVector<PendingProbe> pending_;
    QVector<PendingProbe> pendingDeep_;
    QHash<QString, DeviceRecord> discoveredCandidates_;
    QTimer scheduler_;
    bool running_{false};
    bool preferIcmp_{true};
    int candidates_{0};
    int completedProbes_{0};
    int totalProbes_{0};
    int noResponseProbes_{0};
    int sourceBindFailures_{0};
    int maxConcurrent_{96};
};
