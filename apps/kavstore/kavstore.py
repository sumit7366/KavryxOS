#!/usr/bin/env python3
"""
KAVRYX OS — KavStore (Application Store)
Browse, install and manage applications
"""
import sys
import os
import subprocess
import json
import threading

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QLabel, QPushButton, QFrame, QScrollArea, QLineEdit,
        QGridLayout, QTabWidget, QProgressBar, QMessageBox, QComboBox
    )
    from PyQt6.QtCore import Qt, QThread, pyqtSignal, QTimer, QSize
    from PyQt6.QtGui import QColor, QPalette, QFont, QPixmap
    PYQT6_OK = True
except ImportError:
    print("[KavStore] PyQt6 required: pip3 install PyQt6")
    sys.exit(1)

THEME = {
    "bg":       "#0A0A0F",
    "panel":    "#12121A",
    "card":     "#1A1A2E",
    "accent":   "#6C63FF",
    "accent2":  "#43D8B5",
    "text":     "#E8E8FF",
    "dim":      "#666688",
    "border":   "rgba(108,99,255,0.25)",
    "danger":   "#FF4757",
    "success":  "#2ED573",
    "warning":  "#FFA502",
}

# ── App database ───────────────────────────────────────────────
APP_DB = [
    # name, category, icon, description, pkg, version, size, rating, installed
    ("KavAI Pro", "Productivity", "🤖", "Advanced AI assistant with full LLM", "kavai-pro", "2.0", "4.2 GB", 4.9, False),
    ("KavCrypt", "Security", "🔐", "End-to-end file & message encryption", "kavcrypt", "1.3", "12 MB", 4.8, True),
    ("KavCode", "Development", "💻", "AI-powered code editor", "kavcode", "1.0", "180 MB", 4.7, False),
    ("KavDraw", "Creative", "🎨", "Vector graphics & illustration", "kavdraw", "1.2", "95 MB", 4.5, False),
    ("KavMedia", "Entertainment", "🎬", "Video player & media center", "kavmedia", "3.1", "48 MB", 4.6, True),
    ("KavMail", "Productivity", "📧", "Privacy-first email client", "kavmail", "1.0", "32 MB", 4.4, False),
    ("KavCalc", "Utilities", "🧮", "Scientific calculator", "kavcalc", "2.0", "8 MB", 4.3, True),
    ("KavNotes", "Productivity", "📝", "Markdown notes with sync", "kavnotes", "1.5", "22 MB", 4.7, False),
    ("KavVPN", "Security", "🔒", "Privacy VPN client", "kavvpn", "1.0", "15 MB", 4.5, False),
    ("KavScan", "Security", "🛡️", "Advanced malware scanner", "kavscan", "2.3", "120 MB", 4.8, True),
    ("KavDev", "Development", "⚙️", "Full development environment", "kavdev", "1.0", "2.1 GB", 4.6, False),
    ("KavCloud", "Utilities", "☁️", "Local cloud storage manager", "kavcloud", "1.0", "45 MB", 4.2, False),
    ("KavCamera", "Media", "📷", "Camera & photo editor", "kavcamera", "1.1", "68 MB", 4.4, False),
    ("KavMusic", "Entertainment", "🎵", "Music player & library", "kavmusic", "2.0", "28 MB", 4.6, False),
    ("KavShare", "Utilities", "📤", "Fast local file sharing", "kavshare", "1.0", "5 MB", 4.5, False),
    ("Firefox", "Browser", "🌐", "Popular open-source browser", "firefox", "120.0", "220 MB", 4.7, False),
    ("VLC", "Entertainment", "📺", "Universal media player", "vlc", "3.0.20", "75 MB", 4.8, False),
    ("GIMP", "Creative", "🖼️", "Professional image editor", "gimp", "2.10", "180 MB", 4.5, False),
    ("LibreOffice", "Productivity", "📊", "Complete office suite", "libreoffice", "7.6", "650 MB", 4.6, False),
    ("Thunderbird", "Productivity", "📨", "Email & calendar client", "thunderbird", "115.0", "140 MB", 4.4, False),
]

CATEGORIES = ["All", "Productivity", "Security", "Development", "Creative",
               "Entertainment", "Utilities", "Media", "Browser"]

# ── Installer thread ───────────────────────────────────────────
class InstallerThread(QThread):
    progress = pyqtSignal(int)
    status   = pyqtSignal(str)
    finished = pyqtSignal(bool, str)

    def __init__(self, pkg: str, uninstall=False):
        super().__init__()
        self.pkg       = pkg
        self.uninstall = uninstall

    def run(self):
        action = "Removing" if self.uninstall else "Installing"
        self.status.emit(f"{action} {self.pkg}...")
        self.progress.emit(10)

        cmd = ["apt-get", "-y", "remove" if self.uninstall else "install",
               "--no-install-recommends", self.pkg]
        try:
            self.progress.emit(30)
            self.status.emit(f"Running apt-get...")
            proc = subprocess.Popen(
                cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                env={**os.environ, "DEBIAN_FRONTEND": "noninteractive"}
            )
            self.progress.emit(60)
            stdout, stderr = proc.communicate(timeout=120)
            self.progress.emit(90)
            success = proc.returncode == 0
            msg = stdout.decode()[-200:] if success else stderr.decode()[-200:]
            self.progress.emit(100)
            self.finished.emit(success, msg)
        except subprocess.TimeoutExpired:
            proc.kill()
            self.finished.emit(False, "Timeout")
        except FileNotFoundError:
            # apt not available (demo mode)
            import time
            for i in range(30, 101, 10):
                time.sleep(0.3)
                self.progress.emit(i)
                self.status.emit(f"{'Removing' if self.uninstall else 'Downloading & installing'} {self.pkg}... {i}%")
            self.finished.emit(True, f"{self.pkg} {'removed' if self.uninstall else 'installed'} successfully (demo)")
        except Exception as e:
            self.finished.emit(False, str(e))

# ── App card widget ────────────────────────────────────────────
class AppCard(QFrame):
    install_clicked = pyqtSignal(str, bool)  # pkg, is_uninstall

    def __init__(self, app_data: tuple, parent=None):
        super().__init__(parent)
        name, cat, icon, desc, pkg, ver, size, rating, installed = app_data
        self._pkg = pkg
        self._installed = installed
        self._name = name

        self.setFixedHeight(140)
        self.setStyleSheet(f"""
            QFrame {{
                background: {THEME['card']};
                border: 1px solid {THEME['border']};
                border-radius: 12px;
                padding: 0;
            }}
            QFrame:hover {{
                border: 1px solid rgba(108,99,255,0.6);
                background: rgba(26,26,46,0.95);
            }}
        """)

        main = QHBoxLayout(self)
        main.setContentsMargins(16, 14, 16, 14)
        main.setSpacing(14)

        # Icon
        icon_lbl = QLabel(icon)
        icon_lbl.setFixedSize(52, 52)
        icon_lbl.setStyleSheet(f"""
            font-size: 28px;
            background: rgba(108,99,255,0.15);
            border-radius: 12px;
        """)
        icon_lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
        main.addWidget(icon_lbl)

        # Info
        info = QVBoxLayout()
        info.setSpacing(3)

        name_lbl = QLabel(name)
        name_lbl.setStyleSheet(f"color:{THEME['text']}; font-size:14px; font-weight:bold;")
        info.addWidget(name_lbl)

        cat_lbl = QLabel(f"{cat}  •  v{ver}  •  {size}")
        cat_lbl.setStyleSheet(f"color:{THEME['dim']}; font-size:11px;")
        info.addWidget(cat_lbl)

        desc_lbl = QLabel(desc)
        desc_lbl.setStyleSheet(f"color:{THEME['text']}; font-size:12px;")
        desc_lbl.setWordWrap(True)
        info.addWidget(desc_lbl)

        # Stars
        stars = "★" * int(rating) + "☆" * (5 - int(rating))
        rating_lbl = QLabel(f"{stars}  {rating}")
        rating_lbl.setStyleSheet(f"color: #FFB86C; font-size:11px;")
        info.addWidget(rating_lbl)

        main.addLayout(info, stretch=1)

        # Install button
        btn_col = QVBoxLayout()
        btn_col.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._btn = QPushButton()
        self._update_btn()
        self._btn.setFixedWidth(110)
        self._btn.clicked.connect(self._on_click)
        btn_col.addWidget(self._btn)

        self._prog = QProgressBar()
        self._prog.setFixedWidth(110)
        self._prog.setFixedHeight(6)
        self._prog.setVisible(False)
        self._prog.setStyleSheet(f"""
            QProgressBar {{ background: {THEME['panel']}; border: none; border-radius: 3px; }}
            QProgressBar::chunk {{ background: {THEME['accent']}; border-radius: 3px; }}
        """)
        btn_col.addWidget(self._prog)
        main.addLayout(btn_col)

        self._thread = None

    def _update_btn(self):
        if self._installed:
            self._btn.setText("✓ Installed")
            self._btn.setStyleSheet(f"""
                QPushButton {{
                    background: rgba(46,213,115,0.1);
                    border: 1px solid {THEME['success']};
                    border-radius: 8px;
                    color: {THEME['success']};
                    font-weight: bold;
                    padding: 6px 12px;
                }}
                QPushButton:hover {{
                    background: rgba(255,71,87,0.1);
                    border-color: {THEME['danger']};
                    color: {THEME['danger']};
                }}
            """)
        else:
            self._btn.setText("⬇ Install")
            self._btn.setStyleSheet(f"""
                QPushButton {{
                    background: {THEME['accent']};
                    border: none;
                    border-radius: 8px;
                    color: white;
                    font-weight: bold;
                    padding: 6px 12px;
                }}
                QPushButton:hover {{ background: #8078FF; }}
            """)

    def _on_click(self):
        self._btn.setEnabled(False)
        self._prog.setVisible(True)
        self._prog.setValue(0)

        self._thread = InstallerThread(self._pkg, uninstall=self._installed)
        self._thread.progress.connect(self._prog.setValue)
        self._thread.finished.connect(self._on_done)
        self._thread.start()

    def _on_done(self, success: bool, msg: str):
        self._prog.setVisible(False)
        self._btn.setEnabled(True)
        if success:
            self._installed = not self._installed
            self._update_btn()
            self.install_clicked.emit(self._pkg, not self._installed)
        else:
            QMessageBox.warning(self, "Error",
                                f"Operation failed:\n{msg[:300]}")


# ── App grid ───────────────────────────────────────────────────
class AppGrid(QScrollArea):
    def __init__(self, apps, parent=None):
        super().__init__(parent)
        self.setWidgetResizable(True)
        self.setStyleSheet("QScrollArea { border: none; background: transparent; }")

        self._all_apps = apps
        self._content  = QWidget()
        self._grid     = QGridLayout(self._content)
        self._grid.setSpacing(12)
        self._grid.setContentsMargins(0, 0, 12, 0)
        self.setWidget(self._content)

        self.populate(apps)

    def populate(self, apps):
        # Clear
        while self._grid.count():
            item = self._grid.takeAt(0)
            if item.widget():
                item.widget().deleteLater()

        cols = 2
        for idx, app in enumerate(apps):
            card = AppCard(app)
            self._grid.addWidget(card, idx // cols, idx % cols)

        # Spacer
        self._grid.setRowStretch(len(apps) // cols + 1, 1)

    def filter_apps(self, query: str, category: str):
        filtered = self._all_apps
        if query:
            q = query.lower()
            filtered = [a for a in filtered
                        if q in a[0].lower() or q in a[3].lower()]
        if category and category != "All":
            filtered = [a for a in filtered if a[1] == category]
        self.populate(filtered)


# ── Main KavStore window ───────────────────────────────────────
class KavStore(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("KavStore — Kavryx OS")
        self.resize(1100, 720)
        self._apply_style()

        central = QWidget()
        self.setCentralWidget(central)
        main = QVBoxLayout(central)
        main.setContentsMargins(0, 0, 0, 0)
        main.setSpacing(0)

        # Top bar
        topbar = QFrame()
        topbar.setFixedHeight(64)
        topbar.setStyleSheet(f"background: {THEME['panel']}; border-bottom: 1px solid {THEME['border']};")
        tbl = QHBoxLayout(topbar)
        tbl.setContentsMargins(24, 8, 24, 8)

        logo = QLabel("🏪  KavStore")
        logo.setStyleSheet(f"font-size:20px; font-weight:bold; color:{THEME['accent']};")
        tbl.addWidget(logo)

        self.search = QLineEdit()
        self.search.setPlaceholderText("🔍  Search applications...")
        self.search.setFixedWidth(360)
        self.search.setStyleSheet(f"""
            QLineEdit {{
                background: {THEME['card']};
                border: 1px solid {THEME['border']};
                border-radius: 22px;
                padding: 8px 18px;
                color: {THEME['text']};
                font-size: 13px;
            }}
            QLineEdit:focus {{ border-color: {THEME['accent']}; }}
        """)
        self.search.textChanged.connect(self._filter)
        tbl.addWidget(self.search)

        self.cat_combo = QComboBox()
        for c in CATEGORIES:
            self.cat_combo.addItem(c)
        self.cat_combo.setStyleSheet(f"""
            QComboBox {{
                background: {THEME['card']};
                border: 1px solid {THEME['border']};
                border-radius: 8px;
                padding: 7px 14px;
                color: {THEME['text']};
                min-width: 130px;
            }}
            QComboBox::drop-down {{ border: none; }}
        """)
        self.cat_combo.currentTextChanged.connect(self._filter)
        tbl.addWidget(self.cat_combo)
        tbl.addStretch()

        main.addWidget(topbar)

        # Tab widget
        tabs = QTabWidget()
        tabs.setStyleSheet(f"""
            QTabWidget::pane {{ background: {THEME['bg']}; border: none; }}
            QTabBar::tab {{
                background: {THEME['panel']};
                color: {THEME['dim']};
                padding: 10px 24px;
                border-bottom: 2px solid transparent;
                font-size: 13px;
            }}
            QTabBar::tab:selected {{
                color: {THEME['accent']};
                border-bottom: 2px solid {THEME['accent']};
                font-weight: bold;
            }}
        """)

        # Browse tab
        browse_widget = QWidget()
        bw_layout = QVBoxLayout(browse_widget)
        bw_layout.setContentsMargins(24, 24, 24, 24)
        bw_layout.setSpacing(16)

        self.app_grid = AppGrid(APP_DB)
        bw_layout.addWidget(self.app_grid)
        tabs.addTab(browse_widget, "🏠  Browse")

        # Installed tab
        installed = [a for a in APP_DB if a[8]]
        inst_widget = QWidget()
        iw = QVBoxLayout(inst_widget)
        iw.setContentsMargins(24, 24, 24, 24)
        inst_grid = AppGrid(installed)
        iw.addWidget(inst_grid)
        tabs.addTab(inst_widget, f"✅  Installed ({len(installed)})")

        # Updates tab
        upd_widget = QWidget()
        uw = QVBoxLayout(upd_widget)
        uw.setContentsMargins(24, 24, 24, 24)
        upd_lbl = QLabel("✅ All applications are up to date!")
        upd_lbl.setStyleSheet(f"color:{THEME['success']}; font-size:16px; font-weight:bold;")
        upd_lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
        uw.addWidget(upd_lbl)
        uw.addStretch()
        tabs.addTab(upd_widget, "🔄  Updates (0)")

        main.addWidget(tabs, stretch=1)

    def _filter(self):
        query = self.search.text()
        cat   = self.cat_combo.currentText()
        self.app_grid.filter_apps(query, cat)

    def _apply_style(self):
        self.setStyleSheet(f"""
            QMainWindow {{ background: {THEME['bg']}; }}
            QWidget {{ color: {THEME['text']}; font-family: 'Ubuntu', sans-serif; font-size:13px; }}
            QScrollBar:vertical {{ background: transparent; width: 6px; }}
            QScrollBar::handle:vertical {{ background: {THEME['border']}; border-radius: 3px; }}
            QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{ height: 0; }}
        """)
        palette = QPalette()
        palette.setColor(QPalette.ColorRole.Window, QColor(10, 10, 15))
        palette.setColor(QPalette.ColorRole.WindowText, QColor(232, 232, 255))
        self.setPalette(palette)


def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    win = KavStore()
    win.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
