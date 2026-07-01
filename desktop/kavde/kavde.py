#!/usr/bin/env python3
"""
KAVRYX OS — KavDE (Desktop Environment)
Dark glassmorphic UI with KavDock, KavLauncher, wallpaper, taskbar
Built with PyQt6
"""

import sys
import os
import subprocess
import datetime
import threading
from pathlib import Path

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QLabel, QPushButton,
        QHBoxLayout, QVBoxLayout, QFrame, QStackedWidget, QLineEdit,
        QGridLayout, QScrollArea, QSizePolicy, QSystemTrayIcon,
        QMenu, QGraphicsBlurEffect, QDialog
    )
    from PyQt6.QtCore import (
        Qt, QTimer, QPoint, QSize, QRect, QThread, pyqtSignal,
        QPropertyAnimation, QEasingCurve, QByteArray
    )
    from PyQt6.QtGui import (
        QColor, QPainter, QLinearGradient, QFont, QFontDatabase,
        QPixmap, QIcon, QPalette, QCursor, QBrush, QPen,
        QGuiApplication, QImage, QRadialGradient
    )
    PYQT6_AVAILABLE = True
except ImportError:
    PYQT6_AVAILABLE = False
    print("[KavDE] PyQt6 not available — install: pip3 install PyQt6")
    sys.exit(1)

# ── Theme constants ───────────────────────────────────────────
THEME = {
    "bg_dark":        "#0A0A0F",
    "bg_panel":       "#12121A",
    "bg_glass":       "rgba(20,20,35,0.85)",
    "bg_card":        "#1A1A2E",
    "accent":         "#6C63FF",
    "accent2":        "#FF6584",
    "accent3":        "#43D8B5",
    "text_primary":   "#E8E8FF",
    "text_secondary": "#8888AA",
    "text_dim":       "#44445A",
    "border":         "rgba(108,99,255,0.25)",
    "border_hover":   "rgba(108,99,255,0.6)",
    "glass_bg":       "rgba(255,255,255,0.04)",
    "glass_hover":    "rgba(255,255,255,0.08)",
    "shadow":         "rgba(0,0,0,0.8)",
    "danger":         "#FF4757",
    "warning":        "#FFA502",
    "success":        "#2ED573",
}

FONT_SIZES = {
    "xs":   9,
    "sm":   11,
    "md":   13,
    "lg":   16,
    "xl":   20,
    "xxl":  28,
    "hero": 40,
}

# ── Glass Widget Base ─────────────────────────────────────────
class GlassWidget(QFrame):
    def __init__(self, parent=None, radius=12):
        super().__init__(parent)
        self._radius = radius
        self.setStyleSheet(f"""
            QFrame {{
                background: {THEME['glass_bg']};
                border: 1px solid {THEME['border']};
                border-radius: {radius}px;
            }}
            QFrame:hover {{
                background: {THEME['glass_hover']};
                border: 1px solid {THEME['border_hover']};
            }}
        """)

# ── Clock Widget ──────────────────────────────────────────────
class ClockWidget(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(16, 4, 16, 4)
        layout.setSpacing(0)

        self.time_label = QLabel()
        self.date_label = QLabel()

        self.time_label.setStyleSheet(f"""
            color: {THEME['text_primary']};
            font-size: {FONT_SIZES['md']}px;
            font-weight: bold;
            font-family: 'JetBrains Mono', monospace;
        """)
        self.date_label.setStyleSheet(f"""
            color: {THEME['text_secondary']};
            font-size: {FONT_SIZES['xs']}px;
            font-family: monospace;
        """)
        self.time_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self.date_label.setAlignment(Qt.AlignmentFlag.AlignCenter)

        layout.addWidget(self.time_label)
        layout.addWidget(self.date_label)

        timer = QTimer(self)
        timer.timeout.connect(self.update_time)
        timer.start(1000)
        self.update_time()

    def update_time(self):
        now = datetime.datetime.now()
        self.time_label.setText(now.strftime("%H:%M:%S"))
        self.date_label.setText(now.strftime("%a, %d %b %Y"))

# ── System Stats Widget ───────────────────────────────────────
class StatsWidget(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        layout = QHBoxLayout(self)
        layout.setContentsMargins(12, 0, 12, 0)
        layout.setSpacing(16)

        self.cpu_label  = self._stat_label("CPU", "0%",  THEME["accent"])
        self.mem_label  = self._stat_label("RAM", "0%",  THEME["accent3"])
        self.bat_label  = self._stat_label("BAT", "?%",  THEME["accent2"])

        layout.addWidget(self.cpu_label)
        layout.addWidget(self.mem_label)
        layout.addWidget(self.bat_label)

        timer = QTimer(self)
        timer.timeout.connect(self.update_stats)
        timer.start(3000)
        self.update_stats()

    def _stat_label(self, name, value, color):
        w = QWidget()
        lay = QVBoxLayout(w)
        lay.setContentsMargins(0,0,0,0)
        lay.setSpacing(0)
        lbl_name = QLabel(name)
        lbl_name.setStyleSheet(f"color:{THEME['text_dim']}; font-size:8px; font-weight:bold;")
        lbl_name.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lbl_val  = QLabel(value)
        lbl_val.setStyleSheet(f"color:{color}; font-size:{FONT_SIZES['xs']}px; font-weight:bold;")
        lbl_val.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lay.addWidget(lbl_name)
        lay.addWidget(lbl_val)
        w.setProperty("val_label", lbl_val)
        return w

    def update_stats(self):
        try:
            import psutil
            cpu = psutil.cpu_percent()
            mem = psutil.virtual_memory().percent
            bat = psutil.sensors_battery()
            self.cpu_label.property("val_label").setText(f"{cpu:.0f}%")
            self.mem_label.property("val_label").setText(f"{mem:.0f}%")
            if bat:
                icon = "⚡" if bat.power_plugged else "🔋"
                self.bat_label.property("val_label").setText(f"{icon}{bat.percent:.0f}%")
        except Exception:
            pass

# ── Dock Button ────────────────────────────────────────────────
class DockButton(QPushButton):
    def __init__(self, icon_text, name, command, parent=None):
        super().__init__(parent)
        self.command = command
        self.setFixedSize(52, 52)
        self.setToolTip(name)
        self.setCursor(QCursor(Qt.CursorShape.PointingHandCursor))
        self.setStyleSheet(f"""
            QPushButton {{
                background: {THEME['bg_card']};
                border: 1px solid {THEME['border']};
                border-radius: 14px;
                color: {THEME['text_primary']};
                font-size: 20px;
            }}
            QPushButton:hover {{
                background: {THEME['accent']};
                border: 1px solid {THEME['accent']};
                padding-bottom: 4px;
            }}
            QPushButton:pressed {{
                background: {THEME['bg_panel']};
                padding-top: 2px;
            }}
        """)
        self.setText(icon_text)
        self.clicked.connect(self.launch)

    def launch(self):
        if self.command:
            try:
                subprocess.Popen(self.command, shell=isinstance(self.command, str),
                                 start_new_session=True)
            except Exception as e:
                print(f"[KavDock] Launch error: {e}")

# ── KavDock (taskbar at bottom) ───────────────────────────────
class KavDock(QFrame):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(72)
        self.setStyleSheet(f"""
            QFrame {{
                background: rgba(10,10,18,0.92);
                border-top: 1px solid {THEME['border']};
            }}
        """)

        layout = QHBoxLayout(self)
        layout.setContentsMargins(24, 8, 24, 8)
        layout.setSpacing(8)

        # App shortcuts
        apps = [
            ("🏠", "KavLauncher",  None),
            ("⬛", "Terminal",     ["kavterm", "--", "bash"] if self._has("kavterm") else ["xterm"]),
            ("🌐", "KavBrowser",   ["kavbrowser"]),
            ("📁", "Files",        ["kavfiles"]),
            ("⚙️", "Settings",     ["kavsettings"]),
            ("🛡️", "KavShield",    ["kavshield", "--gui"]),
            ("🤖", "KavAI",        ["python3", "/opt/kavryx/apps/kavai/kavai.py"]),
            ("🏪", "KavStore",     ["kavstore"]),
            ("📊", "Task Manager", ["kavtaskman"]),
            ("📝", "Text Editor",  ["gedit", "mousepad", "nano"]),
        ]

        for icon, name, cmd in apps:
            btn = DockButton(icon, name, cmd)
            if name == "KavLauncher":
                btn.clicked.disconnect()
                btn.clicked.connect(self.toggle_launcher)
            layout.addWidget(btn)

        layout.addStretch()

        # Clock
        layout.addWidget(ClockWidget())
        layout.addWidget(StatsWidget())

    def _has(self, cmd):
        import shutil
        return shutil.which(cmd) is not None

    def toggle_launcher(self):
        # Find parent desktop and toggle launcher
        parent = self.parent()
        if parent and hasattr(parent, "toggle_launcher"):
            parent.toggle_launcher()

# ── App Grid Item ──────────────────────────────────────────────
class AppGridItem(QWidget):
    def __init__(self, icon, name, command, parent=None):
        super().__init__(parent)
        self.command = command
        self.setFixedSize(100, 100)
        self.setCursor(QCursor(Qt.CursorShape.PointingHandCursor))
        self.setStyleSheet(f"""
            QWidget {{
                background: transparent;
                border-radius: 12px;
                padding: 8px;
            }}
            QWidget:hover {{
                background: {THEME['glass_hover']};
            }}
        """)

        layout = QVBoxLayout(self)
        layout.setContentsMargins(4, 8, 4, 4)
        layout.setSpacing(4)

        lbl_icon = QLabel(icon)
        lbl_icon.setStyleSheet(f"font-size: 28px; color: white;")
        lbl_icon.setAlignment(Qt.AlignmentFlag.AlignCenter)

        lbl_name = QLabel(name)
        lbl_name.setStyleSheet(f"""
            color: {THEME['text_primary']};
            font-size: 9px;
            font-weight: 500;
        """)
        lbl_name.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lbl_name.setWordWrap(True)

        layout.addWidget(lbl_icon)
        layout.addWidget(lbl_name)

    def mousePressEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton and self.command:
            try:
                subprocess.Popen(
                    self.command,
                    shell=isinstance(self.command, str),
                    start_new_session=True
                )
            except Exception as e:
                print(f"[KavDE] App launch error: {e}")
        super().mousePressEvent(event)

# ── KavLauncher (app grid overlay) ────────────────────────────
class KavLauncher(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint | Qt.WindowType.Popup)
        self.setAttribute(Qt.WidgetAttribute.WA_TranslucentBackground)
        self.hide()

        layout = QVBoxLayout(self)
        layout.setContentsMargins(24, 24, 24, 24)
        layout.setSpacing(16)

        # Search bar
        self.search = QLineEdit()
        self.search.setPlaceholderText("🔍  Search apps, files, AI...")
        self.search.setStyleSheet(f"""
            QLineEdit {{
                background: {THEME['bg_card']};
                border: 1px solid {THEME['border']};
                border-radius: 22px;
                padding: 10px 20px;
                color: {THEME['text_primary']};
                font-size: {FONT_SIZES['md']}px;
                font-family: 'Segoe UI', sans-serif;
            }}
            QLineEdit:focus {{
                border: 1px solid {THEME['accent']};
            }}
        """)
        self.search.textChanged.connect(self.filter_apps)
        layout.addWidget(self.search)

        # Category label
        cat_lbl = QLabel("APPLICATIONS")
        cat_lbl.setStyleSheet(f"""
            color: {THEME['text_dim']};
            font-size: 9px;
            font-weight: bold;
            letter-spacing: 2px;
        """)
        layout.addWidget(cat_lbl)

        # App grid
        scroll = QScrollArea()
        scroll.setWidgetResizable(True)
        scroll.setStyleSheet("QScrollArea { border: none; background: transparent; }")

        self.grid_widget = QWidget()
        self.grid = QGridLayout(self.grid_widget)
        self.grid.setSpacing(8)
        self.grid.setContentsMargins(0,0,0,0)

        scroll.setWidget(self.grid_widget)
        layout.addWidget(scroll)

        # All apps
        self.apps = [
            ("⬛", "Terminal",      ["kavterm"]),
            ("🌐", "Browser",       ["kavbrowser"]),
            ("📁", "Files",         ["kavfiles"]),
            ("⚙️", "Settings",      ["kavsettings"]),
            ("🛡️", "KavShield",     ["kavshield", "--gui"]),
            ("🤖", "KavAI",         ["python3", "/opt/kavryx/apps/kavai/kavai.py"]),
            ("🏪", "KavStore",       ["kavstore"]),
            ("📊", "Task Manager",  ["kavtaskman"]),
            ("📝", "Text Editor",   ["gedit"]),
            ("🎵", "Music",         ["rhythmbox"]),
            ("🎬", "Video",         ["vlc"]),
            ("🖼️", "Images",        ["eog"]),
            ("📧", "Email",         ["thunderbird"]),
            ("📅", "Calendar",      ["gnome-calendar"]),
            ("🧮", "Calculator",    ["gnome-calculator"]),
            ("🔐", "KavVault",      ["kavvault"]),
            ("📡", "Network",       ["nm-connection-editor"]),
            ("💾", "Disk Manager",  ["gnome-disks"]),
            ("🖨️", "Printers",     ["system-config-printer"]),
            ("🔧", "System Log",    ["kavterm", "-e", "journalctl", "-f"]),
        ]
        self.populate_grid(self.apps)

    def populate_grid(self, apps):
        # Clear grid
        while self.grid.count():
            item = self.grid.takeAt(0)
            if item.widget():
                item.widget().deleteLater()

        cols = 6
        for idx, (icon, name, cmd) in enumerate(apps):
            item = AppGridItem(icon, name, cmd)
            self.grid.addWidget(item, idx // cols, idx % cols)

    def filter_apps(self, text):
        if not text:
            self.populate_grid(self.apps)
        else:
            filtered = [(i, n, c) for i, n, c in self.apps
                        if text.lower() in n.lower()]
            self.populate_grid(filtered)

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing)
        rect = self.rect()
        # Glass background
        painter.setBrush(QBrush(QColor(10, 10, 20, 230)))
        painter.setPen(QPen(QColor(108, 99, 255, 60)))
        painter.drawRoundedRect(rect, 16, 16)
        super().paintEvent(event)

    def toggle(self):
        if self.isVisible():
            self.hide()
        else:
            self.show()
            self.search.clear()
            self.search.setFocus()

# ── KavTopBar ─────────────────────────────────────────────────
class KavTopBar(QFrame):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedHeight(36)
        self.setStyleSheet(f"""
            QFrame {{
                background: rgba(8,8,16,0.95);
                border-bottom: 1px solid {THEME['border']};
            }}
        """)

        layout = QHBoxLayout(self)
        layout.setContentsMargins(16, 0, 16, 0)
        layout.setSpacing(8)

        # Logo
        logo = QLabel("⬡ KAVRYX OS")
        logo.setStyleSheet(f"""
            color: {THEME['accent']};
            font-size: {FONT_SIZES['sm']}px;
            font-weight: bold;
            letter-spacing: 1px;
        """)
        layout.addWidget(logo)

        layout.addStretch()

        # Tray actions
        for label, tooltip, cmd in [
            ("🔔", "Notifications",  None),
            ("📶", "Network",        ["nm-applet"]),
            ("🔊", "Audio",          ["pavucontrol"]),
            ("🔋", "Power",          None),
        ]:
            btn = QPushButton(label)
            btn.setToolTip(tooltip)
            btn.setFixedSize(28, 28)
            btn.setStyleSheet(f"""
                QPushButton {{
                    background: transparent;
                    border: none;
                    color: white;
                    font-size: 14px;
                    border-radius: 6px;
                }}
                QPushButton:hover {{
                    background: {THEME['glass_hover']};
                }}
            """)
            layout.addWidget(btn)

# ── Desktop Wallpaper ──────────────────────────────────────────
class DesktopCanvas(QWidget):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents, False)
        self._wallpaper = None
        self._load_wallpaper()

    def _load_wallpaper(self):
        wp_paths = [
            "/usr/share/kavryx/wallpapers/phantom-default.jpg",
            "/usr/share/wallpapers/kavryx-dark.png",
            os.path.expanduser("~/.config/kavryx/wallpaper.jpg"),
        ]
        for path in wp_paths:
            if os.path.exists(path):
                self._wallpaper = QPixmap(path)
                break

    def paintEvent(self, event):
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.SmoothPixmapTransform)
        rect = self.rect()

        if self._wallpaper and not self._wallpaper.isNull():
            scaled = self._wallpaper.scaled(
                rect.size(),
                Qt.AspectRatioMode.KeepAspectRatioByExpanding,
                Qt.TransformationMode.SmoothTransformation
            )
            painter.drawPixmap(0, 0, scaled)
        else:
            # Gradient fallback wallpaper
            grad = QLinearGradient(0, 0, rect.width(), rect.height())
            grad.setColorAt(0.0, QColor(8,  8,  16))
            grad.setColorAt(0.3, QColor(15, 10, 35))
            grad.setColorAt(0.6, QColor(20, 8,  30))
            grad.setColorAt(1.0, QColor(5,  10, 25))
            painter.fillRect(rect, grad)

            # Subtle radial glow
            glow = QRadialGradient(rect.width()//2, rect.height()//2,
                                   max(rect.width(), rect.height())//2)
            glow.setColorAt(0,   QColor(108, 99, 255, 30))
            glow.setColorAt(0.5, QColor(67, 216, 181, 10))
            glow.setColorAt(1,   QColor(0, 0, 0, 0))
            painter.fillRect(rect, glow)

        # Kavryx watermark
        painter.setOpacity(0.04)
        font = QFont("Arial", 180, QFont.Weight.Bold)
        painter.setFont(font)
        painter.setPen(QColor(255, 255, 255))
        painter.drawText(rect, Qt.AlignmentFlag.AlignCenter, "K")

# ── Main Desktop Window ───────────────────────────────────────
class KavDesktop(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("Kavryx OS — Phantom Desktop")
        self.setWindowFlags(Qt.WindowType.FramelessWindowHint)

        # Full screen
        screen = QGuiApplication.primaryScreen()
        if screen:
            geom = screen.geometry()
            self.setGeometry(geom)

        # Central widget
        central = QWidget()
        self.setCentralWidget(central)
        main_layout = QVBoxLayout(central)
        main_layout.setContentsMargins(0, 0, 0, 0)
        main_layout.setSpacing(0)

        # Top bar
        self.topbar = KavTopBar()
        main_layout.addWidget(self.topbar)

        # Desktop canvas (fills remaining space)
        self.canvas = DesktopCanvas()
        main_layout.addWidget(self.canvas, stretch=1)

        # Dock at bottom
        self.dock = KavDock(self)
        main_layout.addWidget(self.dock)

        # Launcher (overlay)
        self.launcher = KavLauncher(self)
        self.launcher.setFixedSize(700, 500)

        # Connect launcher toggle
        # Find launcher button in dock and reconnect
        self._setup_launcher_btn()

        # Show
        self.show()

    def _setup_launcher_btn(self):
        """Connect the launcher button in dock to toggle_launcher"""
        for btn in self.dock.findChildren(DockButton):
            if btn.toolTip() == "KavLauncher":
                btn.clicked.disconnect()
                btn.clicked.connect(self.toggle_launcher)
                break

    def toggle_launcher(self):
        if self.launcher.isVisible():
            self.launcher.hide()
        else:
            # Position above dock center
            desk_rect = self.canvas.geometry()
            lw, lh = 700, 500
            x = (self.width() - lw) // 2
            y = self.height() - self.dock.height() - lh - 8
            self.launcher.setGeometry(x, y, lw, lh)
            self.launcher.show()
            self.launcher.raise_()

    def keyPressEvent(self, event):
        if event.key() == Qt.Key.Key_Escape:
            self.launcher.hide()
        elif event.key() == Qt.Key.Key_Super_L:
            self.toggle_launcher()
        super().keyPressEvent(event)

    def mousePressEvent(self, event):
        if self.launcher.isVisible():
            if not self.launcher.geometry().contains(event.pos()):
                self.launcher.hide()
        super().mousePressEvent(event)

# ── Entry Point ───────────────────────────────────────────────
def main():
    app = QApplication(sys.argv)
    app.setApplicationName("KavDE")
    app.setApplicationVersion("1.0-Phantom")
    app.setOrganizationName("Kavryx OS")

    # Dark palette
    palette = QPalette()
    palette.setColor(QPalette.ColorRole.Window,      QColor(10, 10, 18))
    palette.setColor(QPalette.ColorRole.WindowText,  QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Base,        QColor(18, 18, 28))
    palette.setColor(QPalette.ColorRole.Text,        QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Button,      QColor(26, 26, 46))
    palette.setColor(QPalette.ColorRole.ButtonText,  QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Highlight,   QColor(108, 99, 255))
    app.setPalette(palette)
    app.setStyle("Fusion")

    desktop = KavDesktop()
    desktop.showFullScreen()

    sys.exit(app.exec())

if __name__ == "__main__":
    main()
