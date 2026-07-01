#!/usr/bin/env python3
"""
KAVRYX OS — KavTerm (Terminal Emulator)
Dark glassmorphic terminal with tabs, transparency
"""
import sys
import os

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout,
        QHBoxLayout, QPushButton, QTabWidget, QLabel
    )
    from PyQt6.QtCore import Qt, QProcess
    from PyQt6.QtGui import QPalette, QColor, QFont
    PYQT6_OK = True
except ImportError:
    PYQT6_OK = False

try:
    from PyQt6.QtWidgets import QSizePolicy
    # Try VTE Python bindings for proper terminal emulation
    import gi
    gi.require_version('Vte', '2.91')
    from gi.repository import Vte, GLib, Gtk
    VTE_OK = True
except Exception:
    VTE_OK = False

THEME = {
    "bg":          "#0D0D1A",
    "bg_tab":      "#12121E",
    "accent":      "#6C63FF",
    "text":        "#E8E8FF",
    "text_dim":    "#555577",
    "border":      "rgba(108,99,255,0.3)",
    "green":       "#50FA7B",
    "yellow":      "#FFB86C",
    "red":         "#FF5555",
    "cyan":        "#8BE9FD",
}

TERMINAL_CSS = f"""
QMainWindow {{
    background: {THEME['bg']};
}}
QTabWidget::pane {{
    background: {THEME['bg']};
    border: 1px solid {THEME['border']};
    border-radius: 0px;
}}
QTabBar::tab {{
    background: {THEME['bg_tab']};
    color: {THEME['text_dim']};
    padding: 6px 16px;
    border: 1px solid transparent;
    border-bottom: none;
    border-top-left-radius: 6px;
    border-top-right-radius: 6px;
    font-size: 11px;
    min-width: 80px;
}}
QTabBar::tab:selected {{
    background: {THEME['bg']};
    color: {THEME['text']};
    border-color: {THEME['border']};
}}
QPushButton {{
    background: rgba(108,99,255,0.15);
    color: {THEME['text']};
    border: 1px solid {THEME['border']};
    border-radius: 6px;
    padding: 4px 10px;
    font-size: 11px;
}}
QPushButton:hover {{
    background: {THEME['accent']};
    border-color: {THEME['accent']};
}}
"""

TERMINAL_FONT = "JetBrains Mono,Fira Code,Consolas,Monospace"

class KavTermTab(QWidget):
    """A single terminal tab using QProcess + QPlainTextEdit fallback"""
    def __init__(self, shell=None, parent=None):
        super().__init__(parent)
        self.shell = shell or os.environ.get("SHELL", "/bin/bash")
        self._setup_ui()

    def _setup_ui(self):
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)

        # Use QProcess-based terminal (simplified)
        # In production: embed VTE or use QTextEdit with subprocess
        from PyQt6.QtWidgets import QPlainTextEdit
        from PyQt6.QtCore import QProcess, QProcessEnvironment

        self.output = QPlainTextEdit()
        self.output.setReadOnly(True)
        self.output.setStyleSheet(f"""
            QPlainTextEdit {{
                background: {THEME['bg']};
                color: {THEME['green']};
                font-family: {TERMINAL_FONT};
                font-size: 13px;
                border: none;
                padding: 8px;
                selection-background-color: {THEME['accent']};
            }}
        """)
        self.output.setFont(QFont("JetBrains Mono", 13))

        from PyQt6.QtWidgets import QLineEdit
        self.input_line = QLineEdit()
        self.input_line.setStyleSheet(f"""
            QLineEdit {{
                background: rgba(108,99,255,0.08);
                color: {THEME['cyan']};
                font-family: {TERMINAL_FONT};
                font-size: 13px;
                border: none;
                border-top: 1px solid {THEME['border']};
                padding: 6px 12px;
            }}
        """)
        self.input_line.setPlaceholderText("$ Enter command...")
        self.input_line.returnPressed.connect(self._run_command)

        layout.addWidget(self.output, stretch=1)
        layout.addWidget(self.input_line)

        self.process = QProcess()
        self.process.setProgram(self.shell)
        self.process.setArguments(["-i"])
        env = QProcessEnvironment.systemEnvironment()
        env.insert("TERM", "xterm-256color")
        env.insert("PS1", f"\\[\\033[1;35m\\]kavryx\\[\\033[0m\\]:\\[\\033[1;34m\\]\\w\\[\\033[0m\\]$ ")
        self.process.setProcessEnvironment(env)
        self.process.readyReadStandardOutput.connect(self._read_output)
        self.process.readyReadStandardError.connect(self._read_error)
        self.process.start()

        # Welcome message
        self.output.appendPlainText(
            "  ██╗  ██╗ █████╗ ██╗   ██╗██████╗ ██╗   ██╗██╗  ██╗\n"
            "  ██║ ██╔╝██╔══██╗██║   ██║██╔══██╗╚██╗ ██╔╝╚██╗██╔╝\n"
            "  █████╔╝ ███████║██║   ██║██████╔╝ ╚████╔╝  ╚███╔╝ \n"
            "  ██╔═██╗ ██╔══██║╚██╗ ██╔╝██╔══██╗  ╚██╔╝   ██╔██╗ \n"
            "  ██║  ██╗██║  ██║ ╚████╔╝ ██║  ██║   ██║   ██╔╝ ██╗\n"
            "  ╚═╝  ╚═╝╚═╝  ╚═╝  ╚═══╝  ╚═╝  ╚═╝   ╚═╝   ╚═╝  ╚═╝\n"
            f"  KavTerm v1.0 — Kavryx OS Phantom\n"
            f"  Shell: {self.shell}\n"
            "  ─────────────────────────────────\n"
        )

    def _run_command(self):
        cmd = self.input_line.text().strip()
        self.input_line.clear()
        if not cmd:
            return
        self.output.appendPlainText(f"\033[1;35mkavryx\033[0m:\033[1;34m~\033[0m$ {cmd}")
        if self.process.state() == QProcess.ProcessState.Running:
            self.process.write(f"{cmd}\n".encode())
        else:
            import subprocess
            try:
                result = subprocess.run(
                    cmd, shell=True, capture_output=True,
                    text=True, timeout=30,
                    cwd=os.path.expanduser("~")
                )
                if result.stdout:
                    self.output.appendPlainText(result.stdout.rstrip())
                if result.stderr:
                    self.output.appendPlainText(f"\033[31m{result.stderr.rstrip()}\033[0m")
            except subprocess.TimeoutExpired:
                self.output.appendPlainText("[Timeout]")
            except Exception as e:
                self.output.appendPlainText(f"Error: {e}")

    def _read_output(self):
        data = self.process.readAllStandardOutput().data().decode(errors="replace")
        self.output.appendPlainText(data.rstrip())

    def _read_error(self):
        data = self.process.readAllStandardError().data().decode(errors="replace")
        self.output.appendPlainText(data.rstrip())

class KavTerm(QMainWindow):
    def __init__(self):
        super().__init__()
        self.setWindowTitle("KavTerm — Kavryx OS")
        self.resize(900, 600)
        self.setStyleSheet(TERMINAL_CSS)

        central = QWidget()
        self.setCentralWidget(central)
        layout = QVBoxLayout(central)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)

        # Tab bar + controls
        bar = QWidget()
        bar.setFixedHeight(38)
        bar.setStyleSheet(f"background: {THEME['bg_tab']}; border-bottom: 1px solid {THEME['border']};")
        bar_layout = QHBoxLayout(bar)
        bar_layout.setContentsMargins(8, 4, 8, 4)
        bar_layout.setSpacing(6)

        title = QLabel("⬛  KavTerm")
        title.setStyleSheet(f"color: {THEME['accent']}; font-weight: bold; font-size: 12px;")
        bar_layout.addWidget(title)
        bar_layout.addStretch()

        for label, action in [("＋ New Tab", self.new_tab),
                               ("⊟ Min", self.showMinimized),
                               ("✕ Close", self.close)]:
            btn = QPushButton(label)
            btn.clicked.connect(action)
            bar_layout.addWidget(btn)

        layout.addWidget(bar)

        self.tabs = QTabWidget()
        self.tabs.setTabsClosable(True)
        self.tabs.tabCloseRequested.connect(self.close_tab)
        layout.addWidget(self.tabs)

        self.new_tab()

    def new_tab(self):
        tab = KavTermTab()
        idx = self.tabs.addTab(tab, f"bash {self.tabs.count()+1}")
        self.tabs.setCurrentIndex(idx)

    def close_tab(self, idx):
        if self.tabs.count() > 1:
            self.tabs.removeTab(idx)

def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    palette = QPalette()
    palette.setColor(QPalette.ColorRole.Window, QColor(13, 13, 26))
    palette.setColor(QPalette.ColorRole.WindowText, QColor(232, 232, 255))
    app.setPalette(palette)
    win = KavTerm()
    win.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
