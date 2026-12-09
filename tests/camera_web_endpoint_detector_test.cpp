#include "discovery/camera_web_endpoint_detector.h"

#include <QtTest>

class CameraWebEndpointDetectorTest final : public QObject
{
    Q_OBJECT
private slots:
    void prefersHttpsAndAcceptsAuthenticationChallenges();
    void probesObservedNonStandardPorts();
    void detectsHttpsOnObservedCustomPort();
    void rejectsUnsafeHostAddresses();
    void returnsNoEndpointWhenNoHttpServiceResponds();
};

void CameraWebEndpointDetectorTest::prefersHttpsAndAcceptsAuthenticationChallenges()
{
    CameraWebEndpointDetector detector([](const QUrl &url) {
        if (url.scheme() == QStringLiteral("https")) return 401;
        return 200;
    });
    const auto result = detector.detect(QStringLiteral("192.168.1.20"),
                                        {QStringLiteral("80"), QStringLiteral("443")});
    QVERIFY(result.has_value());
    QCOMPARE(result->url.scheme(), QStringLiteral("https"));
    QCOMPARE(result->statusCode, 401);
}

void CameraWebEndpointDetectorTest::probesObservedNonStandardPorts()
{
    CameraWebEndpointDetector detector([](const QUrl &url) {
        return url.scheme() == QStringLiteral("http") && url.port() == 12345 ? 404 : 0;
    });
    const auto result = detector.detect(QStringLiteral("192.168.1.20"),
                                        {QStringLiteral("12345")});
    QVERIFY(result.has_value());
    QCOMPARE(result->url.port(), 12345);
    QCOMPARE(result->statusCode, 404);
}

void CameraWebEndpointDetectorTest::detectsHttpsOnObservedCustomPort()
{
    CameraWebEndpointDetector detector([](const QUrl &url) {
        return url.scheme() == QStringLiteral("https") && url.port() == 9443 ? 200 : 0;
    });
    const auto result = detector.detect(QStringLiteral("192.168.1.20"),
                                        {QStringLiteral("9443")});
    QVERIFY(result.has_value());
    QCOMPARE(result->url.scheme(), QStringLiteral("https"));
    QCOMPARE(result->url.port(), 9443);
}

void CameraWebEndpointDetectorTest::rejectsUnsafeHostAddresses()
{
    CameraWebEndpointDetector detector([](const QUrl &) { return 200; });
    QVERIFY(!detector.detect(QStringLiteral("localhost")).has_value());
    QVERIFY(!detector.detect(QStringLiteral("127.0.0.1")).has_value());
    QVERIFY(!detector.detect(QStringLiteral("224.0.0.1")).has_value());
    QVERIFY(!detector.detect(QStringLiteral("0.0.0.0")).has_value());
}

void CameraWebEndpointDetectorTest::returnsNoEndpointWhenNoHttpServiceResponds()
{
    CameraWebEndpointDetector detector([](const QUrl &) { return 0; });
    QVERIFY(!detector.detect(QStringLiteral("192.168.1.20")).has_value());
}

QTEST_MAIN(CameraWebEndpointDetectorTest)
#include "camera_web_endpoint_detector_test.moc"
