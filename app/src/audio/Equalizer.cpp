#include "audio/Equalizer.h"

#include "core/AppSettings.h"

#include <cmath>

#ifdef RHU_HAVE_GSTREAMER
#include "video/GstUtil.h"
#endif

namespace {
constexpr int kBands = 10;

struct Preset
{
    const char *name;
    double gains[kBands];
};

// Mittenfrequenzen: 32, 64, 125, 250, 500 Hz, 1, 2, 4, 8, 16 kHz
const Preset kPresets[] = {
    {"Flat",   {0, 0, 0, 0, 0, 0, 0, 0, 0, 0}},
    {"Rock",   {5, 4, 2, -1, -2, -1, 1, 3, 4, 5}},
    {"Pop",    {-1, 1, 3, 4, 3, 1, -1, -1, 1, 2}},
    {"Bass",   {7, 6, 5, 3, 1, 0, 0, 0, 0, 0}},
    {"Stimme", {-3, -2, 0, 2, 4, 4, 3, 1, 0, -2}},
};
} // namespace

Equalizer::Equalizer(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_preset(settings->eqPreset)
{
    const QStringList parts = settings->eqGains.split(QLatin1Char(','));
    for (int i = 0; i < kBands; ++i) {
        bool ok = false;
        const double v = i < parts.size() ? parts.at(i).toDouble(&ok) : 0.0;
        m_gains.append(ok && std::isfinite(v) ? qBound(-12.0, v, 12.0) : 0.0);
    }
#ifdef RHU_HAVE_GSTREAMER
    gstutil::setEqualizerGains(m_gains);
#endif
}

QVariantList Equalizer::gains() const
{
    QVariantList list;
    for (double g : m_gains)
        list.append(g);
    return list;
}

QStringList Equalizer::presets() const
{
    QStringList names;
    for (const Preset &p : kPresets)
        names.append(QString::fromLatin1(p.name));
    return names;
}

QStringList Equalizer::bandLabels() const
{
    return {QStringLiteral("32"), QStringLiteral("64"), QStringLiteral("125"), QStringLiteral("250"),
            QStringLiteral("500"), QStringLiteral("1k"), QStringLiteral("2k"), QStringLiteral("4k"),
            QStringLiteral("8k"), QStringLiteral("16k")};
}

void Equalizer::setGain(int band, double db)
{
    if (band < 0 || band >= kBands || !std::isfinite(db))
        return;
    const double quantized = qBound(-12.0, qRound(db * 2.0) / 2.0, 12.0); // 0,5-dB-Schritte
    const QString custom = tr("Eigene");
    if (m_gains[band] == quantized && m_preset == custom)
        return;
    m_gains[band] = quantized;
    m_preset = custom;
    apply();
}

void Equalizer::applyPreset(const QString &name)
{
    for (const Preset &p : kPresets) {
        if (name == QLatin1String(p.name)) {
            for (int i = 0; i < kBands; ++i)
                m_gains[i] = p.gains[i];
            m_preset = name;
            apply();
            return;
        }
    }
}

void Equalizer::apply()
{
    QStringList parts;
    for (double g : m_gains)
        parts.append(QString::number(g));
    const QString joined = parts.join(QLatin1Char(','));
    if (m_settings->eqGains != joined)
        m_settings->setProperty("eqGains", joined);
    if (m_settings->eqPreset != m_preset)
        m_settings->setProperty("eqPreset", m_preset);
#ifdef RHU_HAVE_GSTREAMER
    gstutil::setEqualizerGains(m_gains);
#endif
    emit changed();
}
