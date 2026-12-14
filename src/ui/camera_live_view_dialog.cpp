#include "camera_live_view_dialog.h"

#include <QAudioOutput>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMediaPlayer>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QVBoxLayout>
#include <QVideoWidget>

QString CameraLiveViewDialog::redactPlaybackError(const QString &message)
{
    QString safe = message;
    static const QRegularExpression userInfo(
        QStringLiteral(R"((rtsp(?:s)?://)[^/\\s@]+@)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression query(QStringLiteral(R"(\\?[^#\\s]*)"));
    safe.replace(userInfo, QStringLiteral(R"(\\1[REDACTED]@)"));
    safe.replace(query, QStringLiteral("?[REDACTED]"));
    return safe;
}

CameraLiveViewDialog::CameraLiveViewDialog(const QString &cameraIp, QWidget *parent)
    : QDialog(parent), cameraIp_(cameraIp.trimmed())
{
    setWindowTitle(tr("Oxita — Camera live view"));
    setMinimumSize(860, 560);
    resize(1100, 720);

    auto *root = new QVBoxLayout(this);
    auto *heading = new QLabel(tr("Live camera stream"), this);
    heading->setObjectName(QStringLiteral("sectionTitle"));
    root->addWidget(heading);
    auto *description = new QLabel(
        tr("Enter the RTSP/RTSPS path documented for this camera. The camera address is restricted to the selected device. Credentials are used only for this playback session and are not saved."),
        this);
    description->setWordWrap(true);
    description->setObjectName(QStringLiteral("muted"));
    root->addWidget(description);

    auto *form = new QFormLayout();
    streamUrl_ = new QLineEdit(QStringLiteral("rtsp://%1:554/").arg(cameraIp_), this);
    streamUrl_->setObjectName(QStringLiteral("rtspStreamUrl"));
    streamUrl_->setPlaceholderText(tr("rtsp://camera-ip:554/vendor-stream-path"));
    username_ = new QLineEdit(this);
    username_->setObjectName(QStringLiteral("rtspUsername"));
    password_ = new QLineEdit(this);
    password_->setObjectName(QStringLiteral("rtspPassword"));
    password_->setEchoMode(QLineEdit::Password);
    form->addRow(tr("RTSP URL"), streamUrl_);
    form->addRow(tr("Username"), username_);
    form->addRow(tr("Password"), password_);
    root->addLayout(form);

    video_ = new QVideoWidget(this);
    video_->setMinimumSize(640, 360);
    video_->setStyleSheet(QStringLiteral("background:#08090A; border:1px solid #454D56; border-radius:8px;"));
    root->addWidget(video_, 1);

    auto *controls = new QHBoxLayout();
    playButton_ = new QPushButton(tr("Play stream"), this);
    playButton_->setObjectName(QStringLiteral("primaryButton"));
    auto *stopButton = new QPushButton(tr("Stop"), this);
    status_ = new QLabel(tr("Ready — no stream is playing."), this);
    status_->setObjectName(QStringLiteral("muted"));
    controls->addWidget(playButton_);
    controls->addWidget(stopButton);
    controls->addWidget(status_, 1);
    root->addLayout(controls);

    player_ = new QMediaPlayer(this);
    audio_ = new QAudioOutput(this);
    player_->setAudioOutput(audio_);
    player_->setVideoOutput(video_);
    audio_->setVolume(0.7);
    connect(playButton_, &QPushButton::clicked, this, &CameraLiveViewDialog::startPlayback);
    connect(stopButton, &QPushButton::clicked, this, &CameraLiveViewDialog::stopPlayback);
    connect(player_, &QMediaPlayer::playingChanged, this, [this](bool playing) {
        status_->setText(playing ? tr("Playing — waiting for camera video frames…")
                                 : tr("Stream is not playing."));
    });
    connect(player_, &QMediaPlayer::errorOccurred, this,
            [this](QMediaPlayer::Error, const QString &message) {
        status_->setText(tr("Playback error: %1").arg(redactPlaybackError(message)));
    });
}

CameraLiveViewDialog::~CameraLiveViewDialog()
{
    stopPlayback();
}

void CameraLiveViewDialog::startPlayback()
{
    QUrl url(streamUrl_->text().trimmed());
    const QString scheme = url.scheme().toLower();
    if (!url.isValid() || (scheme != QStringLiteral("rtsp") && scheme != QStringLiteral("rtsps")) ||
        url.host().compare(cameraIp_, Qt::CaseInsensitive) != 0 ||
        url.fragment().size() > 0 || !url.userInfo().isEmpty()) {
        QMessageBox::warning(this, tr("Invalid stream URL"),
            tr("Use an RTSP or RTSPS URL whose host is exactly %1. Enter credentials in the separate fields; do not put them in the URL.")
                .arg(cameraIp_));
        return;
    }
    if (url.path().isEmpty() || url.path() == QStringLiteral("/")) {
        QMessageBox::warning(this, tr("Stream path required"),
            tr("Enter the stream path documented for this camera model and firmware. Oxita does not guess vendor-specific RTSP paths."));
        return;
    }

    url.setUserName(username_->text());
    url.setPassword(password_->text());
    player_->stop();
    player_->setSource(url);
    player_->play();
    status_->setText(tr("Connecting to the selected camera…"));
}

void CameraLiveViewDialog::stopPlayback()
{
    if (player_) player_->stop();
    if (status_) status_->setText(tr("Stopped."));
}
