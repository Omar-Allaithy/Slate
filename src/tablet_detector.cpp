#include "tablet_detector.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QInputDevice>
#include <QPointingDevice>
#include <QSocketNotifier>
#include <QTextStream>
#include <algorithm>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <linux/input.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace slate {

const QVector<TabletActionDef>& tabletActionDefs() {
    static const QVector<TabletActionDef> list = {
        {"eraser", "Eraser", true},
        {"pan", "Pan Canvas", true},
        {"select", "Select Tool", true},
        {"pen", "Pen Tool", true},
        {"highlighter", "Highlighter", true},
        {"shape", "Shape Tool", true},
        {"spacer", "Insert Space Tool", true},
        {"snip", "Snip Area to Tab / Clipboard", true},
        {"laser", "Laser Pointer", true},
        {"undo", "Undo", false},
        {"redo", "Redo", false},
        {"zoom_in", "Zoom In", false},
        {"zoom_out", "Zoom Out", false},
        {"reset_view", "Reset View (100%)", false},
        {"prev_page", "Previous Page", false},
        {"next_page", "Next Page", false},
        {"cycle_color", "Cycle Tool Color / Shape", false},
        {"cycle_favorites", "Cycle Favorite Slot", false},
        {"toggle_zen", "Toggle Zen Mode", false},
        {"none", "Do Nothing", false},
    };
    return list;
}

QStringList defaultPenButtonActions() {
    return {"eraser", "pan", "undo"};
}

QStringList defaultTabletButtonActions() {
    return {"undo", "redo", "eraser", "pen", "highlighter", "select", "zoom_in", "zoom_out",
            "prev_page", "next_page", "toggle_zen", "reset_view"};
}

static QString readTrimmed(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll()).trimmed();
}

// Linux sysfs capabilities/key is space-separated 64-bit hex words from MSB to LSB
static bool sysfsKeyHasBit(const QString& capHex, int code) {
    if (capHex.isEmpty() || code < 0) return false;
    const QStringList words = capHex.split(' ', Qt::SkipEmptyParts);
    const int wordFromLsb = code / 64;
    const int bitInWord = code % 64;
    const int idx = static_cast<int>(words.size()) - 1 - wordFromLsb;
    if (idx < 0 || idx >= words.size()) return false;
    bool ok = false;
    const quint64 val = words[idx].toULongLong(&ok, 16);
    if (!ok) return false;
    return (val & (quint64{1} << bitInWord)) != 0;
}

static int parseStylusButtonsFromDb(const QString& stylusDbText, const QStringList& styliRefs) {
    if (stylusDbText.isEmpty() || styliRefs.isEmpty()) return 0;

    QHash<QString, int> byGroup;
    QHash<QString, int> byId;
    QString curId;
    QString curGroup;
    int curButtons = 0;

    auto flushSection = [&]() {
        if (curButtons > 0) {
            if (!curId.isEmpty()) byId[curId.toLower()] = std::max(byId.value(curId.toLower(), 0), curButtons);
            if (!curGroup.isEmpty()) byGroup[curGroup.toLower()] = std::max(byGroup.value(curGroup.toLower(), 0), curButtons);
        }
        curId.clear();
        curGroup.clear();
        curButtons = 0;
    };

    const QStringList lines = stylusDbText.split('\n');
    for (const QString& raw : lines) {
        const QString ln = raw.trimmed();
        if (ln.isEmpty() || ln.startsWith('#')) continue;
        if (ln.startsWith('[') && ln.endsWith(']')) {
            flushSection();
            curId = ln.mid(1, ln.size() - 2).trimmed();
            // Strip optional vid prefix e.g. 0x0:0xffffd -> 0xffffd
            const int colon = curId.lastIndexOf(':');
            if (colon >= 0) curId = curId.mid(colon + 1);
            continue;
        }
        const int eq = ln.indexOf('=');
        if (eq <= 0) continue;
        const QString k = ln.left(eq).trimmed();
        const QString v = ln.mid(eq + 1).trimmed();
        if (k == "Group") curGroup = v;
        else if (k == "Buttons") curButtons = std::max(curButtons, v.toInt());
    }
    flushSection();

    int best = 0;
    for (const QString& ref : styliRefs) {
        const QString r = ref.trimmed();
        if (r.startsWith('@')) {
            best = std::max(best, byGroup.value(r.mid(1).toLower(), 0));
        } else {
            best = std::max(best, byId.value(r.toLower(), 0));
        }
    }
    return best;
}

bool parseLibwacomTabletText(const QString& text,
                             const QString& expectedBus,
                             const QString& expectedVid,
                             const QString& expectedPid,
                             const QString& stylusDbText,
                             TabletDeviceInfo& out) {
    QString section;
    QString name;
    QStringList matches;
    QStringList styliRefs;
    int buttonCount = 0;
    int evdevCodeCount = 0;

    for (const QString& raw : text.split('\n')) {
        const QString ln = raw.trimmed();
        if (ln.isEmpty() || ln.startsWith('#')) continue;
        if (ln.startsWith('[') && ln.endsWith(']')) {
            section = ln.mid(1, ln.size() - 2).trimmed();
            continue;
        }
        const int eq = ln.indexOf('=');
        if (eq <= 0) continue;
        const QString k = ln.left(eq).trimmed();
        const QString v = ln.mid(eq + 1).trimmed();
        if (section == "Device") {
            if (k == "Name") name = v;
            else if (k == "DeviceMatch") matches = v.split(';', Qt::SkipEmptyParts);
            else if (k == "Styli") styliRefs = v.split(';', Qt::SkipEmptyParts);
        } else if (section == "Buttons") {
            if (k == "Left" || k == "Right" || k == "Top" || k == "Bottom") {
                buttonCount += v.split(';', Qt::SkipEmptyParts).size();
            } else if (k == "EvdevCodes") {
                evdevCodeCount = v.split(';', Qt::SkipEmptyParts).size();
            }
        }
    }

    bool matched = false;
    const QString wantBus = expectedBus.toLower();
    const QString wantVid = expectedVid.toLower();
    const QString wantPid = expectedPid.toLower();
    for (const QString& m : matches) {
        const QStringList parts = m.split('|');
        if (parts.size() >= 3) {
            const QString mbus = parts[0].trimmed().toLower();
            const QString mvid = parts[1].trimmed().toLower();
            const QString mpid = parts[2].trimmed().toLower();
            if ((wantBus.isEmpty() || mbus == wantBus) && mvid == wantVid && mpid == wantPid) {
                matched = true;
                break;
            }
        }
    }
    if (!matched) return false;

    if (!name.isEmpty()) out.name = name;
    out.tabletButtonCount = std::max(buttonCount, evdevCodeCount);
    const int stylusBtns = parseStylusButtonsFromDb(stylusDbText, styliRefs);
    if (stylusBtns > 0) out.penButtonCount = stylusBtns;
    return true;
}

static QString loadAllStylusDbs(const QString& libwacomDir) {
    QString combined;
    QDir dir(libwacomDir);
    if (!dir.exists()) return combined;
    for (const QFileInfo& fi : dir.entryInfoList({"*.stylus"}, QDir::Files)) {
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly)) {
            combined += QString::fromUtf8(f.readAll());
            combined += '\n';
        }
    }
    return combined;
}

TabletDeviceInfo detectGraphicsTablet(const QString& sysInputRoot, const QString& libwacomDir) {
    TabletDeviceInfo info;
    struct RawEv {
        QString devNode;
        QString name;
        QString vid;
        QString pid;
        QString busHex;
        QString keyCap;
        bool hasPen = false;
        int penBtns = 0;
        int padBtns = 0;
    };

    QVector<RawEv> candidates;
    QDir sysDir(sysInputRoot);
    if (sysDir.exists()) {
        const QFileInfoList entries = sysDir.entryInfoList({"event*"}, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : entries) {
            const QString devDir = fi.absoluteFilePath() + "/device";
            const QString name = readTrimmed(devDir + "/name");
            const QString keyCap = readTrimmed(devDir + "/capabilities/key");
            if (name.isEmpty() || keyCap.isEmpty()) continue;

            const QString lower = name.toLower();
            if (lower.contains("ydotoold") || lower.contains("power button")) continue;

            RawEv ev;
            ev.devNode = "/dev/input/" + fi.fileName();
            ev.name = name;
            ev.vid = readTrimmed(devDir + "/id/vendor").toLower();
            ev.pid = readTrimmed(devDir + "/id/product").toLower();
            ev.busHex = readTrimmed(devDir + "/id/bustype").toLower();
            ev.keyCap = keyCap;
            ev.hasPen = sysfsKeyHasBit(keyCap, BTN_TOOL_PEN);

            if (sysfsKeyHasBit(keyCap, BTN_STYLUS)) ++ev.penBtns;
            if (sysfsKeyHasBit(keyCap, BTN_STYLUS2)) ++ev.penBtns;
            if (sysfsKeyHasBit(keyCap, BTN_STYLUS3)) ++ev.penBtns;
            for (int b = BTN_0; b <= BTN_9; ++b) {
                if (sysfsKeyHasBit(keyCap, b)) ++ev.padBtns;
            }
            candidates.append(ev);
        }
    }

    // 1) Find physical digitizer pen node via BTN_TOOL_PEN
    int primaryIdx = -1;
    for (int i = 0; i < candidates.size(); ++i) {
        if (candidates[i].hasPen) {
            primaryIdx = i;
            break;
        }
    }

    if (primaryIdx >= 0) {
        const auto& prim = candidates[primaryIdx];
        info.connected = true;
        info.name = prim.name;
        if (info.name.endsWith(" Pen", Qt::CaseInsensitive)) {
            info.name.chop(4);
        }
        info.vendorId = prim.vid;
        info.productId = prim.pid;
        info.bus = (prim.busHex == "0003" || prim.busHex == "3") ? QStringLiteral("usb")
                   : (prim.busHex == "0005" || prim.busHex == "5") ? QStringLiteral("bluetooth")
                                                                    : QString();

        // Gather all sibling event nodes for the same USB/BT device + count raw buttons
        int maxPen = prim.penBtns;
        int sumPad = 0;
        bool hasRubber = false;
        bool hasStylus2 = false;
        for (const auto& ev : candidates) {
            const bool sameId = (!prim.vid.isEmpty() && ev.vid == prim.vid && ev.pid == prim.pid);
            const bool sameName = (!info.name.isEmpty() && ev.name.contains(info.name, Qt::CaseInsensitive));
            if (sameId || sameName) {
                info.eventNodes.append(ev.devNode);
                maxPen = std::max(maxPen, ev.penBtns);
                sumPad = std::max(sumPad, ev.padBtns);
                if (sysfsKeyHasBit(ev.keyCap, BTN_TOOL_RUBBER)) hasRubber = true;
                if (sysfsKeyHasBit(ev.keyCap, BTN_STYLUS2)) hasStylus2 = true;
            }
        }
        info.penButtonCount = maxPen;
        info.tabletButtonCount = sumPad;
        info.rubberIsPenBtn2 = (hasRubber && !hasStylus2);
        for (const auto& ev : candidates) {
            if (info.eventNodes.contains(ev.devNode) && ev.name.contains("Keyboard", Qt::CaseInsensitive)) {
                info.hasVirtualPadKeyboard = true;
                break;
            }
        }

        // Enrich exact tablet/pen button counts from libwacom database
        QDir lwDir(libwacomDir);
        if (lwDir.exists() && !info.vendorId.isEmpty() && !info.productId.isEmpty()) {
            const QString stylusDb = loadAllStylusDbs(libwacomDir);
            for (const QFileInfo& fi : lwDir.entryInfoList({"*.tablet"}, QDir::Files)) {
                QFile tf(fi.absoluteFilePath());
                if (!tf.open(QIODevice::ReadOnly)) continue;
                const QString txt = QString::fromUtf8(tf.readAll());
                if (parseLibwacomTabletText(txt, info.bus, info.vendorId, info.productId, stylusDb, info)) {
                    break;
                }
            }
        }
        if (info.penButtonCount == 0) info.penButtonCount = 1;
        return info;
    }

    // On Linux, /sys/class/input is authoritative: if no BTN_TOOL_PEN device exists,
    // no physical graphics tablet is connected (do not match Wayland virtual "tool" devices).
    if (sysDir.exists()) {
        return info;
    }

    // 2) Fallback when sysfs is unavailable: check Qt's QInputDevice::devices()
    for (const QInputDevice* dev : QInputDevice::devices()) {
        if (!dev) continue;
        if (dev->type() == QInputDevice::DeviceType::Stylus ||
            dev->type() == QInputDevice::DeviceType::Puck) {
            const QString dname = dev->name().trimmed();
            if (dname == "tool" || dname.contains("Button rebinding", Qt::CaseInsensitive)) continue;
            info.connected = true;
            if (info.name.isEmpty()) info.name = dname;
            if (const auto* pd = qobject_cast<const QPointingDevice*>(dev)) {
                info.penButtonCount = std::max(info.penButtonCount, std::max(1, pd->buttonCount()));
            }
        }
    }
    if (info.connected && info.name.isEmpty()) {
        info.name = QStringLiteral("Graphics Tablet");
    }
    return info;
}

TabletPadWatcher::TabletPadWatcher(QObject* parent) : QObject(parent) {}

TabletPadWatcher::~TabletPadWatcher() {
    closeAll();
}

QString formatEvdevKeySignature(int code, bool ctrl, bool alt, bool shift) {
    return QString("k:%1:c%2a%3s%4").arg(code).arg(ctrl ? 1 : 0).arg(alt ? 1 : 0).arg(shift ? 1 : 0);
}

static QString evdevKeyCodeName(int code) {
    switch (code) {
        case KEY_A: return "A"; case KEY_B: return "B"; case KEY_C: return "C"; case KEY_D: return "D";
        case KEY_E: return "E"; case KEY_F: return "F"; case KEY_G: return "G"; case KEY_H: return "H";
        case KEY_I: return "I"; case KEY_J: return "J"; case KEY_K: return "K"; case KEY_L: return "L";
        case KEY_M: return "M"; case KEY_N: return "N"; case KEY_O: return "O"; case KEY_P: return "P";
        case KEY_Q: return "Q"; case KEY_R: return "R"; case KEY_S: return "S"; case KEY_T: return "T";
        case KEY_U: return "U"; case KEY_V: return "V"; case KEY_W: return "W"; case KEY_X: return "X";
        case KEY_Y: return "Y"; case KEY_Z: return "Z";
        case KEY_0: return "0"; case KEY_1: return "1"; case KEY_2: return "2"; case KEY_3: return "3";
        case KEY_4: return "4"; case KEY_5: return "5"; case KEY_6: return "6"; case KEY_7: return "7";
        case KEY_8: return "8"; case KEY_9: return "9";
        case KEY_SPACE: return "Space";
        case KEY_TAB: return "Tab";
        case KEY_ENTER: return "Enter";
        case KEY_ESC: return "Esc";
        case KEY_BACKSPACE: return "Backspace";
        case KEY_EQUAL: case KEY_KPPLUS: return "+";
        case KEY_MINUS: case KEY_KPMINUS: return "-";
        case KEY_LEFTBRACE: return "[";
        case KEY_RIGHTBRACE: return "]";
        case KEY_LEFTALT: case KEY_RIGHTALT: return "Alt";
        case KEY_LEFTCTRL: case KEY_RIGHTCTRL: return "Ctrl";
        case KEY_LEFTSHIFT: case KEY_RIGHTSHIFT: return "Shift";
        case KEY_F1: return "F1"; case KEY_F2: return "F2"; case KEY_F3: return "F3"; case KEY_F4: return "F4";
        case KEY_F5: return "F5"; case KEY_F6: return "F6"; case KEY_F7: return "F7"; case KEY_F8: return "F8";
        case KEY_F9: return "F9"; case KEY_F10: return "F10"; case KEY_F11: return "F11"; case KEY_F12: return "F12";
        default: return QString("Key%1").arg(code);
    }
}

QString humanEvdevKeyLabel(const QString& sig) {
    if (!sig.startsWith("k:")) return QString();
    const QStringList parts = sig.split(':');
    if (parts.size() < 3) return QString();
    const int code = parts[1].toInt();
    const QString mods = parts[2];
    const bool c = mods.contains("c1");
    const bool a = mods.contains("a1");
    const bool s = mods.contains("s1");
    QStringList out;
    if (c && code != KEY_LEFTCTRL && code != KEY_RIGHTCTRL) out << "Ctrl";
    if (a && code != KEY_LEFTALT && code != KEY_RIGHTALT) out << "Alt";
    if (s && code != KEY_LEFTSHIFT && code != KEY_RIGHTSHIFT) out << "Shift";
    out << evdevKeyCodeName(code);
    return out.join('+');
}

static const QVector<std::pair<int, QString>>& defaultPadKeyFallback() {
    static const QVector<std::pair<int, QString>> list = {
        {0, formatEvdevKeySignature(KEY_B, false, false, false)},
        {1, formatEvdevKeySignature(KEY_E, false, false, false)},
        {2, formatEvdevKeySignature(KEY_LEFTALT, false, false, false)},
        {3, formatEvdevKeySignature(KEY_SPACE, false, false, false)},
        {4, formatEvdevKeySignature(KEY_S, true, false, false)},
        {5, formatEvdevKeySignature(KEY_Z, true, false, false)},
        {6, formatEvdevKeySignature(KEY_EQUAL, true, false, false)},
        {7, formatEvdevKeySignature(KEY_MINUS, true, false, false)},
    };
    return list;
}

void TabletPadWatcher::closeAll() {
    for (int fd : kbdFds_) {
        if (fd >= 0) ::ioctl(fd, EVIOCGRAB, 0);
    }
    kbdFds_.clear();
    for (auto* obj : notifiers_) {
        if (obj) {
            obj->deleteLater();
        }
    }
    notifiers_.clear();
    for (int fd : fds_) {
        if (fd >= 0) ::close(fd);
    }
    fds_.clear();
    modCtrl_ = modAlt_ = modShift_ = false;
    altSoloBtnIdx_ = -1;
}

void TabletPadWatcher::updateGrabs() {
    const int grab = (windowActive_ || capturing_) ? 1 : 0;
    for (int fd : kbdFds_) {
        if (fd >= 0) ::ioctl(fd, EVIOCGRAB, grab);
    }
}

void TabletPadWatcher::setWindowActive(bool active) {
    if (windowActive_ == active) return;
    windowActive_ = active;
    updateGrabs();
}

void TabletPadWatcher::setPadKeySignatures(const QStringList& sigs) {
    padKeySigs_ = sigs;
}

void TabletPadWatcher::startCapture() {
    capturing_ = true;
    updateGrabs();
}

void TabletPadWatcher::stopCapture() {
    capturing_ = false;
    updateGrabs();
}

void TabletPadWatcher::setEnabled(bool enabled, const QStringList& eventNodes) {
    closeAll();
    if (!enabled) return;

    for (const QString& node : eventNodes) {
        const int fd = ::open(node.toLocal8Bit().constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        fds_.append(fd);

        char nameBuf[128] = {};
        bool isKbd = false;
        if (::ioctl(fd, EVIOCGNAME(sizeof(nameBuf) - 1), nameBuf) >= 0) {
            const QString n = QString::fromUtf8(nameBuf);
            if (n.contains("Keyboard", Qt::CaseInsensitive)) {
                isKbd = true;
                kbdFds_.append(fd);
            }
        }
        auto* sn = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(sn, &QSocketNotifier::activated, this, [this, fd, isKbd]() { handleFdReadable(fd, isKbd); });
        notifiers_.append(sn);
    }
    updateGrabs();
}

void TabletPadWatcher::handleFdReadable(int fd, bool isKeyboardNode) {
    struct input_event ev {};
    while (::read(fd, &ev, sizeof(ev)) == static_cast<ssize_t>(sizeof(ev))) {
        if (ev.type != EV_KEY) continue;
        if (ev.value != 0 && ev.value != 1) continue;  // ignore auto-repeat (value == 2)
        processKeyEvent(ev.code, ev.value == 1, isKeyboardNode);
    }
}

void TabletPadWatcher::processKeyEvent(int code, bool pressed, bool isKeyboardNode) {
    if (code >= BTN_0 && code <= BTN_9) {
        if (capturing_) return;
        emit tabletPadButtonEvent(code - BTN_0, pressed);
        return;
    }
    if (code == BTN_STYLUS) { emit stylusButtonEvent(0, pressed); return; }
    if (code == BTN_STYLUS2) { emit stylusButtonEvent(1, pressed); return; }
    if (code == BTN_STYLUS3) { emit stylusButtonEvent(2, pressed); return; }

    if (!isKeyboardNode) return;

    if (code == KEY_LEFTCTRL || code == KEY_RIGHTCTRL) {
        modCtrl_ = pressed;
        if (pressed) altSoloBtnIdx_ = -1;
        return;
    }
    if (code == KEY_LEFTSHIFT || code == KEY_RIGHTSHIFT) {
        modShift_ = pressed;
        if (pressed) altSoloBtnIdx_ = -1;
        return;
    }

    auto resolveButtonIdx = [this](const QString& sig, int keyCode) -> int {
        for (int i = 0; i < padKeySigs_.size(); ++i) {
            if (!padKeySigs_[i].isEmpty() && padKeySigs_[i] == sig) return i;
        }
        // Fallback for common unconfigured virtual-keyboard express keys
        const int normCode = (keyCode == KEY_KPPLUS) ? KEY_EQUAL
                             : (keyCode == KEY_KPMINUS) ? KEY_MINUS
                             : (keyCode == KEY_RIGHTALT) ? KEY_LEFTALT
                                                         : keyCode;
        const QString normSig = formatEvdevKeySignature(normCode, modCtrl_, modAlt_, modShift_);
        for (const auto& pair : defaultPadKeyFallback()) {
            const int idx = pair.first;
            if (idx < padKeySigs_.size() && !padKeySigs_[idx].isEmpty()) continue;  // user bound a different key to this button
            if (pair.second == sig || pair.second == normSig) return idx;
        }
        return -1;
    };

    if (code == KEY_LEFTALT || code == KEY_RIGHTALT) {
        modAlt_ = pressed;
        const QString sig = formatEvdevKeySignature(KEY_LEFTALT, false, false, false);
        if (pressed && !modCtrl_ && !modShift_) {
            if (capturing_) {
                capturing_ = false;
                updateGrabs();
                emit padKeyCaptured(sig, humanEvdevKeyLabel(sig));
                return;
            }
            altSoloBtnIdx_ = resolveButtonIdx(sig, KEY_LEFTALT);
            if (altSoloBtnIdx_ >= 0) emit tabletPadButtonEvent(altSoloBtnIdx_, true);
        } else if (!pressed && altSoloBtnIdx_ >= 0) {
            const int idx = altSoloBtnIdx_;
            altSoloBtnIdx_ = -1;
            emit tabletPadButtonEvent(idx, false);
        }
        return;
    }

    altSoloBtnIdx_ = -1;
    const QString sig = formatEvdevKeySignature(code, modCtrl_, modAlt_, modShift_);
    if (capturing_) {
        if (pressed) {
            capturing_ = false;
            updateGrabs();
            emit padKeyCaptured(sig, humanEvdevKeyLabel(sig));
        }
        return;
    }

    const int idx = resolveButtonIdx(sig, code);
    if (idx >= 0) emit tabletPadButtonEvent(idx, pressed);
}

}  // namespace slate
