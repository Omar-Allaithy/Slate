#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <utility>

namespace slate {

struct TabletDeviceInfo {
    bool connected = false;
    QString name;
    QString bus;
    QString vendorId;
    QString productId;
    int tabletButtonCount = 0;
    int penButtonCount = 0;
    bool rubberIsPenBtn2 = false;
    bool hasVirtualPadKeyboard = false;
    QStringList eventNodes;
};

struct TabletActionDef {
    QString key;
    QString label;
    bool isHoldTool = false;
};

const QVector<TabletActionDef>& tabletActionDefs();
QStringList defaultPenButtonActions();
QStringList defaultTabletButtonActions();
QString formatEvdevKeySignature(int code, bool ctrl, bool alt, bool shift);
QString humanEvdevKeyLabel(const QString& sig);

// Scans sysfs (/sys/class/input), libwacom .tablet/.stylus database, and Qt QInputDevice
TabletDeviceInfo detectGraphicsTablet(const QString& sysInputRoot = QStringLiteral("/sys/class/input"),
                                      const QString& libwacomDir = QStringLiteral("/usr/share/libwacom"));

// Pure parser exposed for deterministic unit tests
bool parseLibwacomTabletText(const QString& text,
                             const QString& expectedBus,
                             const QString& expectedVid,
                             const QString& expectedPid,
                             const QString& stylusDbText,
                             TabletDeviceInfo& out);

class TabletPadWatcher : public QObject {
    Q_OBJECT

public:
    explicit TabletPadWatcher(QObject* parent = nullptr);
    ~TabletPadWatcher() override;

    void setEnabled(bool enabled, const QStringList& eventNodes);
    void setWindowActive(bool active);
    void setPadKeySignatures(const QStringList& sigs);
    void startCapture();
    void stopCapture();
    bool isActive() const { return !fds_.isEmpty(); }
    void processKeyEvent(int code, bool pressed, bool isKeyboardNode);

signals:
    void tabletPadButtonEvent(int buttonIndex, bool pressed);
    void stylusButtonEvent(int buttonIndex, bool pressed);
    void padKeyCaptured(const QString& signature, const QString& label);

private:
    void closeAll();
    void updateGrabs();
    void handleFdReadable(int fd, bool isKeyboardNode);

    QVector<int> fds_;
    QVector<int> kbdFds_;
    QVector<QObject*> notifiers_;
    QStringList padKeySigs_;
    bool windowActive_ = true;
    bool capturing_ = false;
    bool modCtrl_ = false;
    bool modAlt_ = false;
    bool modShift_ = false;
    int altSoloBtnIdx_ = -1;
};

}  // namespace slate
