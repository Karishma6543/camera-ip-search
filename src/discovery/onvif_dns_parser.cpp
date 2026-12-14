#include "onvif_dns_parser.h"
#include <QHostAddress>
#include <QXmlStreamReader>
namespace {
void setError(QString *error, const QString &message) { if (error) *error = message; }
}
bool OnvifDnsParser::parseIpv4DnsAddress(const QByteArray &payload, QString *address, QString *error, bool *fromDhcp)
{
    if (!address) { setError(error, QStringLiteral("Output DNS address is required.")); return false; }
    address->clear();
    if (payload.isEmpty() || payload.size() > 1024 * 1024) {
        setError(error, QStringLiteral("Empty or oversized ONVIF DNS response.")); return false;
    }
    QXmlStreamReader xml(payload);
    QString manual, dhcp;
    bool responseSeen = false;
    bool modeSeen = false;
    bool dhcpMode = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        const QString name = xml.name().toString();
        if (name == QStringLiteral("Fault")) {
            setError(error, QStringLiteral("Camera returned a SOAP fault.")); return false;
        }
        if (name == QStringLiteral("GetDNSResponse")) responseSeen = true;
        else if (name == QStringLiteral("FromDHCP")) {
            const QString value = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed().toLower();
            if (value == QStringLiteral("true") || value == QStringLiteral("1")) {
                modeSeen = true; dhcpMode = true;
            } else if (value == QStringLiteral("false") || value == QStringLiteral("0")) {
                modeSeen = true; dhcpMode = false;
            }
        }
        else if (name == QStringLiteral("DNSManual") || name == QStringLiteral("DNSFromDHCP")) {
            const bool isManual = name == QStringLiteral("DNSManual");
            while (xml.readNextStartElement()) {
                if (xml.name() == QStringLiteral("IPv4Address")) {
                    const QString value = xml.readElementText(QXmlStreamReader::SkipChildElements).trimmed();
                    QHostAddress parsed;
                    if (parsed.setAddress(value) && parsed.protocol() == QAbstractSocket::IPv4Protocol) {
                        if (isManual) manual = value;
                        else if (dhcp.isEmpty()) dhcp = value;
                    }
                } else {
                    xml.skipCurrentElement();
                }
            }
        }
    }
    if (xml.hasError() || !responseSeen) {
        setError(error, QStringLiteral("Malformed or unexpected GetDNS response.")); return false;
    }
    // The mode flag identifies which list is active. An inactive manual
    // entry must never override a DHCP-provided DNS address (or vice versa).
    // If an older camera omits the mode, retain the best-effort legacy fallback.
    *address = modeSeen ? (dhcpMode ? dhcp : manual)
                        : (!manual.isEmpty() ? manual : dhcp);
    if (fromDhcp) {
        if (!modeSeen) {
            setError(error, QStringLiteral("GetDNS response did not include a valid FromDHCP mode."));
            return false;
        }
        *fromDhcp = dhcpMode;
    }
    return true;
}
