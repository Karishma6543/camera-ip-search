#include "camera_web_endpoint_detector.h"

#include <QEventLoop>
#include <QHash>
#include <QSet>
#include <QAbstractSocket>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QNetworkProxy>
#include <QSslError>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace {
struct ProbeTarget {
    QUrl url;
    int port{0};
};

QHash<QString, int> probeBatch(const QList<QUrl> &urls, bool useHead)
{
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy::NoProxy);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);

    QList<QNetworkReply *> replies;
    int pending = 0;
    for (const QUrl &url : urls) {
        QNetworkRequest request(url);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::ManualRedirectPolicy);
        request.setRawHeader("Accept", "text/html,application/xhtml+xml,*/*");
        if (!useHead)
            request.setRawHeader("Range", "bytes=0-0");

        QNetworkReply *reply = useHead ? manager.head(request) : manager.get(request);
        // Endpoint detection sends only an unauthenticated HEAD (or a
        // one-byte Range fallback). Permit a self-signed camera certificate
        // for this probe only; the embedded browser separately asks the user
        // before proceeding with the actual camera page.
        QObject::connect(reply, &QNetworkReply::sslErrors, reply,
                         [reply](const QList<QSslError> &errors) {
            Q_UNUSED(errors);
            reply->ignoreSslErrors();
        });
        replies.push_back(reply);
        ++pending;
        QObject::connect(reply, &QNetworkReply::finished, &loop, [&loop, &pending] {
            --pending;
            if (pending == 0) loop.quit();
        });
        QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [reply] {
            // We only need response headers/status; never download a camera page
            // or an unexpectedly large body during endpoint detection.
            if (reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid())
                reply->abort();
        });
    }

    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(1600);
    const bool anyRunning = std::any_of(replies.cbegin(), replies.cend(),
                                        [](QNetworkReply *reply) { return reply->isRunning(); });
    if (anyRunning) loop.exec();
    timeout.stop();

    QHash<QString, int> statuses;
    for (QNetworkReply *reply : replies) {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 100 && status <= 599)
            statuses.insert(reply->url().toString(QUrl::FullyEncoded), status);
        if (reply->isRunning()) reply->abort();
        reply->deleteLater();
    }
    return statuses;
}

QList<ProbeTarget> buildTargets(const QString &host, const QStringList &observedPorts)
{
    QList<int> securePorts{443, 8443};
    QList<int> plainPorts{80, 8080, 8000, 8899, 8888, 81, 82};
    QList<int> extras;
    for (const QString &value : observedPorts) {
        bool ok = false;
        const int port = value.trimmed().toInt(&ok);
        if (ok && port >= 1 && port <= 65535 && !extras.contains(port))
            extras.push_back(port);
    }
    std::sort(extras.begin(), extras.end());
    for (const int port : extras) {
        if (!securePorts.contains(port)) securePorts.push_back(port);
        if (!plainPorts.contains(port)) plainPorts.push_back(port);
    }

    QList<ProbeTarget> targets;
    for (const int port : securePorts) {
        QUrl url;
        url.setScheme(QStringLiteral("https"));
        url.setHost(host);
        if (port != 443) url.setPort(port);
        targets.push_back({url, port});
    }
    for (const int port : plainPorts) {
        QUrl url;
        url.setScheme(QStringLiteral("http"));
        url.setHost(host);
        if (port != 80) url.setPort(port);
        targets.push_back({url, port});
    }
    return targets;
}
}

CameraWebEndpointDetector::CameraWebEndpointDetector(Probe probe)
    : probe_(std::move(probe))
{
}

std::optional<CameraWebEndpoint> CameraWebEndpointDetector::detect(
    const QString &host, const QStringList &observedPorts) const
{
    QHostAddress address;
    if (!address.setAddress(host.trimmed()) ||
        address.protocol() != QAbstractSocket::IPv4Protocol ||
        address.isLoopback() || address.isMulticast() ||
        address.isNull() || address == QHostAddress::AnyIPv4 ||
        address == QHostAddress::Broadcast)
        return std::nullopt;

    const auto targets = buildTargets(address.toString(), observedPorts);
    if (probe_) {
        for (const auto &target : targets) {
            const int status = probe_(target.url);
            if (status >= 100 && status <= 599)
                return CameraWebEndpoint{target.url, status};
        }
        return std::nullopt;
    }

    QList<QUrl> urls;
    for (const auto &target : targets) urls.push_back(target.url);
    auto statuses = probeBatch(urls, true);

    QList<QUrl> getFallback;
    for (const auto &target : targets) {
        const int status = statuses.value(target.url.toString(QUrl::FullyEncoded), 0);
        if (status == 405 || status == 501) getFallback.push_back(target.url);
    }
    if (!getFallback.isEmpty()) {
        const auto getStatuses = probeBatch(getFallback, false);
        for (auto it = getStatuses.cbegin(); it != getStatuses.cend(); ++it)
            statuses.insert(it.key(), it.value());
    }

    for (const auto &target : targets) {
        const int status = statuses.value(target.url.toString(QUrl::FullyEncoded), 0);
        if (status >= 100 && status <= 599)
            return CameraWebEndpoint{target.url, status};
    }
    return std::nullopt;
}
