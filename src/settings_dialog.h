#pragma once

#include "tablet_detector.h"
#include "theme.h"
#include <QDialog>
#include <QVariantMap>
#include <QVector>

class QCheckBox;
class QComboBox;
class QLabel;
class QVBoxLayout;
class QWidget;

namespace slate {

class SlateSettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme, QWidget* parent = nullptr);
    SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme, const TabletDeviceInfo& tabletOverride, QWidget* parent = nullptr);
    QVariantMap resultPrefs() const { return prefs_; }

private:
    void initUi(const TabletDeviceInfo& initialTablet);
    void populateTabletUi(const TabletDeviceInfo& info);
    void syncTabletMappingEnabled();
    void commitTabletCombosToLists();

    QVariantMap prefs_;
    ThemePalette theme_;

    // Tablet & Pen tab state (member-owned so Refresh never dangles)
    bool tabletConnected_ = false;
    QLabel* tabTitleLbl_ = nullptr;
    QLabel* tabSubLbl_ = nullptr;
    QWidget* tabletControlsBox_ = nullptr;
    QCheckBox* tabletOverrideCheck_ = nullptr;
    QWidget* tabletMapBox_ = nullptr;
    QVBoxLayout* tabletMapLay_ = nullptr;
    TabletPadWatcher* padCaptureWatcher_ = nullptr;
    int capturingPadIdx_ = -1;

    QStringList penActions_;
    QStringList penModes_;
    QStringList penActivations_;
    QStringList padActions_;
    QStringList padModes_;
    QStringList padKeySigs_;
    QVector<QComboBox*> penCombos_;
    QVector<QComboBox*> penModeCombos_;
    QVector<QComboBox*> penActCombos_;
    QVector<QComboBox*> padCombos_;
    QVector<QComboBox*> padModeCombos_;
    QVector<QPushButton*> padBindBtns_;
};

}  // namespace slate
