#include <QDebug>
#include <QCursor>
#include <QGuiApplication>
#include <QTimer>
#include <QTime>
#include <QRandomGenerator>

#ifdef Q_OS_MACOS
#include <CoreGraphics/CoreGraphics.h>
#endif

#include "inputconvertgame.h"
#include "../../../../include/keymapphysicalkey.h"
#include <QJsonDocument>
#include <QJsonObject>
#include "../../../../include/keymapjoystickgeometry.h"

#define CURSOR_POS_CHECK 50

namespace {
// Qt's override cursor and the platform mouse grab are shared by all device windows.
QPointer<InputConvertGame> s_cursorOwner;
}

InputConvertGame::InputConvertGame(Controller *controller) : InputConvertNormal(controller) {
    m_ctrlSteerWheel.delayData.timer = new QTimer(this);
    m_ctrlSteerWheel.delayData.timer->setSingleShot(true);
    connect(m_ctrlSteerWheel.delayData.timer, &QTimer::timeout, this, &InputConvertGame::onSteerWheelTimer);
}

InputConvertGame::~InputConvertGame()
{
    releaseCursorEffects();
}

void InputConvertGame::mouseEvent(const QMouseEvent *from, const QSize &frameSize, const QSize &showSize)
{
    // 处理开关按键
    if (m_keyMap.isSwitchOnKeyboard() == false && m_keyMap.getSwitchKey() == static_cast<int>(from->button())) {
        if (from->type() != QEvent::MouseButtonPress) {
            return;
        }
        if (!switchGameMap()) {
            m_needBackMouseMove = false;
        }
        return;
    }

    if (!m_needBackMouseMove && m_gameMap) {
        updateSize(frameSize, showSize);
        // mouse move
        if (m_keyMap.isValidMouseMoveMap()) {
            if (processMouseMove(from)) {
                return;
            }
        }
        // mouse click
        if (processMouseClick(from)) {
            return;
        }
    }
    InputConvertNormal::mouseEvent(from, frameSize, showSize);
}

void InputConvertGame::wheelEvent(const QWheelEvent *from, const QSize &frameSize, const QSize &showSize)
{
    if (m_gameMap) {
        updateSize(frameSize, showSize);
    } else {
        InputConvertNormal::wheelEvent(from, frameSize, showSize);
    }
}

void InputConvertGame::keyEvent(const QKeyEvent *from, const QSize &frameSize, const QSize &showSize)
{
    if (!from) {
        return;
    }
    const QKeyEvent *logical = from;
    const QKeyEvent positional(from->type(), qsc::physicalKey(*from), from->modifiers(),
                               from->text(), from->isAutoRepeat(), from->count());
    if (m_physicalKeys) {
        from = &positional;
    }
    // 处理开关按键
    if (m_keyMap.isSwitchOnKeyboard() && m_keyMap.getSwitchKey() == from->key()) {
        if (QEvent::KeyPress != from->type() || from->isAutoRepeat()) {
            return;
        }
        if (!switchGameMap()) {
            m_needBackMouseMove = false;
        }
        return;
    }

    if (m_gameMap && m_keyMap.isValidSteerWheelMap()) {
        const auto &wheel = m_keyMap.getSteerWheelMap();
        const int sprintKey = wheel.data.steerWheel.sprintKey;
        if (sprintKey != Qt::Key_unknown && sprintKey == from->key()) {
            if (!from->isAutoRepeat()) {
                updateSize(frameSize, showSize);
                processSteerWheel(wheel, from);
            }
            return;
        }
    }

    const KeyMap::KeyMapNode &node = m_keyMap.getKeyMapNodeKey(from->key());
    // 处理特殊按键：可以释放出鼠标的按键
    if (m_needBackMouseMove && KeyMap::KMT_CLICK == node.type && node.data.click.switchMap && !from->isAutoRepeat()) {
        updateSize(frameSize, showSize);
        // Qt::Key_Tab Qt::Key_M for PUBG mobile
        processKeyClick(node.data.click.keyNode.pos, false, node.data.click.switchMap, from);
        return;
    }

    if (m_gameMap) {
        updateSize(frameSize, showSize);
        if (from->isAutoRepeat()) {
            return;
        }

        // small eyes
        if (m_keyMap.isValidMouseMoveMap() && from->key() == m_keyMap.getMouseMoveMap().data.mouseMove.smallEyes.key) {
            m_ctrlMouseMove.smallEyes = (QEvent::KeyPress == from->type());

            if (QEvent::KeyPress == from->type()) {
                m_processMouseMove = false;
                int delay = 30;
                scheduleGameInput(delay, [this]() { mouseMoveStopTouch(); });
                scheduleGameInput(delay * 2, [this]() {
                    mouseMoveStartTouch(nullptr);
                    m_processMouseMove = true;
                });

                stopMouseMoveTimer();
            } else {
                mouseMoveStopTouch();
                mouseMoveStartTouch(nullptr);
            }
            return;
        }

        switch (node.type) {
        // 处理方向盘
        case KeyMap::KMT_STEER_WHEEL:
            processSteerWheel(node, from);
            return;
        // 处理普通按键
        case KeyMap::KMT_CLICK:
            processKeyClick(node.data.click.keyNode.pos, false, node.data.click.switchMap, from);
            processAndroidKey(node.data.click.keyNode.androidKey, from);
            return;
        case KeyMap::KMT_CLICK_TWICE:
            processKeyClick(node.data.clickTwice.keyNode.pos, true, false, from);
            processAndroidKey(node.data.clickTwice.keyNode.androidKey, from);
            return;
        case KeyMap::KMT_CLICK_MULTI:
            processKeyClickMulti(node.data.clickMulti.keyNode.delayClickNodes, node.data.clickMulti.keyNode.delayClickNodesCount, from);
            return;
        case KeyMap::KMT_DRAG:
            processKeyDrag(node.data.drag.keyNode.pos, node.data.drag.keyNode.extendPos,
                         node.data.drag.startDelay, node.data.drag.dragSpeed, from);
            return;
        case KeyMap::KMT_ANDROID_KEY:
            processAndroidKey(node.data.androidKey.keyNode.androidKey, from);
        default:
            break;
        }
    } else {
        InputConvertNormal::keyEvent(logical, frameSize, showSize);
    }
}

bool InputConvertGame::isCurrentCustomKeymap()
{
    return m_gameMap;
}

bool InputConvertGame::loadKeyMap(const QString &json)
{
    m_physicalKeys = QJsonDocument::fromJson(json.toUtf8()).object().value("physicalKeys").toBool();
    m_validKeymap = m_keyMap.loadKeyMap(json);
    return m_validKeymap;
}

void InputConvertGame::updateSize(const QSize &frameSize, const QSize &showSize)
{
    if (showSize != m_showSize && s_cursorOwner == this) {
        updateCursorEffects(true);
    }
    m_frameSize = frameSize;
    m_showSize = showSize;
}

void InputConvertGame::sendTouchDownEvent(int id, QPointF pos)
{
    sendTouchEvent(id, pos, AMOTION_EVENT_ACTION_DOWN);
}

void InputConvertGame::sendTouchMoveEvent(int id, QPointF pos)
{
    sendTouchEvent(id, pos, AMOTION_EVENT_ACTION_MOVE);
}

void InputConvertGame::sendTouchUpEvent(int id, QPointF pos)
{
    sendTouchEvent(id, pos, AMOTION_EVENT_ACTION_UP);
}

void InputConvertGame::sendTouchEvent(int id, QPointF pos, AndroidMotioneventAction action)
{
    if (0 > id || MULTI_TOUCH_MAX_NUM - 1 < id) {
        return;
    }
    auto &touch = m_touches[id];
    if (action != AMOTION_EVENT_ACTION_DOWN && !touch.pressed) {
        return;
    }
    //qDebug() << "id:" << id << " pos:" << pos << " action" << action;
    const QPoint absolutePos = calcFrameAbsolutePos(pos).toPoint();
    if (action == AMOTION_EVENT_ACTION_MOVE && touch.lastAbsolutePosition == absolutePos) {
        return;
    }
    ControlMsg *controlMsg = new ControlMsg(ControlMsg::CMT_INJECT_TOUCH);
    if (!controlMsg) {
        return;
    }

    touch.pressed = action != AMOTION_EVENT_ACTION_UP;
    touch.position = pos;
    touch.lastAbsolutePosition = absolutePos;

    controlMsg->setInjectTouchMsgData(
        static_cast<quint64>(id),
        action,
        static_cast<AndroidMotioneventButtons>(0),
        static_cast<AndroidMotioneventButtons>(0),
        QRect(absolutePos, m_frameSize),
        AMOTION_EVENT_ACTION_UP == action ? 0.0f : 1.0f);
    sendControlMsg(controlMsg);
}

void InputConvertGame::sendKeyEvent(AndroidKeyeventAction action, AndroidKeycode keyCode) {
    ControlMsg *controlMsg = new ControlMsg(ControlMsg::CMT_INJECT_KEYCODE);
    if (!controlMsg) {
        return;
    }

    controlMsg->setInjectKeycodeMsgData(action, keyCode, 0, AMETA_NONE);
    sendControlMsg(controlMsg);
}

QPointF InputConvertGame::calcFrameAbsolutePos(QPointF relativePos)
{
    QPointF absolutePos;
    absolutePos.setX(m_frameSize.width() * relativePos.x());
    absolutePos.setY(m_frameSize.height() * relativePos.y());
    return absolutePos;
}

QPointF InputConvertGame::calcScreenAbsolutePos(QPointF relativePos)
{
    QPointF absolutePos;
    absolutePos.setX(m_showSize.width() * relativePos.x());
    absolutePos.setY(m_showSize.height() * relativePos.y());
    return absolutePos;
}

int InputConvertGame::attachTouchID(int key)
{
    for (int i = 0; i < MULTI_TOUCH_MAX_NUM; i++) {
        if (m_touches[i].key == 0) {
            m_touches[i].key = key;
            return i;
        }
    }
    return -1;
}

void InputConvertGame::detachTouchID(int key)
{
    for (int i = 0; i < MULTI_TOUCH_MAX_NUM; i++) {
        if (key == m_touches[i].key) {
            m_touches[i] = {};
            return;
        }
    }
}

int InputConvertGame::getTouchID(int key)
{
    for (int i = 0; i < MULTI_TOUCH_MAX_NUM; i++) {
        if (key == m_touches[i].key) {
            return i;
        }
    }
    return -1;
}

// -------- steer wheel event --------

void InputConvertGame::getDelayQueue(const QPointF& start, const QPointF& end,
                                     const double& distanceStep, const double& posStepconst,
                                     quint32 lowestTimer, quint32 highestTimer,
                                     QQueue<QPointF>& queuePos, QQueue<quint32>& queueTimer) {
    double x1 = start.x();
    double y1 = start.y();
    double x2 = end.x();
    double y2 = end.y();

    double dx=x2-x1;
    double dy=y2-y1;
    double e=(fabs(dx)>fabs(dy))?fabs(dx):fabs(dy);
    e /= distanceStep;
    dx/=e;
    dy/=e;

    QQueue<QPointF> queue;
    QQueue<quint32> queue2;
    for(int i=1;i<=e;i++) {
        QPointF pos(x1+(QRandomGenerator::global()->bounded(posStepconst*2)-posStepconst), y1+(QRandomGenerator::global()->bounded(posStepconst*2)-posStepconst));
        queue.enqueue(pos);
        queue2.enqueue(QRandomGenerator::global()->bounded(lowestTimer, highestTimer));
        x1+=dx;
        y1+=dy;
    }

    queuePos = queue;
    queueTimer = queue2;
}

void InputConvertGame::onSteerWheelTimer() {
    if(m_ctrlSteerWheel.delayData.queuePos.empty()) {
        return;
    }
    const int id = getTouchID(m_ctrlSteerWheel.touchKey);
    if (id < 0) {
        return;
    }
    m_ctrlSteerWheel.delayData.currentPos = m_ctrlSteerWheel.delayData.queuePos.dequeue();
    sendTouchMoveEvent(id, m_ctrlSteerWheel.delayData.currentPos);

    if(!m_ctrlSteerWheel.delayData.queuePos.empty()) {
        m_ctrlSteerWheel.delayData.timer->start(m_ctrlSteerWheel.delayData.queueTimer.dequeue());
    }
}

void InputConvertGame::processSteerWheel(const KeyMap::KeyMapNode &node, const QKeyEvent *from)
{
    auto &state = m_ctrlSteerWheel;
    const auto &wheel = node.data.steerWheel;
    const int key = from->key();
    const bool pressed = from->type() == QEvent::KeyPress;
    const bool sprintEnabled = wheel.sprintKey != Qt::Key_unknown;
    const bool followRing = sprintEnabled || wheel.followRing;

    bool *keyState = nullptr;
    if (sprintEnabled && key == wheel.sprintKey) {
        keyState = &state.sprintPressed;
    } else if (key == wheel.up.key) {
        keyState = &state.pressedUp;
    } else if (key == wheel.right.key) {
        keyState = &state.pressedRight;
    } else if (key == wheel.down.key) {
        keyState = &state.pressedDown;
    } else if (key == wheel.left.key) {
        keyState = &state.pressedLeft;
    }
    if (!keyState || *keyState == pressed) {
        return;
    }
    *keyState = pressed;

    if (!state.pressedUp && !state.pressedRight && !state.pressedDown && !state.pressedLeft) {
        stopSteerWheelTouch();
        return;
    }

    QPointF offset(0.0, 0.0);
    double travel = 0.0;
    if (followRing) {
        const int dx = int(state.pressedRight) - int(state.pressedLeft);
        const int dy = int(state.pressedDown) - int(state.pressedUp);
        offset = QPointF(double(dx) / qMax(1, m_frameSize.width()), double(dy) / qMax(1, m_frameSize.height()));
        travel = qsc::JoystickGeometry::radius(m_frameSize, wheel.sprintMarkerScale);
        if (sprintEnabled && state.sprintPressed) {
            const double gap = qsc::JoystickGeometry::sprintGap(
                m_frameSize, wheel.sprintMarkerScale, wheel.centerPos.y(), wheel.up.extendOffset,
                wheel.sprintGap, wheel.sprintRadiusFraction, wheel.sprintMultiplier);
            const double handle = qsc::JoystickGeometry::sprintCenterDistance(
                m_frameSize, wheel.sprintMarkerScale, wheel.centerPos.y(), gap);
            travel = qMax(travel, handle);
        }
    } else {
        if (state.pressedUp) {
            offset.ry() -= wheel.up.extendOffset;
        }
        if (state.pressedRight) {
            offset.rx() += wheel.right.extendOffset;
        }
        if (state.pressedDown) {
            offset.ry() += wheel.down.extendOffset;
        }
        if (state.pressedLeft) {
            offset.rx() -= wheel.left.extendOffset;
        }
    }

    auto &delay = state.delayData;
    delay.timer->stop();
    delay.queueTimer.clear();
    delay.queuePos.clear();

    const auto boundToFrame = [this](const QPointF &pos) {
        const int width = qMax(1, m_frameSize.width());
        const int height = qMax(1, m_frameSize.height());
        return QPointF(qBound(0.0, pos.x(), (width - 1.0) / width),
                       qBound(0.0, pos.y(), (height - 1.0) / height));
    };
    const QPointF center = followRing ? boundToFrame(wheel.centerPos) : wheel.centerPos;
    const QPointF target = followRing
        ? boundToFrame(center + qsc::JoystickGeometry::fitOffset(offset, m_frameSize, travel, true))
        : center + offset;
    if (state.touchKey == Qt::Key_unknown) {
        // Sprint changes the distance, but only a direction can start the joystick touch.
        if (sprintEnabled && key == wheel.sprintKey) {
            return;
        }
        const int id = attachTouchID(key);
        if (id < 0) {
            return;
        }
        state.touchKey = key;
        delay.currentPos = center;
        sendTouchDownEvent(id, center);
    }
    if (delay.currentPos == target) {
        return;
    }

    double step = 0.01f;
    if (followRing) {
        // Keep the transition responsive on large joysticks.
        const QPointF delta = target - delay.currentPos;
        const double distance = qMax(qAbs(delta.x()), qAbs(delta.y()));
        step = qMax(step, distance / 12.0);
    }
    getDelayQueue(delay.currentPos, target, step, 0.002f, 2, 8, delay.queuePos, delay.queueTimer);
    if (followRing) {
        // Releasing sprint must return from the last touch smoothly, without leaving its previous reach.
        const QPointF previous = delay.currentPos - center;
        const double radius = qMax(travel, std::hypot(previous.x() * m_frameSize.width(), previous.y() * m_frameSize.height()));
        for (QPointF &pos : delay.queuePos) {
            pos = boundToFrame(center + qsc::JoystickGeometry::fitOffset(pos - center, m_frameSize, radius, false));
        }
        // The interpolated queue can stop short, including when the distance is under one step.
        delay.queuePos.enqueue(target);
    }
    if (!delay.queuePos.empty()) {
        delay.timer->start();
    }
}

void InputConvertGame::stopSteerWheelTouch()
{
    auto &state = m_ctrlSteerWheel;
    state.delayData.timer->stop();
    state.delayData.queuePos.clear();
    state.delayData.queueTimer.clear();
    if (state.touchKey != Qt::Key_unknown) {
        sendTouchUpEvent(getTouchID(state.touchKey), state.delayData.currentPos);
        detachTouchID(state.touchKey);
        state.touchKey = Qt::Key_unknown;
    }
}

// -------- key event --------

void InputConvertGame::processKeyClick(const QPointF &clickPos, bool clickTwice, bool switchMap, const QKeyEvent *from)
{
    if (switchMap && QEvent::KeyRelease == from->type() && getTouchID(from->key()) >= 0) {
        m_needBackMouseMove = !m_needBackMouseMove;
        m_wantsHiddenCursor = !m_needBackMouseMove;
        updateCursorEffects();
    }

    if (QEvent::KeyPress == from->type()) {
        int id = attachTouchID(from->key());
        sendTouchDownEvent(id, clickPos);
        if (clickTwice) {
            sendTouchUpEvent(getTouchID(from->key()), clickPos);
            detachTouchID(from->key());
        }
    } else if (QEvent::KeyRelease == from->type()) {
        if (clickTwice) {
            int id = attachTouchID(from->key());
            sendTouchDownEvent(id, clickPos);
        }
        sendTouchUpEvent(getTouchID(from->key()), clickPos);
        detachTouchID(from->key());
    }
}

void InputConvertGame::processKeyClickMulti(const KeyMap::DelayClickNode *nodes, const int count, const QKeyEvent *from)
{
    if (QEvent::KeyPress != from->type()) {
        return;
    }

    int key = from->key();
    int delay = 0;
    QPointF clickPos;

    for (int i = 0; i < count; i++) {
        delay += nodes[i].delay;
        clickPos = nodes[i].pos;
        scheduleGameInput(delay, [this, key, clickPos]() {
            int id = attachTouchID(key);
            sendTouchDownEvent(id, clickPos);
        });

        // Don't up it too fast
        delay += 20;
        scheduleGameInput(delay, [this, key, clickPos]() {
            int id = getTouchID(key);
            sendTouchUpEvent(id, clickPos);
            detachTouchID(key);
        });
    }
}

void InputConvertGame::onDragTimer() {
    if(m_dragDelayData.queuePos.empty()) {
        return;
    }
    int id = getTouchID(m_dragDelayData.pressKey);
    m_dragDelayData.currentPos = m_dragDelayData.queuePos.dequeue();
    sendTouchMoveEvent(id, m_dragDelayData.currentPos);

    if(m_dragDelayData.queuePos.empty()) {
        delete m_dragDelayData.timer;
        m_dragDelayData.timer = nullptr;

        sendTouchUpEvent(id, m_dragDelayData.currentPos);
        detachTouchID(m_dragDelayData.pressKey);

        m_dragDelayData.currentPos = QPointF();
        m_dragDelayData.pressKey = 0;
        return;
    }

    if(!m_dragDelayData.queuePos.empty()) {
        m_dragDelayData.timer->start(m_dragDelayData.queueTimer.dequeue());
    }
}

void InputConvertGame::processKeyDrag(const QPointF &startPos, QPointF endPos, quint32 startDelay, float dragSpeed, const QKeyEvent *from)
{
    if (QEvent::KeyPress == from->type()) {
        // stop last
        if (m_dragDelayData.timer && m_dragDelayData.timer->isActive()) {
            m_dragDelayData.timer->stop();
            delete m_dragDelayData.timer;
            m_dragDelayData.timer = nullptr;
            m_dragDelayData.queuePos.clear();
            m_dragDelayData.queueTimer.clear();

            sendTouchUpEvent(getTouchID(m_dragDelayData.pressKey), m_dragDelayData.currentPos);
            detachTouchID(m_dragDelayData.pressKey);

            m_dragDelayData.currentPos = QPointF();
            m_dragDelayData.pressKey = 0;
        }

        // start this
        int id = attachTouchID(from->key());
        sendTouchDownEvent(id, startPos);

        m_dragDelayData.timer = new QTimer(this);
        m_dragDelayData.timer->setSingleShot(true);
        connect(m_dragDelayData.timer, &QTimer::timeout, this, &InputConvertGame::onDragTimer);
        m_dragDelayData.pressKey = from->key();
        m_dragDelayData.currentPos = startPos;
        m_dragDelayData.queuePos.clear();
        m_dragDelayData.queueTimer.clear();

        // Clamp dragSpeed to 0-1 range
        const float speed = qBound(0.0f, static_cast<float>(dragSpeed), 1.0f);
        
        // Calculate delays based on dragSpeed
        // dragSpeed = 1 -> minDelay = 1, maxDelay = 2 (fastest)
        // dragSpeed = 0 -> minDelay = 30, maxDelay = 40 (slowest)
        const quint32 minDelay = static_cast<quint32>(1 + (1.0f - speed) * 29);  // 1 to 30
        const quint32 maxDelay = minDelay + static_cast<quint32>((1.0f - speed) * 9) + 1;  // // min + (0 to 9) + 1

        getDelayQueue(startPos, endPos,
                      0.01f, 0.0005f,
                      minDelay,
                      maxDelay,
                      m_dragDelayData.queuePos,
                      m_dragDelayData.queueTimer);

        m_dragDelayData.timer->start(startDelay);
    }
}

void InputConvertGame::processAndroidKey(AndroidKeycode androidKey, const QKeyEvent *from)
{
    if (AKEYCODE_UNKNOWN == androidKey) {
        return;
    }

    AndroidKeyeventAction action;
    switch (from->type()) {
    case QEvent::KeyPress:
        action = AKEY_EVENT_ACTION_DOWN;
        m_pressedAndroidBindings.insert(from->key(), androidKey);
        break;
    case QEvent::KeyRelease:
        action = AKEY_EVENT_ACTION_UP;
        if (!m_pressedAndroidBindings.remove(from->key())) {
            return;
        }
        break;
    default:
        return;
    }

    sendKeyEvent(action, androidKey);
}

// -------- mouse event --------

bool InputConvertGame::processMouseClick(const QMouseEvent *from)
{
    const KeyMap::KeyMapNode &node = m_keyMap.getKeyMapNodeMouse(from->button());
    if (KeyMap::KMT_INVALID == node.type) {
        return false;
    }

    if (QEvent::MouseButtonPress == from->type() || QEvent::MouseButtonDblClick == from->type()) {
        int id = attachTouchID(from->button());
        sendTouchDownEvent(id, node.data.click.keyNode.pos);
        return true;
    }
    if (QEvent::MouseButtonRelease == from->type()) {
        int id = getTouchID(from->button());
        sendTouchUpEvent(id, node.data.click.keyNode.pos);
        detachTouchID(from->button());
        return true;
    }
    return false;
}

bool InputConvertGame::processMouseMove(const QMouseEvent *from)
{
    if (QEvent::MouseMove != from->type()) {
        return false;
    }

    if (checkCursorPos(from)) {
        m_ctrlMouseMove.lastPos = QPointF(0.0, 0.0);
        return true;
    }

    auto lastPos = m_ctrlMouseMove.lastPos;
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    m_ctrlMouseMove.lastPos = from->localPos();
#else
    m_ctrlMouseMove.lastPos = from->position();
#endif

    if (!lastPos.isNull() && m_processMouseMove && !m_frameSize.isEmpty() && !m_showSize.isEmpty()) {
        const QPointF raw = m_ctrlMouseMove.lastPos - lastPos;
        const QPointF speed = m_keyMap.getMouseMoveMap().data.mouseMove.speedRatio;
        const QPointF delta(raw.x() / speed.x() / m_showSize.width(), raw.y() / speed.y() / m_showSize.height());

        mouseMoveStartTouch(from);
        if (!m_ctrlMouseMove.touching) {
            return true;
        }
        if (!m_ctrlMouseMove.smallEyes) {
            startMouseMoveTimer();
        }

        // Touch coordinates are pixels in [0, size - 1], even when the mirror is scaled.
        const QPointF limit(double(m_frameSize.width() - 1) / m_frameSize.width(),
                            double(m_frameSize.height() - 1) / m_frameSize.height());
        const auto clamp = [&limit](const QPointF &pos) {
            return QPointF(qBound(0.0, pos.x(), limit.x()), qBound(0.0, pos.y(), limit.y()));
        };
        const QPointF origin = clamp(m_ctrlMouseMove.lastConverPos);
        const QPointF target = origin + delta;
        if (m_ctrlMouseMove.smallEyes || target == clamp(target)) {
            // Releasing an eye touch resets the camera in games. Keep it held at the edge.
            m_ctrlMouseMove.lastConverPos = clamp(target);
            sendTouchMoveEvent(getTouchID(Qt::ExtraButton24), m_ctrlMouseMove.lastConverPos);
            return true;
        }

        // Finish the current drag at the first boundary it intersects. Reuse the
        // unconsumed part of this event after starting the next drag.
        double fraction = 1.0;
        if (target.x() < 0.0 || target.x() > limit.x()) {
            fraction = qMin(fraction, ((delta.x() < 0.0 ? 0.0 : limit.x()) - origin.x()) / delta.x());
        }
        if (target.y() < 0.0 || target.y() > limit.y()) {
            fraction = qMin(fraction, ((delta.y() < 0.0 ? 0.0 : limit.y()) - origin.y()) / delta.y());
        }
        m_ctrlMouseMove.lastConverPos = clamp(origin + delta * fraction);
        sendTouchMoveEvent(getTouchID(Qt::ExtraButton24), m_ctrlMouseMove.lastConverPos);
        mouseMoveStopTouch();
        mouseMoveStartTouch(from);
        if (m_ctrlMouseMove.touching) {
            m_ctrlMouseMove.lastConverPos = clamp(m_ctrlMouseMove.lastConverPos + delta * (1.0 - fraction));
            sendTouchMoveEvent(getTouchID(Qt::ExtraButton24), m_ctrlMouseMove.lastConverPos);
        }
    }


    return true;
}

bool InputConvertGame::checkCursorPos(const QMouseEvent *from)
{
    bool moveCursor = false;
    QPoint pos = from->pos();
    if (pos.x() < CURSOR_POS_CHECK) {
        pos.setX(m_showSize.width() - CURSOR_POS_CHECK);
        moveCursor = true;
    } else if (pos.x() > m_showSize.width() - CURSOR_POS_CHECK) {
        pos.setX(CURSOR_POS_CHECK);
        moveCursor = true;
    } else if (pos.y() < CURSOR_POS_CHECK) {
        pos.setY(m_showSize.height() - CURSOR_POS_CHECK);
        moveCursor = true;
    } else if (pos.y() > m_showSize.height() - CURSOR_POS_CHECK) {
        pos.setY(CURSOR_POS_CHECK);
        moveCursor = true;
    }

    // Group input uses the host's coordinates. Reset at its recenter boundary
    // without moving the actual cursor from another device's converter.
    if (moveCursor && s_cursorOwner == this) {
        moveCursorTo(from, pos);
    }

    return moveCursor;
}

void InputConvertGame::moveCursorTo(const QMouseEvent *from, const QPoint &localPosPixel)
{
#if (QT_VERSION < QT_VERSION_CHECK(6, 0, 0))
    QPoint posOffset = from->pos() - localPosPixel;
    QPoint globalPos = from->globalPos();
#else
    QPoint posOffset = from->position().toPoint() - localPosPixel;
    QPoint globalPos = from->globalPosition().toPoint();
#endif
    globalPos -= posOffset;
    //qDebug()<<"move cursor to "<<globalPos<<" offset "<<posOffset;
#ifdef Q_OS_MACOS
    // On macOS, QCursor::setPos() posts a synthetic mouse-moved event (CGEventPost)
    // and does NOT re-associate the hardware mouse with the on-screen cursor, so the
    // warp does not "stick": the next hardware delta snaps the cursor back. That makes
    // mouseMoveMap re-centering a no-op, and the camera can no longer pan past the edge.
    // CGWarpMouseCursorPosition performs a real warp, and
    // CGAssociateMouseAndMouseCursorPosition(true) immediately restores the
    // mouse<->cursor association so subsequent hardware deltas keep flowing. This
    // mirrors the approach already used in util/mousetap/cocoamousetap.mm.
    CGWarpMouseCursorPosition(CGPointMake(globalPos.x(), globalPos.y()));
    CGAssociateMouseAndMouseCursorPosition(true);
#else
    QCursor::setPos(globalPos);
#endif
}

void InputConvertGame::mouseMoveStartTouch(const QMouseEvent *from)
{
    Q_UNUSED(from)
    if (!m_ctrlMouseMove.touching) {
        QPointF mouseMoveStartPos
            = m_ctrlMouseMove.smallEyes ? m_keyMap.getMouseMoveMap().data.mouseMove.smallEyes.pos : m_keyMap.getMouseMoveMap().data.mouseMove.startPos;
        int id = attachTouchID(Qt::ExtraButton24);
        if (id < 0) {
            return;
        }
        sendTouchDownEvent(id, mouseMoveStartPos);
        m_ctrlMouseMove.lastConverPos = mouseMoveStartPos;
        m_ctrlMouseMove.touching = true;
    }
}

void InputConvertGame::mouseMoveStopTouch()
{
    if (m_ctrlMouseMove.touching) {
        sendTouchUpEvent(getTouchID(Qt::ExtraButton24), m_ctrlMouseMove.lastConverPos);
        detachTouchID(Qt::ExtraButton24);
        m_ctrlMouseMove.touching = false;
    }
}

void InputConvertGame::startMouseMoveTimer()
{
    stopMouseMoveTimer();
    m_ctrlMouseMove.timer = startTimer(500);
}

void InputConvertGame::stopMouseMoveTimer()
{
    if (0 != m_ctrlMouseMove.timer) {
        killTimer(m_ctrlMouseMove.timer);
        m_ctrlMouseMove.timer = 0;
    }
}

bool InputConvertGame::switchGameMap()
{
    return setCustomKeymapEnabled(!m_gameMap);
}

bool InputConvertGame::setCustomKeymapEnabled(bool enabled)
{
    if (enabled == m_gameMap || (enabled && !m_validKeymap)) {
        return m_gameMap;
    }

    m_gameMap = enabled;
    m_wantsHiddenCursor = m_gameMap && m_keyMap.isValidMouseMoveMap();
    if (!m_gameMap) {
        resetGameInput();
    }
    qInfo() << QString("current keymap mode: %1").arg(m_gameMap ? "custom" : "normal");
    updateCursorEffects();
    return m_gameMap;
}

void InputConvertGame::setCustomKeymapCursorActive(bool active)
{
    if (m_cursorActive == active) {
        return;
    }
    m_cursorActive = active;
    updateCursorEffects();
}

void InputConvertGame::resetGameInput()
{
    ++m_inputGeneration;
    stopSteerWheelTouch();
    m_ctrlSteerWheel.pressedUp = false;
    m_ctrlSteerWheel.pressedDown = false;
    m_ctrlSteerWheel.pressedLeft = false;
    m_ctrlSteerWheel.pressedRight = false;
    m_ctrlSteerWheel.sprintPressed = false;

    delete m_dragDelayData.timer;
    m_dragDelayData = {};

    stopMouseMoveTimer();
    m_ctrlMouseMove = {};
    m_processMouseMove = true;
    m_needBackMouseMove = false;

    for (int id = 0; id < MULTI_TOUCH_MAX_NUM; ++id) {
        if (m_touches[id].pressed) {
            sendTouchUpEvent(id, m_touches[id].position);
        }
        m_touches[id] = {};
    }
    for (AndroidKeycode key : m_pressedAndroidBindings) {
        sendKeyEvent(AKEY_EVENT_ACTION_UP, key);
    }
    m_pressedAndroidBindings.clear();
}

void InputConvertGame::scheduleGameInput(int delay, const std::function<void()> &action)
{
    // A queued action from the previous play session must not run after reactivation.
    const quint64 generation = m_inputGeneration;
    QTimer::singleShot(delay, this, [this, generation, action]() {
        if (generation == m_inputGeneration) {
            action();
        }
    });
}

void InputConvertGame::updateCursorEffects(bool updateBounds)
{
    const bool grab = m_cursorActive && m_gameMap && m_keyMap.isValidMouseMoveMap();
    const bool hide = m_cursorActive && m_gameMap && m_wantsHiddenCursor;
    if (!grab && !hide) {
        releaseCursorEffects();
        return;
    }

    if (s_cursorOwner && s_cursorOwner != this) {
        // Release the old grab and pop its override before applying ours.
        s_cursorOwner->releaseCursorEffects();
    }
    s_cursorOwner = this;
    hideMouseCursor(hide);
#ifdef QT_NO_DEBUG
    if (grab != m_cursorGrabbed || (grab && updateBounds)) {
        m_cursorGrabbed = grab;
        emit grabCursor(grab);
    }
#else
    Q_UNUSED(updateBounds);
#endif
}

void InputConvertGame::releaseCursorEffects()
{
    if (s_cursorOwner != this) {
        return;
    }
    s_cursorOwner.clear();
    hideMouseCursor(false);
#ifdef QT_NO_DEBUG
    if (m_cursorGrabbed) {
        m_cursorGrabbed = false;
        emit grabCursor(false);
    }
#endif
}

void InputConvertGame::hideMouseCursor(bool hide)
{
    if (m_cursorHidden == hide) {
        return;
    }
    m_cursorHidden = hide;
    if (hide) {
#ifdef QT_NO_DEBUG
        QGuiApplication::setOverrideCursor(QCursor(Qt::BlankCursor));
#else
        QGuiApplication::setOverrideCursor(QCursor(Qt::CrossCursor));
#endif
    } else {
        QGuiApplication::restoreOverrideCursor();
    }
}

void InputConvertGame::timerEvent(QTimerEvent *event)
{
    if (m_ctrlMouseMove.timer == event->timerId()) {
        stopMouseMoveTimer();
        // Don't auto-reset view when smallEyes mode is active
        if (!m_ctrlMouseMove.smallEyes) {
            mouseMoveStopTouch();
        }
    }
}
