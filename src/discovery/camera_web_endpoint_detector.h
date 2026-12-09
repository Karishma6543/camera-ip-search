#pragma once

#include <QUrl>
#include <QStringList>

#include <functional>
#include <optional>

struct CameraWebEndpoint {
    QUrl url;
    int statusCode{0};
};

class CameraWebEndpointDetector final
{
public:
    using Probe = std::function<int(const QUrl &)>;

    // An injectable probe keeps selection and safety rules deterministic in tests.
    // Production uses bounded Qt Network HEAD/GET requests with TLS validation.
    explicit CameraWebEndpointDetector(Probe probe = {});

    std::optional<CameraWebEndpoint> detect(
        const QString &host,
        const QStringList &observedPorts = {}) const;

private:
    Probe probe_;
};
