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
    // maxHosts selects the per-subnet window (capped at 4096). Larger
    // subnets scan a window around the interface address. maxHosts=0 requests
    // a full scan only when the subnet has at most 4096 usable hosts.
    bool start(const QNetworkInterface &interface, const QNetworkAddressEntry &entry,
               quint32 maxHosts = 4096);
    bool start(const QVector<InterfaceTarget> &targets, quint32 maxHosts = 4096);
    static QString probeIdentityKey(const QString &ipv4Address, quint16 port);
    static bool isUsableSubnet(const QNetworkAddressEntry &entry);
    // Adds a discovered TCP port once; useful when several probes identify one host.
    static bool appendOpenPort(DeviceRecord &device, quint16 port);
    void cancel();
    bool isRunning() const;

signals:
    void candidateFound(const DeviceRecord &device);
    void statusChanged(const QString &message);
    void progressChanged(int completedProbes, int totalProbes, int candidateCount);
    void finished(int candidateCount);
    void cancelled(int candidateCount);

private:
    struct PendingProbe {
        QString ip;
        quint16 port{0};
        QHostAddress sourceAddress;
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
    void completeProbe(QTcpSocket *socket, bool connected);
    void finishIfDone();

    QVector<Probe> active_;
    QVector<PendingProbe> pending_;
    QHash<QString, DeviceRecord> discoveredCandidates_;
    QTimer scheduler_;
    bool running_{false};
    int candidates_{0};
    int completedProbes_{0};
    int totalProbes_{0};
    int noResponseProbes_{0};
    int sourceBindFailures_{0};
    int maxConcurrent_{48};
};
