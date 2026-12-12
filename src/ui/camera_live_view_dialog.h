#pragma once

#include <QDialog>
#include <QString>

class QAudioOutput;
class QLabel;
class QLineEdit;
class QMediaPlayer;
class QPushButton;
class QVideoWidget;

class CameraLiveViewDialog final : public QDialog
{
    Q_OBJECT
public:
    explicit CameraLiveViewDialog(const QString &cameraIp, QWidget *parent = nullptr);
    ~CameraLiveViewDialog() override;

private:
    void startPlayback();
    void stopPlayback();
    QString cameraIp_;
    QLineEdit *streamUrl_{nullptr};
    QLineEdit *username_{nullptr};
    QLineEdit *password_{nullptr};
    QLabel *status_{nullptr};
    QPushButton *playButton_{nullptr};
    QMediaPlayer *player_{nullptr};
    QAudioOutput *audio_{nullptr};
    QVideoWidget *video_{nullptr};
};
