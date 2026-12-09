#include "camera_web_endpoint_detector.h"

#include <QEventLoop>
#include <QHash>
#include <QSet>
#include <QAbstractSocket>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>

#include <algorithm>

namespace {
struct ProbeTarget {
    QUrl url;
    int port{0};
    bool observed{false};
};

QHash<QString, int> probeBatch(const QList<QUrl> &urls, bool useHead)
{
    QNetworkAccessManager manager;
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
        replies.push_back(reply);
        ++pending;
        QObject::connect(reply, &QNetworkReply::finished, &loop, [&loop, &pending] {
            --pending;
            if (pending == 0) loop.quit();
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

int probeOne(const QUrl &url)
{
    const auto head = probeBatch({url}, true);
    const int status = head.value(url.toString(QUrl::FullyEncoded), 0);
    if (status != 405 && status != 501) return status;
    const auto get = probeBatch({url}, false);
    return get.value(url.toString(QUrl::FullyEncoded), 0);
}

QList<ProbeTarget> buildTargets(const QString &host, const QStringList &observedPorts)
{
    static const QList<int> commonPorts{443, 8443, 80, 8080, 8000, 8899, 8888, 81, 82};
    QSet<int> observed;
    for (const QString &value : observedPorts) {
        bool ok = false;
        const int port = value.trimmed().toInt(&ok);
        if (ok && port >= 1 && port <= 65535) observed.insert(port);
    }

    QSet<int> allPorts = observed;
    for (const int port : commonPorts) allPorts.insert(port);

    QList<ProbeTarget> targets;
    for (const int port : allPorts) {
        const bool secure = port == 443 || port == 8443;
        QUrl url;
        url.setScheme(secure ? QStringLiteral("https") : QStringLiteral("http"));
        url.setHost(host);
        if (port != (secure ? 443 : 80)) url.setPort(port);
        targets.push_back({url, port, observed.contains(port)});
    }

    std::sort(targets.begin(), targets.end(), [](const ProbeTarget &a, const ProbeTarget &b) {
        const bool aSecure = a.port == 443 || a.port == 8443;
        const bool bSecure = b.port == 443 || b.port == 8443;
        if (aSecure != bSecure) return aSecure;
        if (a.observed != b.observed) return a.observed;
        return a.port < b.port;
    });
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
        address.isNull() || address == QHostAddress::Broadcast)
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
