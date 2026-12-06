#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

class AppSettings;

// 10-Band-Equalizer (±12 dB). Wirkt auf alle Wiedergaben, die durch die App
// laufen: Android Auto und Bluetooth-Musik (GStreamer "equalizer-10bands").
class Equalizer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantList gains READ gains NOTIFY changed)
    Q_PROPERTY(QString preset READ preset NOTIFY changed)
    Q_PROPERTY(QStringList presets READ presets CONSTANT)
    Q_PROPERTY(QStringList bandLabels READ bandLabels CONSTANT)

public:
    Equalizer(AppSettings *settings, QObject *parent = nullptr);

    QVariantList gains() const;
    QString preset() const { return m_preset; }
    QStringList presets() const;
    QStringList bandLabels() const;

    Q_INVOKABLE void setGain(int band, double db);
    Q_INVOKABLE void applyPreset(const QString &name);

signals:
    void changed();

private:
    void apply();

    AppSettings *m_settings;
    QList<double> m_gains;
    QString m_preset;
};
