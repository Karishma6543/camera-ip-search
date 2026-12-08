#include "onvif_probe_builder.h"

#include <QXmlStreamWriter>

QByteArray OnvifProbeBuilder::build(const QString &messageId, ProbeMode mode)
{
    QByteArray payload;
    QXmlStreamWriter xml(&payload);
    xml.setAutoFormatting(false);
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("e:Envelope"));
    xml.writeNamespace(QStringLiteral("http://www.w3.org/2003/05/soap-envelope"), QStringLiteral("e"));
    xml.writeNamespace(QStringLiteral("http://schemas.xmlsoap.org/ws/2004/08/addressing"), QStringLiteral("w"));
    xml.writeNamespace(QStringLiteral("http://schemas.xmlsoap.org/ws/2005/04/discovery"), QStringLiteral("d"));
    xml.writeNamespace(QStringLiteral("http://www.onvif.org/ver10/network/wsdl"), QStringLiteral("dn"));

    xml.writeStartElement(QStringLiteral("e:Header"));
    xml.writeTextElement(QStringLiteral("w:MessageID"), messageId.trimmed());
    xml.writeTextElement(QStringLiteral("w:To"),
                         QStringLiteral("urn:schemas-xmlsoap-org:ws:2005:04:discovery"));
    xml.writeTextElement(QStringLiteral("w:Action"),
                         QStringLiteral("http://schemas.xmlsoap.org/ws/2005/04/discovery/Probe"));
    xml.writeEndElement();

    xml.writeStartElement(QStringLiteral("e:Body"));
    xml.writeStartElement(QStringLiteral("d:Probe"));
    if (mode == ProbeMode::NetworkVideoTransmitter)
        xml.writeTextElement(QStringLiteral("d:Types"), QStringLiteral("dn:NetworkVideoTransmitter"));
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndElement();
    xml.writeEndDocument();
    return payload;
}
