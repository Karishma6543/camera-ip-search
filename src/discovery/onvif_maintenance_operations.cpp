#include "onvif_maintenance_operations.h"

#include <QHostAddress>
#include <QXmlStreamWriter>
#include <QAbstractSocket>
#include <QSet>
#include <functional>

namespace {
bool validToken(const QString &token)
{
    const QString value = token.trimmed();
    return !value.isEmpty() && value.size() <= 128 &&
           !value.contains(QChar::Null);
}

bool validIpv4(const QString &value)
{
    QHostAddress address;
    if (!address.setAddress(value.trimmed()) ||
        address.protocol() != QAbstractSocket::IPv4Protocol ||
        address.isNull() || address.isLoopback() || address.isMulticast())
        return false;
    const quint32 ipv4 = address.toIPv4Address();
    const quint8 firstOctet = static_cast<quint8>((ipv4 >> 24) & 0xffU);
    const quint8 secondOctet = static_cast<quint8>((ipv4 >> 16) & 0xffU);
    return ipv4 != 0U && ipv4 != 0xffffffffU &&
           firstOctet != 0U && firstOctet < 240U &&
           !(firstOctet == 169U && secondOctet == 254U);
}

QByteArray envelope(const std::function<void(QXmlStreamWriter &)> &writeBody)
{
    QByteArray payload;
    QXmlStreamWriter xml(&payload);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("s:Envelope"));
    xml.writeNamespace(QStringLiteral("http://www.w3.org/2003/05/soap-envelope"), QStringLiteral("s"));
    xml.writeNamespace(QStringLiteral("http://www.onvif.org/ver10/device/wsdl"), QStringLiteral("tds"));
    xml.writeNamespace(QStringLiteral("http://www.onvif.org/ver10/schema"), QStringLiteral("tt"));
    xml.writeStartElement(QStringLiteral("s:Body"));
    writeBody(xml);
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return payload;
}
}

QByteArray OnvifMaintenanceOperations::buildSetDhcpRequest(const QString &interfaceToken,
                                                            bool enabled)
{
    const QString token = interfaceToken.trimmed();
    if (!validToken(token)) return {};
    return envelope([&](QXmlStreamWriter &xml) {
        xml.writeStartElement(QStringLiteral("tds:SetNetworkInterfaces"));
        xml.writeTextElement(QStringLiteral("tds:InterfaceToken"), token);
        xml.writeStartElement(QStringLiteral("tds:NetworkInterface"));
        xml.writeStartElement(QStringLiteral("tt:IPv4"));
        xml.writeTextElement(QStringLiteral("tt:Enabled"), QStringLiteral("true"));
        // ONVIF SetNetworkInterfaces uses IPv4NetworkInterfaceSetConfiguration:
        // DHCP is a direct child of IPv4 (the Config wrapper is response-only).
        xml.writeTextElement(QStringLiteral("tt:DHCP"), enabled ? QStringLiteral("true") : QStringLiteral("false"));
        xml.writeEndElement();
        xml.writeEndElement();
    });
}

QByteArray OnvifMaintenanceOperations::buildSetDnsRequest(bool fromDhcp,
                                                           const QStringList &ipv4Servers)
{
    if (fromDhcp) {
        if (!ipv4Servers.isEmpty()) return {};
    } else {
        if (ipv4Servers.isEmpty() || ipv4Servers.size() > 2) return {};
        QSet<QString> uniqueServers;
        for (const QString &server : ipv4Servers) {
            if (!validIpv4(server)) return {};
            const QString normalized = QHostAddress(server.trimmed()).toString();
            if (uniqueServers.contains(normalized)) return {};
            uniqueServers.insert(normalized);
        }
    }
    return envelope([&](QXmlStreamWriter &xml) {
        xml.writeStartElement(QStringLiteral("tds:SetDNS"));
        xml.writeTextElement(QStringLiteral("tds:FromDHCP"),
                             fromDhcp ? QStringLiteral("true") : QStringLiteral("false"));
        for (const QString &server : ipv4Servers) {
            xml.writeStartElement(QStringLiteral("tds:DNSManual"));
            xml.writeTextElement(QStringLiteral("tt:Type"), QStringLiteral("IPv4"));
            xml.writeTextElement(QStringLiteral("tt:IPv4Address"), server.trimmed());
            xml.writeEndElement();
        }
        xml.writeEndElement();
    });
}

QByteArray OnvifMaintenanceOperations::buildSystemRebootRequest()
{
    return envelope([](QXmlStreamWriter &xml) {
        xml.writeEmptyElement(QStringLiteral("tds:SystemReboot"));
    });
}
