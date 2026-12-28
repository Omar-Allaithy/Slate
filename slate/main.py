"""Entry point for Slate Infinite Whiteboard."""

from pathlib import Path
import sys
from PyQt6.QtGui import QIcon
from PyQt6.QtWidgets import QApplication
from .ui import SlateMainWindow


def main() -> int:
    app = QApplication(sys.argv)
    app.setApplicationName("Slate")
    app.setDesktopFileName("slate-whiteboard")
    icon_path = Path.home() / ".local/share/icons/hicolor/256x256/apps/slate-whiteboard.png"
    if icon_path.exists():
        app.setWindowIcon(QIcon(str(icon_path)))
    win = SlateMainWindow()
    win.show()
    return app.exec()


if __name__ == "__main__":
    raise SystemExit(main())
