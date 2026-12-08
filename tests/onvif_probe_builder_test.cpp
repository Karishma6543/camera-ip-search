#include "discovery/onvif_probe_builder.h"

#include <QXmlStreamReader>
#include <QtTest>

class OnvifProbeBuilderTest final : public QObject
{
    Q_OBJECT
private slots:
    void buildsTypedProbe();
    void buildsUntypedCompatibilityProbe();
    void preservesUniqueMessageIds();
};

void OnvifProbeBuilderTest::buildsTypedProbe()
{
    const QByteArray payload = OnvifProbeBuilder::build(
        QStringLiteral("urn:uuid:typed-1"),
        OnvifProbeBuilder::ProbeMode::NetworkVideoTransmitter);
    QXmlStreamReader xml(payload);
    bool probeSeen = false;
    bool typeSeen = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QStringLiteral("Probe"))
            probeSeen = true;
        if (xml.isStartElement() && xml.name() == QStringLiteral("Types")) {
            typeSeen = true;
            QCOMPARE(xml.readElementText(), QStringLiteral("dn:NetworkVideoTransmitter"));
        }
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QVERIFY(probeSeen);
    QVERIFY(typeSeen);
}

void OnvifProbeBuilderTest::buildsUntypedCompatibilityProbe()
{
    const QByteArray payload = OnvifProbeBuilder::build(
        QStringLiteral("urn:uuid:broad-1"),
        OnvifProbeBuilder::ProbeMode::AnyDevice);
    QXmlStreamReader xml(payload);
    bool probeSeen = false;
    bool typeSeen = false;
    while (!xml.atEnd()) {
        xml.readNext();
        if (xml.isStartElement() && xml.name() == QStringLiteral("Probe"))
            probeSeen = true;
        if (xml.isStartElement() && xml.name() == QStringLiteral("Types"))
            typeSeen = true;
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QVERIFY(probeSeen);
    QVERIFY(!typeSeen);
}

void OnvifProbeBuilderTest::preservesUniqueMessageIds()
{
    const QByteArray first = OnvifProbeBuilder::build(
        QStringLiteral("urn:uuid:first"), OnvifProbeBuilder::ProbeMode::AnyDevice);
    const QByteArray second = OnvifProbeBuilder::build(
        QStringLiteral("urn:uuid:second"), OnvifProbeBuilder::ProbeMode::AnyDevice);
    QVERIFY(first.contains("urn:uuid:first"));
    QVERIFY(second.contains("urn:uuid:second"));
    QVERIFY(first != second);
}

QTEST_GUILESS_MAIN(OnvifProbeBuilderTest)
#include "onvif_probe_builder_test.moc"
