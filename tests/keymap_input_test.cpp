#include <QCursor>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QGuiApplication>
#include <QThread>
#include <QTimer>
#include <QVector>
#include <QtEndian>
#include <cmath>
#include <vector>

#include "controller.h"

namespace {

QString script(const QString &sprint = QString())
{
    return QStringLiteral(R"({
        "switchKey": "Key_QuoteLeft",
        "keyMapNodes": [
            {
                "type": "KMT_STEER_WHEEL", "centerPos": {"x": 0.5, "y": 0.5},
                "upKey": "Key_W", "downKey": "Key_S", "leftKey": "Key_A", "rightKey": "Key_D",
                "upOffset": 0.1, "downOffset": 0.1, "leftOffset": 0.1, "rightOffset": 0.1 %1
            },
            {"type": "KMT_CLICK", "key": "Key_Shift", "pos": {"x": 0.2, "y": 0.2}, "switchMap": false},
            {"type": "KMT_CLICK", "key": "Key_F", "pos": {"x": 0.7, "y": 0.3}, "switchMap": false},
            {"type": "KMT_ANDROID_KEY", "key": "Key_E", "androidKey": 66},
            {"type": "KMT_ANDROID_KEY", "key": "Key_Q", "androidKey": 66},
            {"type": "KMT_CLICK_TWICE", "key": "Key_H", "pos": {"x": 0.6, "y": 0.2}},
            {"type": "KMT_DRAG", "key": "Key_J", "startPos": {"x": 0.3, "y": 0.4},
                "endPos": {"x": 0.6, "y": 0.4}},
            {"type": "KMT_CLICK_MULTI", "key": "Key_G",
                "clickNodes": [{"delay": 200, "pos": {"x": 0.2, "y": 0.8}}]}
        ]
    })").arg(sprint);
}

const QString defaultSprint = QStringLiteral(R"(, "sprint": {"enabled": true})");

struct Fixture {
    QVector<QByteArray> packets;
    Controller controller;
    QSize frameSize;

    explicit Fixture(const QString &config, bool cursorActive = true, QSize size = QSize(1000, 1000))
        : controller([this](const QByteArray &packet) {
              if (packet.size() >= 26 && packet.at(0) == ControlMsg::CMT_INJECT_TOUCH) {
                  const auto pressure = qFromBigEndian<quint16>(packet.constData() + 22);
                  const auto expected = packet.at(1) == AMOTION_EVENT_ACTION_UP ? 0 : 65535;
                  if (pressure != expected) {
                      qFatal("Touch pressure must remain active during movement and clear on release.");
                  }
              }
              packets.append(packet);
              return packet.size();
          }, config), frameSize(size)
    {
        controller.setCustomKeymapCursorActive(cursorActive);
        if (controller.isCurrentCustomKeymap() || !controller.setCustomKeymapEnabled(true)) {
            qFatal("The script must load disabled and accept explicit activation.");
        }
    }

    void key(QEvent::Type type, Qt::Key keyCode, bool repeat = false)
    {
        QKeyEvent event(type, keyCode, Qt::NoModifier, QString(), repeat);
        controller.keyEvent(&event, frameSize, frameSize);
    }

    void mouseMove(const QPointF &position)
    {
        QMouseEvent event(QEvent::MouseMove, position, position, position,
                          Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        const QSize frameSize(1000, 1000);
        controller.mouseEvent(&event, frameSize, frameSize);
    }

    static bool isTouch(const QByteArray &packet, int action)
    {
        return packet.size() >= 18 && packet.at(0) == ControlMsg::CMT_INJECT_TOUCH && packet.at(1) == action;
    }

    static quint64 touchId(const QByteArray &packet)
    {
        return qFromBigEndian<quint64>(packet.constData() + 2);
    }

    static QPoint touchPosition(const QByteArray &packet)
    {
        return QPoint(qFromBigEndian<quint32>(packet.constData() + 10),
                      qFromBigEndian<quint32>(packet.constData() + 14));
    }

    static bool isKey(const QByteArray &packet, int action, AndroidKeycode code)
    {
        return packet.size() >= 6 && packet.at(0) == ControlMsg::CMT_INJECT_KEYCODE
            && packet.at(1) == action && qFromBigEndian<quint32>(packet.constData() + 2) == static_cast<quint32>(code);
    }

    void waitForTouch(int action, const QPoint &position = QPoint(-1, -1))
    {
        QElapsedTimer timer;
        timer.start();
        do {
            QCoreApplication::processEvents(QEventLoop::AllEvents);
            if (!packets.isEmpty() && isTouch(packets.back(), action)
                && (position.x() < 0 || touchPosition(packets.back()) == position)) {
                return;
            }
            QThread::msleep(1);
        } while (timer.elapsed() < 1000);
        qFatal("Missing touch action %d at (%d, %d).", action, position.x(), position.y());
    }

    void verifyOneTouch()
    {
        int downs = 0;
        int ups = 0;
        const quint64 id = touchId(packets.front());
        for (const QByteArray &packet : packets) {
            if (touchId(packet) != id) {
                qFatal("Steering sent more than one pointer ID.");
            }
            downs += isTouch(packet, AMOTION_EVENT_ACTION_DOWN);
            ups += isTouch(packet, AMOTION_EVENT_ACTION_UP);
        }
        if (downs != 1 || ups != 1) {
            qFatal("Steering sent %d down and %d up events.", downs, ups);
        }
    }
};

void testSteering()
{
    Fixture fixture(script(defaultSprint));
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 380));
    fixture.key(QEvent::KeyPress, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 244));
    fixture.key(QEvent::KeyPress, Qt::Key_D);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(681, 319));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(756, 500));
    fixture.key(QEvent::KeyRelease, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(620, 500));
    fixture.key(QEvent::KeyRelease, Qt::Key_D);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(620, 500));
    fixture.verifyOneTouch();
}

void testSprintBeforeDirection()
{
    Fixture fixture(script(defaultSprint));
    fixture.key(QEvent::KeyPress, Qt::Key_Shift);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    if (!fixture.packets.isEmpty()) {
        qFatal("Sprint alone must not send an action.");
    }
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.key(QEvent::KeyPress, Qt::Key_W, true);
    fixture.key(QEvent::KeyRelease, Qt::Key_Shift, true);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 244));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(500, 244));
    fixture.verifyOneTouch();
}

void testLegacySprintBinding()
{
    for (const QString &settings : {
             QString(), QStringLiteral(R"(, "sprint": {"enabled": false})"),
             QStringLiteral(R"(, "sprint": {"enabled": true, "multiplier": 0})") }) {
        Fixture fixture(script(settings));
        fixture.key(QEvent::KeyPress, Qt::Key_Shift);
        fixture.waitForTouch(AMOTION_EVENT_ACTION_DOWN, QPoint(200, 200));
        fixture.key(QEvent::KeyRelease, Qt::Key_Shift);
        fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(200, 200));
        fixture.verifyOneTouch();
    }
}

void testCustomKeyAndBounds()
{
    QString map = script(QStringLiteral(R"(, "sprint": {"enabled": true, "key": "Key_C", "multiplier": 20})"));
    map.replace(QStringLiteral(R"("centerPos": {"x": 0.5, "y": 0.5})"), QStringLiteral(R"("centerPos": {"x": 0.5, "y": 0.05})"));
    Fixture fixture(map);
    fixture.key(QEvent::KeyPress, Qt::Key_C);
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 0));
    fixture.key(QEvent::KeyPress, Qt::Key_S);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 50));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 170));
    fixture.key(QEvent::KeyRelease, Qt::Key_S);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(500, 170));
    fixture.verifyOneTouch();
}

void testSprintHandleDistance()
{
    Fixture fixture(script(QStringLiteral(R"(, "editorVisual": {"scale": 2}, "sprint": {"enabled": true, "gap": 0.6})")),
                    true, QSize(1600, 900));
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(800, 234));
    fixture.key(QEvent::KeyPress, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(800, 79));
    fixture.key(QEvent::KeyPress, Qt::Key_D);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(1062, 188));
    for (const auto &packet : fixture.packets) {
        if (Fixture::isTouch(packet, AMOTION_EVENT_ACTION_MOVE)) {
            const QPoint offset = Fixture::touchPosition(packet) - QPoint(800, 450);
            if (std::hypot(offset.x(), offset.y()) > 372.0) {
                qFatal("A move exceeded the selected sprint distance.");
            }
        }
    }
    fixture.key(QEvent::KeyRelease, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(953, 297));
    fixture.key(QEvent::KeyRelease, Qt::Key_D);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(800, 234));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(800, 234));
    fixture.verifyOneTouch();
}

void testRingWalkWithTouchingSprintHandle()
{
    QString map = script(QStringLiteral(R"(, "sprint": {"enabled": true, "gap": 0})"));
    map.replace(QStringLiteral(R"("upOffset": 0.1)"), QStringLiteral(R"("upOffset": 0.21567)"));
    Fixture fixture(map);
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 380));
    fixture.key(QEvent::KeyPress, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 352));
    fixture.key(QEvent::KeyRelease, Qt::Key_Shift);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 380));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(500, 380));
    fixture.verifyOneTouch();
}

void testWalkFollowsRingWithoutSprint()
{
    const QString map = script(QStringLiteral(R"(, "editorVisual": {"followRing": true})"));
    Fixture fixture(map, true, QSize(800, 1200));
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(400, 504));
    fixture.key(QEvent::KeyRelease, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(400, 504));
    fixture.verifyOneTouch();
}

void testLegacyAndroidKeyAliases()
{
    Fixture fixture(script());
    fixture.key(QEvent::KeyPress, Qt::Key_E);
    fixture.key(QEvent::KeyPress, Qt::Key_Q);
    fixture.key(QEvent::KeyRelease, Qt::Key_E);
    fixture.key(QEvent::KeyRelease, Qt::Key_Q);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    const auto &packets = fixture.packets;
    if (packets.size() != 4
        || !Fixture::isKey(packets.at(0), AKEY_EVENT_ACTION_DOWN, AKEYCODE_ENTER)
        || !Fixture::isKey(packets.at(1), AKEY_EVENT_ACTION_DOWN, AKEYCODE_ENTER)
        || !Fixture::isKey(packets.at(2), AKEY_EVENT_ACTION_UP, AKEYCODE_ENTER)
        || !Fixture::isKey(packets.at(3), AKEY_EVENT_ACTION_UP, AKEYCODE_ENTER)) {
        qFatal("Legacy Android key aliases must keep their independent press and release events.");
    }
}

void testLegacyClickAndDrag()
{
    Fixture fixture(script());
    fixture.key(QEvent::KeyPress, Qt::Key_H);
    fixture.key(QEvent::KeyRelease, Qt::Key_H);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(600, 200));
    if (fixture.packets.size() != 4
        || !Fixture::isTouch(fixture.packets.at(0), AMOTION_EVENT_ACTION_DOWN)
        || !Fixture::isTouch(fixture.packets.at(1), AMOTION_EVENT_ACTION_UP)
        || !Fixture::isTouch(fixture.packets.at(2), AMOTION_EVENT_ACTION_DOWN)) {
        qFatal("A legacy double click must send two complete taps.");
    }

    fixture.packets.clear();
    fixture.key(QEvent::KeyPress, Qt::Key_J);
    fixture.key(QEvent::KeyRelease, Qt::Key_J);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP);
    fixture.verifyOneTouch();
    if (fixture.packets.size() < 3 || Fixture::touchPosition(fixture.packets.back()).x() < 570) {
        qFatal("A legacy drag must move toward its configured end before releasing.");
    }

    fixture.packets.clear();
    fixture.key(QEvent::KeyPress, Qt::Key_G);
    fixture.key(QEvent::KeyRelease, Qt::Key_G);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(200, 800));
    fixture.verifyOneTouch();
}

void testMouseTouchBoundaries()
{
    Fixture fixture(QStringLiteral(R"({
        "switchKey": "Key_QuoteLeft",
        "mouseMoveMap": {
            "speedRatioX": 1.0, "speedRatioY": 0.5,
            "startPos": {"x": 0.5, "y": 0.5},
            "smallEyes": {"type": "KMT_CLICK", "key": "Key_Alt", "pos": {"x": 0.6, "y": 0.5}, "switchMap": false}
        },
        "keyMapNodes": []
    })"), false);
    fixture.mouseMove(QPointF(250, 250));
    fixture.mouseMove(QPointF(250, 650));
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 801));
    if (fixture.packets.size() != 5
        || Fixture::touchPosition(fixture.packets.at(1)) != QPoint(500, 999)
        || !Fixture::isTouch(fixture.packets.at(2), AMOTION_EVENT_ACTION_UP)
        || !Fixture::isTouch(fixture.packets.at(3), AMOTION_EVENT_ACTION_DOWN)) {
        qFatal("Mouse look must finish at the edge and carry movement into the next drag.");
    }

    fixture.key(QEvent::KeyPress, Qt::Key_Alt);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_DOWN, QPoint(600, 500));
    fixture.packets.clear();
    fixture.mouseMove(QPointF(250, 840));
    fixture.mouseMove(QPointF(250, 930));
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(600, 999));
    fixture.mouseMove(QPointF(250, 150));
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(600, 0));
    if (fixture.packets.size() != 3) {
        qFatal("Alt must keep the same touch while moving between both vertical edges.");
    }
    fixture.key(QEvent::KeyRelease, Qt::Key_Alt);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_DOWN, QPoint(500, 500));
}


void testDesktopCursorOwnership()
{
    const auto mouseScript = QStringLiteral(R"({
        "switchKey": "Key_QuoteLeft",
        "mouseMoveMap": {
            "speedRatio": 1.0,
            "startPos": {"x": 0.5, "y": 0.5}
        },
        "keyMapNodes": [
            {"type": "KMT_CLICK", "key": "Key_M", "pos": {"x": 0.2, "y": 0.2}, "switchMap": true}
        ]
    })");
    const auto cursorShape = []() {
        const QCursor *cursor = QGuiApplication::overrideCursor();
        return cursor ? cursor->shape() : Qt::ArrowCursor;
    };

    QGuiApplication::setOverrideCursor(QCursor(Qt::BusyCursor));
    {
        Fixture host(mouseScript);
        const Qt::CursorShape gameCursor = cursorShape();
        if (gameCursor == Qt::BusyCursor) {
            qFatal("An active mouse map must keep its legacy cursor behavior.");
        }

        Fixture follower(mouseScript, false);
        follower.mouseMove(QPointF(250, 250));
        follower.mouseMove(QPointF(300, 250));
        follower.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(550, 500));
        if (cursorShape() != gameCursor || !follower.controller.isCurrentCustomKeymap()) {
            qFatal("An inactive window must still receive mapped group movement without taking the cursor.");
        }

        follower.controller.setCustomKeymapCursorActive(true);
        host.controller.setCustomKeymapCursorActive(false);
        if (cursorShape() != gameCursor || !host.controller.isCurrentCustomKeymap()) {
            qFatal("An old owner must not clear the new owner's cursor or lose its map on focus change.");
        }

        follower.key(QEvent::KeyPress, Qt::Key_M);
        follower.key(QEvent::KeyRelease, Qt::Key_M);
        follower.controller.setCustomKeymapCursorActive(false);
        follower.controller.setCustomKeymapCursorActive(true);
        if (cursorShape() != Qt::BusyCursor) {
            qFatal("Regaining cursor ownership must preserve the map's mouse passthrough state.");
        }

        follower.controller.setCustomKeymapCursorActive(false);
        follower.controller.updateScript(mouseScript);
        if (!follower.controller.setCustomKeymapEnabled(true) || cursorShape() != Qt::BusyCursor) {
            qFatal("Replacing a script must preserve the controller's cursor ownership setting.");
        }
    }
    if (cursorShape() != Qt::BusyCursor) {
        qFatal("Game maps must leave an existing Qt cursor override in place.");
    }
    QGuiApplication::restoreOverrideCursor();
}

void testDeactivate()
{
    Fixture fixture(script(defaultSprint));
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.key(QEvent::KeyPress, Qt::Key_F);
    fixture.key(QEvent::KeyPress, Qt::Key_E);
    fixture.key(QEvent::KeyPress, Qt::Key_G);
    fixture.controller.setCustomKeymapEnabled(false);
    if (fixture.controller.isCurrentCustomKeymap() || !fixture.controller.setCustomKeymapEnabled(true)) {
        qFatal("Deactivation did not reset the map mode.");
    }
    QEventLoop eventLoop;
    QTimer::singleShot(250, &eventLoop, &QEventLoop::quit);
    eventLoop.exec();

    std::vector<quint64> downs;
    std::vector<quint64> ups;
    int keyDowns = 0;
    int keyUps = 0;
    for (const QByteArray &packet : fixture.packets) {
        if (Fixture::isTouch(packet, AMOTION_EVENT_ACTION_DOWN)) {
            downs.push_back(Fixture::touchId(packet));
        } else if (Fixture::isTouch(packet, AMOTION_EVENT_ACTION_UP)) {
            ups.push_back(Fixture::touchId(packet));
        } else if (packet.at(0) == ControlMsg::CMT_INJECT_KEYCODE) {
            keyDowns += packet.at(1) == AKEY_EVENT_ACTION_DOWN;
            keyUps += packet.at(1) == AKEY_EVENT_ACTION_UP;
        }
    }
    if (downs.size() != 2 || downs.front() == downs.back() || downs != ups || keyDowns != 1 || keyUps != 1) {
        qFatal("Deactivation did not release tracked inputs or cancel delayed input.");
    }
    fixture.key(QEvent::KeyPress, Qt::Key_W);
    fixture.waitForTouch(AMOTION_EVENT_ACTION_MOVE, QPoint(500, 380));
    fixture.controller.updateScript(QStringLiteral("not json"));
    fixture.waitForTouch(AMOTION_EVENT_ACTION_UP, QPoint(500, 380));
    if (fixture.controller.setCustomKeymapEnabled(true)) {
        qFatal("An invalid script was activated.");
    }
    fixture.packets.clear();
    fixture.key(QEvent::KeyPress, Qt::Key_QuoteLeft);
    fixture.key(QEvent::KeyRelease, Qt::Key_QuoteLeft);
    QCoreApplication::processEvents(QEventLoop::AllEvents);
    if (fixture.packets.size() != 2
        || !Fixture::isKey(fixture.packets.first(), AKEY_EVENT_ACTION_DOWN, AKEYCODE_GRAVE)
        || !Fixture::isKey(fixture.packets.last(), AKEY_EVENT_ACTION_UP, AKEYCODE_GRAVE)) {
        qFatal("An invalid script must not consume the default toggle key from ordinary phone input.");
    }
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication application(argc, argv);
    testSteering();
    testSprintBeforeDirection();
    testLegacySprintBinding();
    testCustomKeyAndBounds();
    testSprintHandleDistance();
    testRingWalkWithTouchingSprintHandle();
    testWalkFollowsRingWithoutSprint();
    testLegacyAndroidKeyAliases();
    testLegacyClickAndDrag();
    testMouseTouchBoundaries();
    testDesktopCursorOwnership();
    testDeactivate();
    return 0;
}
