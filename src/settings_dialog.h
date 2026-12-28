#pragma once

#include "theme.h"
#include <QDialog>
#include <QVariantMap>

namespace slate {

class SlateSettingsDialog : public QDialog {
    Q_OBJECT

public:
    explicit SlateSettingsDialog(const QVariantMap& prefs, const ThemePalette& theme, QWidget* parent = nullptr);
    QVariantMap resultPrefs() const { return prefs_; }

private:
    QVariantMap prefs_;
    ThemePalette theme_;
};

}  // namespace slate
