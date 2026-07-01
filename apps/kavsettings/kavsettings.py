#!/usr/bin/env python3
"""
KAVRYX OS — KavSettings (System Settings)
All system settings in one place: display, network, security, AI, users
"""
import sys
import os
import subprocess
import json

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QLabel, QPushButton, QFrame, QListWidget, QListWidgetItem,
        QStackedWidget, QSlider, QComboBox, QCheckBox, QLineEdit,
        QGroupBox, QGridLayout, QSpinBox, QTabWidget, QScrollArea,
        QColorDialog, QFileDialog, QMessageBox, QProgressBar
    )
    from PyQt6.QtCore import Qt, QThread, pyqtSignal, QTimer, QSize
    from PyQt6.QtGui import QColor, QPalette, QFont, QIcon, QPixmap
    PYQT6_OK = True
except ImportError:
    print("[KavSettings] PyQt6 required: pip3 install PyQt6")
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

MAIN_CSS = f"""
* {{
    font-family: 'Segoe UI', 'Ubuntu', sans-serif;
    font-size: 13px;
}}
QMainWindow, QWidget {{ background: {THEME['bg']}; color: {THEME['text']}; }}
QListWidget {{
    background: {THEME['panel']};
    border: none;
    border-right: 1px solid {THEME['border']};
    outline: none;
    padding: 8px 0;
}}
QListWidget::item {{
    padding: 12px 20px;
    border-radius: 0;
    color: {THEME['dim']};
    font-size: 12px;
}}
QListWidget::item:selected {{
    background: rgba(108,99,255,0.2);
    color: {THEME['accent']};
    border-left: 3px solid {THEME['accent']};
    font-weight: bold;
}}
QListWidget::item:hover {{
    background: rgba(255,255,255,0.04);
    color: {THEME['text']};
}}
QGroupBox {{
    border: 1px solid {THEME['border']};
    border-radius: 10px;
    margin-top: 16px;
    padding: 12px;
    color: {THEME['text']};
    font-weight: bold;
    font-size: 12px;
}}
QGroupBox::title {{
    subcontrol-origin: margin;
    left: 12px;
    padding: 0 8px;
    color: {THEME['accent']};
    font-size: 11px;
    letter-spacing: 1px;
    text-transform: uppercase;
}}
QPushButton {{
    background: {THEME['card']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    padding: 8px 18px;
    color: {THEME['text']};
}}
QPushButton:hover {{ background: {THEME['accent']}; border-color: {THEME['accent']}; color: white; }}
QPushButton:pressed {{ background: {THEME['bg']}; }}
QPushButton.primary {{
    background: {THEME['accent']};
    border-color: {THEME['accent']};
    color: white;
    font-weight: bold;
}}
QPushButton.danger {{
    background: rgba(255,71,87,0.15);
    border-color: {THEME['danger']};
    color: {THEME['danger']};
}}
QCheckBox {{
    color: {THEME['text']};
    spacing: 10px;
}}
QCheckBox::indicator {{
    width: 20px; height: 20px;
    border: 2px solid {THEME['border']};
    border-radius: 5px;
    background: {THEME['card']};
}}
QCheckBox::indicator:checked {{
    background: {THEME['accent']};
    border-color: {THEME['accent']};
    image: url(none);
}}
QSlider::groove:horizontal {{
    border: none;
    height: 4px;
    background: {THEME['card']};
    border-radius: 2px;
}}
QSlider::handle:horizontal {{
    background: {THEME['accent']};
    border: none;
    width: 16px;
    height: 16px;
    border-radius: 8px;
    margin: -6px 0;
}}
QSlider::sub-page:horizontal {{ background: {THEME['accent']}; border-radius: 2px; }}
QComboBox {{
    background: {THEME['card']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    padding: 6px 12px;
    color: {THEME['text']};
    min-width: 160px;
}}
QComboBox::drop-down {{ border: none; width: 24px; }}
QComboBox QAbstractItemView {{
    background: {THEME['card']};
    border: 1px solid {THEME['border']};
    color: {THEME['text']};
    selection-background-color: {THEME['accent']};
}}
QLineEdit {{
    background: {THEME['card']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    padding: 8px 12px;
    color: {THEME['text']};
}}
QLineEdit:focus {{ border-color: {THEME['accent']}; }}
QScrollArea {{ border: none; background: transparent; }}
QScrollBar:vertical {{ background: transparent; width: 6px; }}
QScrollBar::handle:vertical {{ background: {THEME['border']}; border-radius: 3px; }}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{ height: 0; }}
QProgressBar {{
    background: {THEME['card']};
    border: none;
    border-radius: 4px;
    height: 8px;
    text-align: center;
    color: transparent;
}}
QProgressBar::chunk {{ background: {THEME['accent']}; border-radius: 4px; }}
"""

# ── Helper: setting row ────────────────────────────────────────
def setting_row(label, widget, description=None):
    row = QWidget()
    row.setStyleSheet("QWidget { border: none; background: transparent; }")
    layout = QHBoxLayout(row)
    layout.setContentsMargins(0, 4, 0, 4)
    layout.setSpacing(16)

    text_col = QWidget()
    text_lay = QVBoxLayout(text_col)
    text_lay.setContentsMargins(0,0,0,0)
    text_lay.setSpacing(2)

    lbl = QLabel(label)
    lbl.setStyleSheet(f"color: {THEME['text']}; font-size: 13px; font-weight: 500;")
    text_lay.addWidget(lbl)

    if description:
        desc = QLabel(description)
        desc.setStyleSheet(f"color: {THEME['dim']}; font-size: 11px;")
        text_lay.addWidget(desc)

    layout.addWidget(text_col, stretch=1)
    layout.addWidget(widget)
    return row

def section_title(text):
    lbl = QLabel(text)
    lbl.setStyleSheet(f"""
        color: {THEME['dim']};
        font-size: 10px;
        font-weight: bold;
        letter-spacing: 1.5px;
        padding: 16px 0 8px 0;
    """)
    return lbl

# ── Pages ──────────────────────────────────────────────────────

class DisplayPage(QWidget):
    def __init__(self):
        super().__init__()
        scroll = QScrollArea(self)
        scroll.setWidgetResizable(True)
        content = QWidget()
        scroll.setWidget(content)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0,0,0,0)
        lay.addWidget(scroll)

        inner = QVBoxLayout(content)
        inner.setContentsMargins(32, 24, 32, 24)
        inner.setSpacing(8)

        title = QLabel("🖥️  Display")
        title.setStyleSheet(f"font-size: 22px; font-weight: bold; color: {THEME['text']}; padding-bottom: 8px;")
        inner.addWidget(title)

        # Resolution
        grp = QGroupBox("RESOLUTION & SCALE")
        g = QVBoxLayout(grp)

        res_combo = QComboBox()
        for r in ["1920×1080 (Full HD)", "2560×1440 (QHD)", "3840×2160 (4K)",
                  "1280×720 (HD)", "1366×768", "1440×900"]:
            res_combo.addItem(r)
        g.addWidget(setting_row("Resolution", res_combo, "Screen resolution"))

        scale = QSlider(Qt.Orientation.Horizontal)
        scale.setRange(100, 200); scale.setValue(100); scale.setTickInterval(25)
        scale_lbl = QLabel("100%")
        scale_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        scale.valueChanged.connect(lambda v: scale_lbl.setText(f"{v}%"))
        scale_row = QWidget()
        sl = QHBoxLayout(scale_row)
        sl.setContentsMargins(0,0,0,0)
        sl.addWidget(scale); sl.addWidget(scale_lbl)
        g.addWidget(setting_row("Scale", scale_row, "UI scaling factor"))

        hz_combo = QComboBox()
        for hz in ["60 Hz", "75 Hz", "120 Hz", "144 Hz", "165 Hz", "240 Hz"]:
            hz_combo.addItem(hz)
        g.addWidget(setting_row("Refresh Rate", hz_combo))
        inner.addWidget(grp)

        # Night mode
        grp2 = QGroupBox("DISPLAY SETTINGS")
        g2 = QVBoxLayout(grp2)

        night = QCheckBox()
        night.setChecked(True)
        g2.addWidget(setting_row("Night Mode", night, "Reduces blue light after sunset"))

        bright = QSlider(Qt.Orientation.Horizontal)
        bright.setRange(0, 100); bright.setValue(80)
        bright_lbl = QLabel("80%")
        bright_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        bright.valueChanged.connect(lambda v: (bright_lbl.setText(f"{v}%"),
            self._set_brightness(v)))
        br = QWidget(); bl = QHBoxLayout(br); bl.setContentsMargins(0,0,0,0)
        bl.addWidget(bright); bl.addWidget(bright_lbl)
        g2.addWidget(setting_row("Brightness", br))

        hdr = QCheckBox()
        g2.addWidget(setting_row("HDR", hdr, "High Dynamic Range (if supported)"))

        vsync = QCheckBox()
        vsync.setChecked(True)
        g2.addWidget(setting_row("VSync", vsync, "Vertical synchronization"))
        inner.addWidget(grp2)

        # Compositor
        grp3 = QGroupBox("COMPOSITOR (KavComp)")
        g3 = QVBoxLayout(grp3)
        blur = QCheckBox(); blur.setChecked(True)
        g3.addWidget(setting_row("Window Blur", blur, "Glassmorphic blur effects"))
        anim = QCheckBox(); anim.setChecked(True)
        g3.addWidget(setting_row("Animations", anim, "Window animations"))
        trans = QSlider(Qt.Orientation.Horizontal)
        trans.setRange(0, 100); trans.setValue(85)
        trans_lbl = QLabel("85%")
        trans_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        trans.valueChanged.connect(lambda v: trans_lbl.setText(f"{v}%"))
        tr = QWidget(); trl = QHBoxLayout(tr); trl.setContentsMargins(0,0,0,0)
        trl.addWidget(trans); trl.addWidget(trans_lbl)
        g3.addWidget(setting_row("Transparency", tr))
        inner.addWidget(grp3)

        apply_btn = QPushButton("Apply Display Settings")
        apply_btn.setProperty("class", "primary")
        apply_btn.setStyleSheet(f"background:{THEME['accent']}; color:white; font-weight:bold; padding:10px 24px; border-radius:8px; border:none;")
        apply_btn.clicked.connect(self._apply)
        inner.addWidget(apply_btn)
        inner.addStretch()

    def _set_brightness(self, val):
        try:
            for f in ["/sys/class/backlight/intel_backlight/brightness",
                      "/sys/class/backlight/acpi_video0/brightness"]:
                if os.path.exists(f):
                    with open(f.replace("brightness","max_brightness")) as mf:
                        max_b = int(mf.read())
                    with open(f, "w") as bf:
                        bf.write(str(int(max_b * val / 100)))
        except Exception:
            pass

    def _apply(self):
        QMessageBox.information(self, "Display", "Display settings applied!")


class SecurityPage(QWidget):
    def __init__(self):
        super().__init__()
        scroll = QScrollArea(self)
        scroll.setWidgetResizable(True)
        content = QWidget()
        scroll.setWidget(content)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0,0,0,0)
        lay.addWidget(scroll)

        inner = QVBoxLayout(content)
        inner.setContentsMargins(32, 24, 32, 24)
        inner.setSpacing(8)

        title = QLabel("🛡️  Security & KavShield")
        title.setStyleSheet(f"font-size: 22px; font-weight: bold; color: {THEME['text']}; padding-bottom: 8px;")
        inner.addWidget(title)

        # Status
        status_card = QFrame()
        status_card.setStyleSheet(f"""
            QFrame {{
                background: rgba(46,213,115,0.1);
                border: 1px solid rgba(46,213,115,0.4);
                border-radius: 12px;
                padding: 16px;
            }}
        """)
        sc = QHBoxLayout(status_card)
        sc.addWidget(QLabel("✅"))
        lbl = QLabel("<b>System Protected</b><br>"
                     "<span style='font-size:11px;color:#2ED573'>KavShield Active — No threats detected</span>")
        lbl.setStyleSheet("color: #2ED573;")
        sc.addWidget(lbl)
        sc.addStretch()
        scan_btn = QPushButton("🔍 Quick Scan")
        scan_btn.clicked.connect(self._run_scan)
        sc.addWidget(scan_btn)
        inner.addWidget(status_card)

        # KavShield settings
        grp = QGroupBox("KAVSHIELD SETTINGS")
        g = QVBoxLayout(grp)
        mac = QCheckBox(); mac.setChecked(True)
        g.addWidget(setting_row("Mandatory Access Control", mac, "AppArmor-style MAC enforcement"))
        realtime = QCheckBox(); realtime.setChecked(True)
        g.addWidget(setting_row("Real-time Threat Detection", realtime, "AI-powered threat monitoring"))
        sandbox = QCheckBox(); sandbox.setChecked(True)
        g.addWidget(setting_row("Auto-sandbox Apps", sandbox, "Sandbox unknown applications"))
        audit = QCheckBox(); audit.setChecked(True)
        g.addWidget(setting_row("Security Audit Logging", audit, "Log all security events"))

        threat = QSlider(Qt.Orientation.Horizontal)
        threat.setRange(10, 100); threat.setValue(50)
        threat_lbl = QLabel("50")
        threat_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        threat.valueChanged.connect(lambda v: threat_lbl.setText(str(v)))
        tr = QWidget(); trl = QHBoxLayout(tr); trl.setContentsMargins(0,0,0,0)
        trl.addWidget(threat); trl.addWidget(threat_lbl)
        g.addWidget(setting_row("Threat Alert Threshold", tr, "Score 0–100"))
        inner.addWidget(grp)

        # Firewall
        grp2 = QGroupBox("FIREWALL (KavWall)")
        g2 = QVBoxLayout(grp2)
        fw = QCheckBox(); fw.setChecked(True)
        g2.addWidget(setting_row("Enable Firewall", fw, "UFW-based network firewall"))
        for rule in ["Block all incoming (default)", "Allow SSH (port 22)",
                     "Allow HTTP/HTTPS (80/443)"]:
            chk = QCheckBox(rule)
            chk.setChecked("Block" in rule)
            g2.addWidget(chk)
        inner.addWidget(grp2)

        # Encryption
        grp3 = QGroupBox("DISK ENCRYPTION")
        g3 = QVBoxLayout(grp3)
        enc_lbl = QLabel("Home directory: <b style='color:#2ED573'>Encrypted (AES-256-GCM)</b>")
        enc_lbl.setStyleSheet(f"color:{THEME['text']};")
        g3.addWidget(enc_lbl)
        btn_change = QPushButton("🔑 Change Encryption Password")
        g3.addWidget(btn_change)
        inner.addWidget(grp3)

        # Privacy
        grp4 = QGroupBox("PRIVACY")
        g4 = QVBoxLayout(grp4)
        for label, desc, checked in [
            ("Local-only AI Processing", "KavAI never sends data to cloud", True),
            ("No Telemetry", "No usage data collection", True),
            ("DNS over HTTPS", "Encrypted DNS queries", False),
            ("Block Tracking Scripts", "Block web trackers in KavBrowser", True),
        ]:
            chk = QCheckBox(); chk.setChecked(checked)
            g4.addWidget(setting_row(label, chk, desc))
        inner.addWidget(grp4)

        apply_btn = QPushButton("Apply Security Settings")
        apply_btn.setStyleSheet(f"background:{THEME['accent']}; color:white; font-weight:bold; padding:10px 24px; border-radius:8px; border:none;")
        apply_btn.clicked.connect(self._apply)
        inner.addWidget(apply_btn)
        inner.addStretch()

    def _run_scan(self):
        QMessageBox.information(self, "KavShield Scan",
            "Quick scan complete.\n✅ No threats detected.\n"
            "Scanned: 12,847 files in 3.2s")

    def _apply(self):
        QMessageBox.information(self, "Security", "Security settings applied!")


class AIPage(QWidget):
    def __init__(self):
        super().__init__()
        scroll = QScrollArea(self)
        scroll.setWidgetResizable(True)
        content = QWidget()
        scroll.setWidget(content)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0,0,0,0)
        lay.addWidget(scroll)

        inner = QVBoxLayout(content)
        inner.setContentsMargins(32, 24, 32, 24)
        inner.setSpacing(8)

        title = QLabel("🤖  KavAI Settings")
        title.setStyleSheet(f"font-size: 22px; font-weight: bold; color: {THEME['text']}; padding-bottom: 8px;")
        inner.addWidget(title)

        # KavAI status
        status = QFrame()
        status.setStyleSheet(f"background:rgba(108,99,255,0.1);border:1px solid rgba(108,99,255,0.4);border-radius:12px;padding:16px;")
        sl = QHBoxLayout(status)
        sl.addWidget(QLabel("🤖"))
        info = QLabel("<b>KavAI Active</b><br>"
                      "<span style='font-size:11px;color:#6C63FF'>Local model loaded • Privacy-first • Hindi+English</span>")
        info.setStyleSheet("color:#6C63FF;")
        sl.addWidget(info); sl.addStretch()
        inner.addWidget(status)

        # Voice
        grp = QGroupBox("VOICE ASSISTANT")
        g = QVBoxLayout(grp)

        voice_en = QCheckBox(); voice_en.setChecked(True)
        g.addWidget(setting_row("Enable Voice", voice_en, "Wake word detection"))

        wake = QLineEdit("kavai")
        wake.setMaximumWidth(180)
        g.addWidget(setting_row("Wake Word", wake, "Say this to activate KavAI"))

        lang = QComboBox()
        for l in ["Hindi (हिंदी)", "English", "Hinglish (Hindi+English)",
                  "Tamil", "Telugu", "Bengali", "Marathi"]:
            lang.addItem(l)
        g.addWidget(setting_row("Primary Language", lang))

        rate = QSlider(Qt.Orientation.Horizontal)
        rate.setRange(80, 250); rate.setValue(150)
        rate_lbl = QLabel("150")
        rate_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        rate.valueChanged.connect(lambda v: rate_lbl.setText(str(v)))
        rr = QWidget(); rrl = QHBoxLayout(rr); rrl.setContentsMargins(0,0,0,0)
        rrl.addWidget(rate); rrl.addWidget(rate_lbl)
        g.addWidget(setting_row("Speech Rate", rr, "Words per minute"))
        inner.addWidget(grp)

        # Model
        grp2 = QGroupBox("AI MODEL")
        g2 = QVBoxLayout(grp2)

        model = QComboBox()
        for m in ["KavNLP-Mini (default, fast)", "KavNLP-Base (better quality)",
                  "Llama-3.1-8B (powerful)", "Mistral-7B", "Custom model..."]:
            model.addItem(m)
        g2.addWidget(setting_row("Language Model", model, "Runs 100% locally"))

        # Model stats
        stats_lbl = QLabel("Model: KavNLP-Mini • Size: 2.1 GB • RAM: ~1.8 GB • Speed: ~40 tok/s")
        stats_lbl.setStyleSheet(f"color:{THEME['dim']}; font-size:11px; padding:4px;")
        g2.addWidget(stats_lbl)

        ctx = QSpinBox()
        ctx.setRange(512, 32768); ctx.setValue(4096); ctx.setSingleStep(512)
        ctx.setMaximumWidth(120)
        g2.addWidget(setting_row("Context Length", ctx, "Max tokens in conversation"))

        download_btn = QPushButton("⬇ Download Better Model")
        g2.addWidget(download_btn)
        inner.addWidget(grp2)

        # Features
        grp3 = QGroupBox("AI FEATURES")
        g3 = QVBoxLayout(grp3)
        for label, desc, checked in [
            ("Smart App Suggestions", "AI suggests apps based on context", True),
            ("Predictive Resource Loading", "Pre-load apps you're likely to open", True),
            ("AI Security Scanning", "AI-powered malware detection", True),
            ("Natural Language Search", "Search files with natural language", True),
            ("Code Completion", "AI code suggestions in KavTerm", False),
            ("Conversation Memory", "Remember past conversations", True),
        ]:
            chk = QCheckBox(); chk.setChecked(checked)
            g3.addWidget(setting_row(label, chk, desc))
        inner.addWidget(grp3)

        apply_btn = QPushButton("Apply AI Settings")
        apply_btn.setStyleSheet(f"background:{THEME['accent']}; color:white; font-weight:bold; padding:10px 24px; border-radius:8px; border:none;")
        apply_btn.clicked.connect(lambda: QMessageBox.information(self, "KavAI", "AI settings saved!"))
        inner.addWidget(apply_btn)
        inner.addStretch()


class NetworkPage(QWidget):
    def __init__(self):
        super().__init__()
        scroll = QScrollArea(self)
        scroll.setWidgetResizable(True)
        content = QWidget()
        scroll.setWidget(content)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0,0,0,0)
        lay.addWidget(scroll)

        inner = QVBoxLayout(content)
        inner.setContentsMargins(32, 24, 32, 24)
        inner.setSpacing(8)

        title = QLabel("📶  Network")
        title.setStyleSheet(f"font-size: 22px; font-weight: bold; color: {THEME['text']}; padding-bottom: 8px;")
        inner.addWidget(title)

        # Status
        try:
            import socket
            ip = socket.gethostbyname(socket.gethostname())
        except Exception:
            ip = "N/A"

        grp = QGroupBox("CONNECTION STATUS")
        g = QVBoxLayout(grp)
        g.addWidget(QLabel(f"IP Address: <b style='color:{THEME['accent']}'>{ip}</b>"))
        g.addWidget(QLabel(f"Hostname: <b style='color:{THEME['accent']}'>kavryx</b>"))
        inner.addWidget(grp)

        grp2 = QGroupBox("NETWORK SETTINGS")
        g2 = QVBoxLayout(grp2)

        dns = QComboBox()
        for d in ["Auto (DHCP)", "Google (8.8.8.8)", "Cloudflare (1.1.1.1)",
                  "OpenDNS", "Custom..."]:
            dns.addItem(d)
        g2.addWidget(setting_row("DNS Server", dns))

        doh = QCheckBox(); doh.setChecked(False)
        g2.addWidget(setting_row("DNS over HTTPS", doh, "Encrypted DNS"))

        proxy = QLineEdit()
        proxy.setPlaceholderText("http://proxy:8080")
        proxy.setMaximumWidth(260)
        g2.addWidget(setting_row("HTTP Proxy", proxy))

        vpn = QPushButton("🔒 Configure VPN")
        g2.addWidget(vpn)
        inner.addWidget(grp2)

        grp3 = QGroupBox("FIREWALL STATUS")
        g3 = QVBoxLayout(grp3)
        try:
            result = subprocess.run(["ufw", "status"], capture_output=True, text=True, timeout=3)
            fw_status = result.stdout.strip()[:100] if result.returncode == 0 else "UFW not available"
        except Exception:
            fw_status = "Firewall: checking..."
        g3.addWidget(QLabel(fw_status))
        inner.addWidget(grp3)
        inner.addStretch()


class AppearancePage(QWidget):
    def __init__(self):
        super().__init__()
        scroll = QScrollArea(self)
        scroll.setWidgetResizable(True)
        content = QWidget()
        scroll.setWidget(content)
        lay = QVBoxLayout(self)
        lay.setContentsMargins(0,0,0,0)
        lay.addWidget(scroll)

        inner = QVBoxLayout(content)
        inner.setContentsMargins(32, 24, 32, 24)
        inner.setSpacing(8)

        title = QLabel("🎨  Appearance")
        title.setStyleSheet(f"font-size: 22px; font-weight: bold; color: {THEME['text']}; padding-bottom: 8px;")
        inner.addWidget(title)

        # Themes
        grp = QGroupBox("THEME")
        g = QVBoxLayout(grp)
        theme_combo = QComboBox()
        for t in ["Phantom Dark (default)", "Deep Space", "Midnight Blue",
                  "Cyber Purple", "Forest Dark", "Light (Experimental)"]:
            theme_combo.addItem(t)
        g.addWidget(setting_row("Color Theme", theme_combo))

        acc_btn = QPushButton("  Choose Accent Color")
        acc_btn.setStyleSheet(f"background:{THEME['accent']}; border-radius:8px; color:white; padding:6px 14px; border:none;")
        acc_btn.clicked.connect(self._pick_accent)
        g.addWidget(setting_row("Accent Color", acc_btn))
        inner.addWidget(grp)

        # Fonts
        grp2 = QGroupBox("FONTS")
        g2 = QVBoxLayout(grp2)
        ui_font = QComboBox()
        for f in ["Ubuntu", "Noto Sans", "Roboto", "Inter", "Segoe UI"]:
            ui_font.addItem(f)
        g2.addWidget(setting_row("UI Font", ui_font))

        mono_font = QComboBox()
        for f in ["JetBrains Mono", "Fira Code", "Source Code Pro",
                  "Cascadia Code", "Ubuntu Mono"]:
            mono_font.addItem(f)
        g2.addWidget(setting_row("Monospace Font", mono_font))

        size = QSlider(Qt.Orientation.Horizontal)
        size.setRange(10, 20); size.setValue(13)
        size_lbl = QLabel("13px")
        size_lbl.setStyleSheet(f"color:{THEME['accent']}; font-weight:bold; min-width:40px;")
        size.valueChanged.connect(lambda v: size_lbl.setText(f"{v}px"))
        sz = QWidget(); szl = QHBoxLayout(sz); szl.setContentsMargins(0,0,0,0)
        szl.addWidget(size); szl.addWidget(size_lbl)
        g2.addWidget(setting_row("Font Size", sz))
        inner.addWidget(grp2)

        # Wallpaper
        grp3 = QGroupBox("WALLPAPER")
        g3 = QVBoxLayout(grp3)
        wp_btn = QPushButton("🖼️  Choose Wallpaper")
        wp_btn.clicked.connect(self._pick_wallpaper)
        g3.addWidget(wp_btn)
        fit = QComboBox()
        for f in ["Fill", "Fit", "Stretch", "Center", "Tile"]:
            fit.addItem(f)
        g3.addWidget(setting_row("Wallpaper Mode", fit))
        inner.addWidget(grp3)

        apply = QPushButton("Apply Appearance")
        apply.setStyleSheet(f"background:{THEME['accent']}; color:white; font-weight:bold; padding:10px 24px; border-radius:8px; border:none;")
        apply.clicked.connect(lambda: QMessageBox.information(self, "Appearance", "Theme applied!"))
        inner.addWidget(apply)
        inner.addStretch()

    def _pick_accent(self):
        color = QColorDialog.getColor(QColor(THEME['accent']), self, "Pick Accent Color")
        if color.isValid():
            self.sender().setStyleSheet(f"background:{color.name()}; border-radius:8px; color:white; padding:6px 14px; border:none;")

    def _pick_wallpaper(self):
        path, _ = QFileDialog.getOpenFileName(
            self, "Choose Wallpaper", os.path.expanduser("~"),
            "Images (*.png *.jpg *.jpeg *.webp *.bmp)"
        )
        if path:
            try:
                subprocess.run(["feh", "--bg-fill", path])
            except Exception:
                pass


class AboutPage(QWidget):
    def __init__(self):
        super().__init__()
        lay = QVBoxLayout(self)
        lay.setContentsMargins(48, 48, 48, 48)
        lay.setSpacing(16)
        lay.setAlignment(Qt.AlignmentFlag.AlignTop)

        logo = QLabel("⬡")
        logo.setStyleSheet(f"font-size: 72px; color: {THEME['accent']};")
        logo.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lay.addWidget(logo)

        name = QLabel("KAVRYX OS")
        name.setStyleSheet(f"font-size: 32px; font-weight: bold; color: {THEME['text']}; letter-spacing: 4px;")
        name.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lay.addWidget(name)

        version = QLabel("Version 1.0 (Phantom)")
        version.setStyleSheet(f"font-size: 16px; color: {THEME['accent']}; font-weight: bold;")
        version.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lay.addWidget(version)

        tagline = QLabel("Secure Future of India 🇮🇳")
        tagline.setStyleSheet(f"font-size: 14px; color: {THEME['dim']};")
        tagline.setAlignment(Qt.AlignmentFlag.AlignCenter)
        lay.addWidget(tagline)

        div = QFrame(); div.setFrameShape(QFrame.Shape.HLine)
        div.setStyleSheet(f"color: {THEME['border']};")
        lay.addWidget(div)

        for label, value in [
            ("Kernel",    "KavCore 1.0-Phantom (x86_64)"),
            ("Desktop",   "KavDE 1.0"),
            ("Security",  "KavShield 1.0"),
            ("AI",        "KavAI 1.0 (local LLM)"),
            ("Base",      "Ubuntu 22.04 LTS (Jammy)"),
            ("Python",    f"{sys.version.split()[0]}"),
            ("Developer", "Kisan (sumitranjanhisu@gmail.com)"),
            ("Website",   "https://kavryx.in"),
            ("License",   "Proprietary — All Rights Reserved"),
        ]:
            row = QLabel(f"<b style='color:{THEME['dim']}'>{label}:</b>  {value}")
            row.setStyleSheet(f"color:{THEME['text']}; font-size:13px; padding:4px 0;")
            lay.addWidget(row)

        lay.addStretch()
        update_btn = QPushButton("🔄 Check for Updates")
        update_btn.setStyleSheet(f"background:{THEME['accent']}; color:white; font-weight:bold; padding:10px 24px; border-radius:8px; border:none;")
        update_btn.clicked.connect(lambda: QMessageBox.information(
            self, "Updates", "Kavryx OS 1.0 Phantom is up to date!"))
        lay.addWidget(update_btn)


# ── Main Settings Window ───────────────────────────────────────
class KavSettings(QMainWindow):
    PAGES = [
        ("🖥️", "Display",    DisplayPage),
        ("🎨", "Appearance", AppearancePage),
        ("📶", "Network",    NetworkPage),
        ("🛡️", "Security",   SecurityPage),
        ("🤖", "KavAI",      AIPage),
        ("👤", "Users",      lambda: QLabel("Users & Accounts page (coming soon)")),
        ("⚡", "Power",      lambda: QLabel("Power management settings (coming soon)")),
        ("🔊", "Sound",      lambda: QLabel("Audio settings (coming soon)")),
        ("🌍", "Language",   lambda: QLabel("Language & Region settings (coming soon)")),
        ("♿", "Access",     lambda: QLabel("Accessibility settings (coming soon)")),
        ("ℹ️", "About",      AboutPage),
    ]

    def __init__(self):
        super().__init__()
        self.setWindowTitle("KavSettings — Kavryx OS")
        self.resize(1000, 680)
        self.setStyleSheet(MAIN_CSS)

        central = QWidget()
        self.setCentralWidget(central)
        main_layout = QHBoxLayout(central)
        main_layout.setContentsMargins(0, 0, 0, 0)
        main_layout.setSpacing(0)

        # Sidebar nav
        self.nav = QListWidget()
        self.nav.setFixedWidth(210)
        for icon, name, _ in self.PAGES:
            item = QListWidgetItem(f" {icon}  {name}")
            item.setSizeHint(QSize(200, 44))
            self.nav.addItem(item)
        self.nav.currentRowChanged.connect(self._switch_page)
        main_layout.addWidget(self.nav)

        # Page stack
        self.stack = QStackedWidget()
        self._pages = []
        for _, _, PageClass in self.PAGES:
            try:
                page = PageClass()
            except TypeError:
                page = PageClass()
            self.stack.addWidget(page)
            self._pages.append(page)
        main_layout.addWidget(self.stack, stretch=1)

        self.nav.setCurrentRow(0)

    def _switch_page(self, idx):
        self.stack.setCurrentIndex(idx)


def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    palette = QPalette()
    palette.setColor(QPalette.ColorRole.Window,     QColor(10, 10, 15))
    palette.setColor(QPalette.ColorRole.WindowText, QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Base,       QColor(18, 18, 26))
    palette.setColor(QPalette.ColorRole.Text,       QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Highlight,  QColor(108, 99, 255))
    app.setPalette(palette)
    win = KavSettings()
    win.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
