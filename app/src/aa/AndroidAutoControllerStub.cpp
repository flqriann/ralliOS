// Platzhalter für Builds ohne aasdk (z. B. Desktop unter Windows).
#include "aa/AndroidAutoController.h"

struct AndroidAutoController::Private {};

AndroidAutoController::AndroidAutoController(AppSettings *settings, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
{
    m_statusText = tr("Android Auto ist in diesem Build nicht enthalten");
}

AndroidAutoController::~AndroidAutoController() = default;

bool AndroidAutoController::supported() const { return false; }
void AndroidAutoController::setProjectionVisible(bool) {}
void AndroidAutoController::setNightMode(bool) {}
void AndroidAutoController::sendKey(const QString &) {}
void AndroidAutoController::disconnectPhone() {}
void AndroidAutoController::setWirelessFilter(std::function<bool(const QString &)> filter) { m_wirelessFilter = std::move(filter); }
void AndroidAutoController::sendTouch(Action, int, const QList<TouchPoint> &) {}
void AndroidAutoController::postState(State, const QString &, const QString &, bool) {}
void AndroidAutoController::postMediaPlaying(bool) {}
void AndroidAutoController::postExitRequest() {}

QString AndroidAutoController::wirelessDevice() const { return {}; }
void AndroidAutoController::disconnectWireless() {}
