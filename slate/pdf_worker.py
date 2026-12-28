"""Background PDF importer using pdftoppm + pdfinfo without blocking the UI thread."""

from __future__ import annotations

import base64
import re
import subprocess
import tempfile
from pathlib import Path

from PyQt6.QtCore import QBuffer, QIODevice, QThread, pyqtSignal
from PyQt6.QtGui import QImage


def get_pdf_page_count(pdf_path: str) -> int:
    try:
        res = subprocess.run(["pdfinfo", pdf_path], capture_output=True, text=True, timeout=10)
        if res.returncode == 0:
            m = re.search(r"^Pages:\s*(\d+)", res.stdout, re.MULTILINE)
            if m:
                return int(m.group(1))
    except Exception:
        pass
    return 0


class PdfImportWorker(QThread):
    """Renders PDF pages one by one off the main thread and emits ready image payloads."""

    progress = pyqtSignal(int, int)  # done, total
    pageReady = pyqtSignal(int, int, int, str)  # page_num, width, height, base64_png_or_jpg
    finishedOk = pyqtSignal(int)
    failed = pyqtSignal(str)

    def __init__(self, pdf_path: str, dpi: int = 120, max_width: int = 1400, parent=None) -> None:
        super().__init__(parent)
        self.pdf_path = pdf_path
        self.dpi = dpi
        self.max_width = max_width
        self._cancelled = False

    def cancel(self) -> None:
        self._cancelled = True

    def run(self) -> None:
        total = get_pdf_page_count(self.pdf_path)
        if total <= 0:
            self.failed.emit("Could not read PDF page count (is pdfinfo/pdftoppm installed?).")
            return

        imported = 0
        with tempfile.TemporaryDirectory(prefix="slate_pdf_") as tmpdir:
            for page_num in range(1, total + 1):
                if self._cancelled:
                    break
                prefix = str(Path(tmpdir) / f"p{page_num}")
                res = subprocess.run(
                    [
                        "pdftoppm",
                        "-jpeg",
                        "-jpegopt", "quality=86",
                        "-r", str(self.dpi),
                        "-f", str(page_num),
                        "-l", str(page_num),
                        self.pdf_path,
                        prefix,
                    ],
                    capture_output=True,
                )
                if res.returncode != 0:
                    continue
                matches = sorted(Path(tmpdir).glob(f"p{page_num}*.jpg"))
                if not matches:
                    continue
                jpg_path = matches[0]
                img = QImage(str(jpg_path))
                if img.isNull():
                    jpg_path.unlink(missing_ok=True)
                    continue
                if img.width() > self.max_width:
                    img = img.scaledToWidth(self.max_width)
                buf = QBuffer()
                buf.open(QIODevice.OpenModeFlag.WriteOnly)
                img.save(buf, "JPG", 85)
                b64 = base64.b64encode(bytes(buf.data())).decode("ascii")
                w, h = img.width(), img.height()
                jpg_path.unlink(missing_ok=True)
                imported += 1
                self.pageReady.emit(page_num, w, h, b64)
                self.progress.emit(imported, total)

        self.finishedOk.emit(imported)
