#!/usr/bin/env python3
"""
KAVRYX OS — KavFiles (File Manager)
Dark glassmorphic file manager with dual pane, preview, encryption
"""
import sys
import os
import shutil
import subprocess
import mimetypes
import datetime

try:
    from PyQt6.QtWidgets import (
        QApplication, QMainWindow, QWidget, QVBoxLayout, QHBoxLayout,
        QTreeView, QListView, QSplitter, QLabel, QPushButton, QLineEdit,
        QFrame, QMenu, QFileSystemModel, QToolBar, QStatusBar,
        QProgressDialog, QMessageBox, QInputDialog, QAbstractItemView,
        QHeaderView
    )
    from PyQt6.QtCore import (
        Qt, QDir, QFileInfo, QSortFilterProxyModel, QModelIndex,
        QThread, pyqtSignal, QTimer, QSize
    )
    from PyQt6.QtGui import (
        QColor, QPalette, QFont, QIcon, QAction, QKeySequence,
        QPixmap, QCursor
    )
    PYQT6_OK = True
except ImportError:
    print("[KavFiles] PyQt6 required: pip3 install PyQt6")
    sys.exit(1)

THEME = {
    "bg":           "#0D0D1A",
    "bg_panel":     "#12121E",
    "bg_card":      "#1A1A2E",
    "accent":       "#6C63FF",
    "accent2":      "#43D8B5",
    "text":         "#E8E8FF",
    "text_dim":     "#666688",
    "border":       "rgba(108,99,255,0.25)",
    "hover":        "rgba(108,99,255,0.15)",
    "selected":     "rgba(108,99,255,0.35)",
    "danger":       "#FF4757",
    "success":      "#2ED573",
    "warning":      "#FFA502",
}

CSS = f"""
QMainWindow, QWidget {{
    background: {THEME['bg']};
    color: {THEME['text']};
    font-family: 'Segoe UI', 'Ubuntu', sans-serif;
    font-size: 13px;
}}
QTreeView, QListView {{
    background: {THEME['bg_panel']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    color: {THEME['text']};
    outline: none;
    alternate-background-color: rgba(255,255,255,0.02);
}}
QTreeView::item:hover, QListView::item:hover {{
    background: {THEME['hover']};
    border-radius: 4px;
}}
QTreeView::item:selected, QListView::item:selected {{
    background: {THEME['selected']};
    color: white;
    border-radius: 4px;
}}
QTreeView::branch:has-children:!has-siblings:closed,
QTreeView::branch:closed:has-children:has-siblings {{
    image: url(none);
    border: none;
}}
QHeaderView::section {{
    background: {THEME['bg_card']};
    color: {THEME['text_dim']};
    border: none;
    padding: 6px 10px;
    font-size: 11px;
    font-weight: bold;
    letter-spacing: 0.5px;
    text-transform: uppercase;
}}
QLineEdit {{
    background: {THEME['bg_card']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    padding: 6px 12px;
    color: {THEME['text']};
}}
QLineEdit:focus {{
    border-color: {THEME['accent']};
}}
QPushButton {{
    background: {THEME['bg_card']};
    border: 1px solid {THEME['border']};
    border-radius: 6px;
    padding: 5px 12px;
    color: {THEME['text']};
    font-size: 12px;
}}
QPushButton:hover {{
    background: {THEME['accent']};
    border-color: {THEME['accent']};
}}
QPushButton:pressed {{
    background: {THEME['bg']};
}}
QSplitter::handle {{
    background: {THEME['border']};
    width: 1px;
    height: 1px;
}}
QStatusBar {{
    background: {THEME['bg_panel']};
    color: {THEME['text_dim']};
    border-top: 1px solid {THEME['border']};
    padding: 2px 8px;
    font-size: 11px;
}}
QToolBar {{
    background: {THEME['bg_panel']};
    border-bottom: 1px solid {THEME['border']};
    spacing: 4px;
    padding: 4px 8px;
}}
QMenu {{
    background: {THEME['bg_card']};
    border: 1px solid {THEME['border']};
    border-radius: 8px;
    padding: 4px;
    color: {THEME['text']};
}}
QMenu::item {{
    padding: 6px 20px 6px 12px;
    border-radius: 4px;
}}
QMenu::item:selected {{
    background: {THEME['accent']};
}}
QMenu::separator {{
    height: 1px;
    background: {THEME['border']};
    margin: 4px 8px;
}}
QScrollBar:vertical {{
    background: transparent;
    width: 6px;
    margin: 0;
}}
QScrollBar::handle:vertical {{
    background: {THEME['border']};
    border-radius: 3px;
    min-height: 20px;
}}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {{
    height: 0px;
}}
"""

# ── Breadcrumb nav bar ─────────────────────────────────────────
class BreadcrumbBar(QWidget):
    path_changed = pyqtSignal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self._path = os.path.expanduser("~")
        layout = QHBoxLayout(self)
        layout.setContentsMargins(8, 4, 8, 4)
        layout.setSpacing(4)

        # Back/Forward/Up
        for icon, tip, slot in [
            ("←", "Back",    self._go_back),
            ("→", "Forward", self._go_forward),
            ("↑", "Up",      self._go_up),
            ("🏠", "Home",   self._go_home),
        ]:
            btn = QPushButton(icon)
            btn.setFixedSize(32, 28)
            btn.setToolTip(tip)
            btn.clicked.connect(slot)
            layout.addWidget(btn)

        self.path_edit = QLineEdit()
        self.path_edit.setPlaceholderText("Path...")
        self.path_edit.returnPressed.connect(self._on_path_entered)
        layout.addWidget(self.path_edit, stretch=1)

        # Search
        self.search = QLineEdit()
        self.search.setPlaceholderText("🔍 Search...")
        self.search.setMaximumWidth(200)
        layout.addWidget(self.search)

        self._history = [self._path]
        self._hist_idx = 0
        self._update_path_edit()

    def set_path(self, path):
        if os.path.isdir(path) and path != self._path:
            self._path = path
            if self._hist_idx < len(self._history) - 1:
                self._history = self._history[:self._hist_idx+1]
            self._history.append(path)
            self._hist_idx = len(self._history) - 1
            self._update_path_edit()

    def _update_path_edit(self):
        self.path_edit.setText(self._path)

    def _on_path_entered(self):
        p = self.path_edit.text().strip()
        if os.path.isdir(p):
            self._path = p
            self.path_changed.emit(p)
        else:
            self.path_edit.setText(self._path)

    def _go_back(self):
        if self._hist_idx > 0:
            self._hist_idx -= 1
            self._path = self._history[self._hist_idx]
            self._update_path_edit()
            self.path_changed.emit(self._path)

    def _go_forward(self):
        if self._hist_idx < len(self._history) - 1:
            self._hist_idx += 1
            self._path = self._history[self._hist_idx]
            self._update_path_edit()
            self.path_changed.emit(self._path)

    def _go_up(self):
        parent = os.path.dirname(self._path)
        if parent and parent != self._path:
            self.set_path(parent)
            self.path_changed.emit(parent)

    def _go_home(self):
        home = os.path.expanduser("~")
        self.set_path(home)
        self.path_changed.emit(home)

# ── File info panel ────────────────────────────────────────────
class FileInfoPanel(QFrame):
    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedWidth(220)
        self.setStyleSheet(f"""
            QFrame {{
                background: {THEME['bg_panel']};
                border-left: 1px solid {THEME['border']};
            }}
        """)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(12, 16, 12, 12)
        layout.setSpacing(8)

        self.icon_label = QLabel("📁")
        self.icon_label.setStyleSheet("font-size: 48px;")
        self.icon_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.icon_label)

        self.name_label = QLabel("Select a file")
        self.name_label.setStyleSheet(f"""
            color: {THEME['text']};
            font-weight: bold;
            font-size: 12px;
        """)
        self.name_label.setWordWrap(True)
        self.name_label.setAlignment(Qt.AlignmentFlag.AlignCenter)
        layout.addWidget(self.name_label)

        # Divider
        div = QFrame()
        div.setFrameShape(QFrame.Shape.HLine)
        div.setStyleSheet(f"color: {THEME['border']};")
        layout.addWidget(div)

        self.details_label = QLabel()
        self.details_label.setStyleSheet(f"""
            color: {THEME['text_dim']};
            font-size: 11px;
            line-height: 1.6;
        """)
        self.details_label.setWordWrap(True)
        layout.addWidget(self.details_label)

        layout.addStretch()

        # Quick actions
        for label, slot in [
            ("▶ Open",  self._open_file),
            ("📋 Copy", self._copy_file),
            ("🗑 Delete", self._delete_file),
        ]:
            btn = QPushButton(label)
            btn.clicked.connect(slot)
            layout.addWidget(btn)

        self._current_path = None

    def update_info(self, path: str):
        self._current_path = path
        if not path or not os.path.exists(path):
            return

        fi = QFileInfo(path)
        is_dir = fi.isDir()
        size_bytes = fi.size()

        # Icon
        mime, _ = mimetypes.guess_type(path)
        if is_dir:
            self.icon_label.setText("📁")
        elif mime:
            if mime.startswith("image"):     self.icon_label.setText("🖼️")
            elif mime.startswith("video"):   self.icon_label.setText("🎬")
            elif mime.startswith("audio"):   self.icon_label.setText("🎵")
            elif "pdf" in mime:              self.icon_label.setText("📄")
            elif "text" in mime:             self.icon_label.setText("📝")
            elif "zip" in mime or "tar" in mime: self.icon_label.setText("🗜️")
            else:                            self.icon_label.setText("📄")
        else:
            if path.endswith((".py",".c",".h",".js",".ts",".rs",".go")):
                self.icon_label.setText("💻")
            elif path.endswith((".sh",".bash")):
                self.icon_label.setText("⚙️")
            else:
                self.icon_label.setText("📄")

        self.name_label.setText(fi.fileName())

        # Format size
        if size_bytes < 1024:
            size_str = f"{size_bytes} B"
        elif size_bytes < 1024**2:
            size_str = f"{size_bytes/1024:.1f} KB"
        elif size_bytes < 1024**3:
            size_str = f"{size_bytes/1024**2:.1f} MB"
        else:
            size_str = f"{size_bytes/1024**3:.2f} GB"

        mod_time = datetime.datetime.fromtimestamp(
            fi.lastModified().toSecsSinceEpoch()
        ).strftime("%Y-%m-%d %H:%M")

        kind = "Directory" if is_dir else (mime or "File")
        perm = oct(os.stat(path).st_mode)[-3:]

        self.details_label.setText(
            f"<b>Type:</b> {kind}<br>"
            f"<b>Size:</b> {size_str}<br>"
            f"<b>Modified:</b><br>{mod_time}<br>"
            f"<b>Permissions:</b> {perm}<br>"
            f"<b>Owner:</b> {fi.owner()}"
        )

    def _open_file(self):
        if self._current_path:
            try:
                subprocess.Popen(["xdg-open", self._current_path], start_new_session=True)
            except Exception as e:
                QMessageBox.warning(self, "Error", str(e))

    def _copy_file(self):
        if self._current_path:
            app = QApplication.instance()
            app.clipboard().setText(self._current_path)

    def _delete_file(self):
        if not self._current_path:
            return
        name = os.path.basename(self._current_path)
        reply = QMessageBox.question(
            self, "Confirm Delete",
            f"Delete '{name}'?\nThis cannot be undone.",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No
        )
        if reply == QMessageBox.StandardButton.Yes:
            try:
                if os.path.isdir(self._current_path):
                    shutil.rmtree(self._current_path)
                else:
                    os.remove(self._current_path)
            except Exception as e:
                QMessageBox.critical(self, "Delete Failed", str(e))

# ── Left sidebar (bookmarks) ───────────────────────────────────
class Sidebar(QFrame):
    navigate = pyqtSignal(str)

    def __init__(self, parent=None):
        super().__init__(parent)
        self.setFixedWidth(180)
        self.setStyleSheet(f"""
            QFrame {{
                background: {THEME['bg_panel']};
                border-right: 1px solid {THEME['border']};
            }}
        """)
        layout = QVBoxLayout(self)
        layout.setContentsMargins(8, 12, 8, 8)
        layout.setSpacing(2)

        def section(name):
            lbl = QLabel(name)
            lbl.setStyleSheet(f"""
                color: {THEME['text_dim']};
                font-size: 9px;
                font-weight: bold;
                letter-spacing: 1px;
                padding: 8px 4px 4px 4px;
            """)
            layout.addWidget(lbl)

        def bookmark(icon, name, path):
            btn = QPushButton(f" {icon}  {name}")
            btn.setStyleSheet(f"""
                QPushButton {{
                    background: transparent;
                    border: none;
                    border-radius: 6px;
                    color: {THEME['text']};
                    text-align: left;
                    padding: 6px 8px;
                    font-size: 12px;
                }}
                QPushButton:hover {{
                    background: {THEME['hover']};
                }}
            """)
            btn.clicked.connect(lambda _, p=path: self.navigate.emit(p))
            layout.addWidget(btn)

        section("PLACES")
        home = os.path.expanduser("~")
        bookmark("🏠", "Home",       home)
        bookmark("🖥️", "Desktop",    os.path.join(home, "Desktop"))
        bookmark("📥", "Downloads",  os.path.join(home, "Downloads"))
        bookmark("📄", "Documents",  os.path.join(home, "Documents"))
        bookmark("🖼️", "Pictures",   os.path.join(home, "Pictures"))
        bookmark("🎵", "Music",      os.path.join(home, "Music"))
        bookmark("🎬", "Videos",     os.path.join(home, "Videos"))

        section("SYSTEM")
        bookmark("⚡", "Root",       "/")
        bookmark("💾", "Media",      "/media")
        bookmark("🗂️", "tmp",        "/tmp")
        bookmark("⚙️", "etc",        "/etc")
        bookmark("📦", "usr",        "/usr")

        layout.addStretch()

        # Storage usage
        try:
            usage = shutil.disk_usage("/")
            pct = usage.used / usage.total * 100
            color = THEME['danger'] if pct > 85 else THEME['success']
            lbl = QLabel(f"💾 {usage.used/1e9:.1f}/{usage.total/1e9:.1f} GB")
            lbl.setStyleSheet(f"color: {color}; font-size: 10px; padding: 4px;")
            lbl.setAlignment(Qt.AlignmentFlag.AlignCenter)
            layout.addWidget(lbl)
        except Exception:
            pass

# ── Main file view ─────────────────────────────────────────────
class FilePane(QWidget):
    file_selected = pyqtSignal(str)
    dir_changed   = pyqtSignal(str)

    def __init__(self, start_path=None, parent=None):
        super().__init__(parent)
        self._current_path = start_path or os.path.expanduser("~")
        layout = QVBoxLayout(self)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(0)

        self.model = QFileSystemModel()
        self.model.setRootPath("/")
        self.model.setFilter(
            QDir.Filter.AllEntries |
            QDir.Filter.NoDotAndDotDot |
            QDir.Filter.Hidden
        )

        self.list_view = QListView()
        self.list_view.setModel(self.model)
        self.list_view.setRootIndex(self.model.index(self._current_path))
        self.list_view.setViewMode(QListView.ViewMode.IconMode)
        self.list_view.setIconSize(QSize(48, 48))
        self.list_view.setGridSize(QSize(88, 80))
        self.list_view.setResizeMode(QListView.ResizeMode.Adjust)
        self.list_view.setWordWrap(True)
        self.list_view.setSpacing(4)
        self.list_view.setUniformItemSizes(True)
        self.list_view.setSelectionMode(
            QAbstractItemView.SelectionMode.ExtendedSelection
        )
        self.list_view.doubleClicked.connect(self._on_double_click)
        self.list_view.clicked.connect(self._on_click)
        self.list_view.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.list_view.customContextMenuRequested.connect(self._context_menu)

        self.detail_view = QTreeView()
        self.detail_view.setModel(self.model)
        self.detail_view.setRootIndex(self.model.index(self._current_path))
        self.detail_view.setAlternatingRowColors(True)
        self.detail_view.setSortingEnabled(True)
        self.detail_view.header().setSectionResizeMode(
            0, QHeaderView.ResizeMode.Stretch
        )
        self.detail_view.setColumnWidth(1, 80)
        self.detail_view.setColumnWidth(2, 100)
        self.detail_view.setColumnWidth(3, 150)
        self.detail_view.doubleClicked.connect(self._on_double_click)
        self.detail_view.clicked.connect(self._on_click)
        self.detail_view.setContextMenuPolicy(Qt.ContextMenuPolicy.CustomContextMenu)
        self.detail_view.customContextMenuRequested.connect(self._context_menu)
        self.detail_view.hide()

        layout.addWidget(self.list_view)
        layout.addWidget(self.detail_view)

        self._view_mode = "icon"

    def navigate_to(self, path: str):
        if not os.path.isdir(path):
            return
        self._current_path = path
        idx = self.model.index(path)
        self.list_view.setRootIndex(idx)
        self.detail_view.setRootIndex(idx)
        self.dir_changed.emit(path)

    def toggle_view(self):
        if self._view_mode == "icon":
            self._view_mode = "detail"
            self.list_view.hide()
            self.detail_view.show()
        else:
            self._view_mode = "icon"
            self.detail_view.hide()
            self.list_view.show()

    def _on_click(self, index: QModelIndex):
        path = self.model.filePath(index)
        self.file_selected.emit(path)

    def _on_double_click(self, index: QModelIndex):
        path = self.model.filePath(index)
        if os.path.isdir(path):
            self.navigate_to(path)
        else:
            try:
                subprocess.Popen(["xdg-open", path], start_new_session=True)
            except Exception as e:
                QMessageBox.warning(self, "Open Error", str(e))

    def _context_menu(self, pos):
        view = self.sender()
        index = view.indexAt(pos)
        menu = QMenu(self)

        if index.isValid():
            path = self.model.filePath(index)
            name = os.path.basename(path)
            menu.addAction(f"📄 {name}").setEnabled(False)
            menu.addSeparator()
            menu.addAction("▶ Open",        lambda: subprocess.Popen(["xdg-open", path], start_new_session=True))
            menu.addAction("📋 Copy path",   lambda: QApplication.clipboard().setText(path))
            menu.addAction("✂️ Cut",          lambda: None)  # TODO
            menu.addAction("📋 Copy",        lambda: None)  # TODO
            menu.addSeparator()
            menu.addAction("✏️ Rename",      lambda: self._rename(path))
            menu.addAction("🗑 Delete",      lambda: self._delete(path))
            menu.addSeparator()
            menu.addAction("ℹ️ Properties",  lambda: self.file_selected.emit(path))
        else:
            menu.addAction("📁 New Folder",  lambda: self._new_folder())
            menu.addAction("📄 New File",    lambda: self._new_file())
            menu.addSeparator()
            menu.addAction("📋 Paste",       lambda: None)
            menu.addSeparator()
            menu.addAction("🔄 Refresh",     lambda: self.navigate_to(self._current_path))

        menu.exec(view.viewport().mapToGlobal(pos))

    def _rename(self, path):
        old_name = os.path.basename(path)
        new_name, ok = QInputDialog.getText(self, "Rename", "New name:", text=old_name)
        if ok and new_name and new_name != old_name:
            new_path = os.path.join(os.path.dirname(path), new_name)
            try:
                os.rename(path, new_path)
            except Exception as e:
                QMessageBox.critical(self, "Rename Failed", str(e))

    def _delete(self, path):
        name = os.path.basename(path)
        reply = QMessageBox.question(
            self, "Confirm Delete",
            f"Delete '{name}'?",
            QMessageBox.StandardButton.Yes | QMessageBox.StandardButton.No
        )
        if reply == QMessageBox.StandardButton.Yes:
            try:
                shutil.rmtree(path) if os.path.isdir(path) else os.remove(path)
            except Exception as e:
                QMessageBox.critical(self, "Delete Failed", str(e))

    def _new_folder(self):
        name, ok = QInputDialog.getText(self, "New Folder", "Folder name:")
        if ok and name:
            try:
                os.makedirs(os.path.join(self._current_path, name))
            except Exception as e:
                QMessageBox.critical(self, "Error", str(e))

    def _new_file(self):
        name, ok = QInputDialog.getText(self, "New File", "File name:")
        if ok and name:
            try:
                open(os.path.join(self._current_path, name), "w").close()
            except Exception as e:
                QMessageBox.critical(self, "Error", str(e))

# ── Main Window ────────────────────────────────────────────────
class KavFiles(QMainWindow):
    def __init__(self, start_path=None):
        super().__init__()
        self.setWindowTitle("KavFiles — Kavryx OS")
        self.resize(1100, 680)
        self.setStyleSheet(CSS)

        # Toolbar
        tb = QToolBar("Main")
        tb.setMovable(False)
        self.addToolBar(tb)

        self.breadcrumb = BreadcrumbBar()
        self.breadcrumb.path_changed.connect(self._navigate)
        tb.addWidget(self.breadcrumb)

        tb.addSeparator()
        for icon, tip, slot in [
            ("☰", "List View",   self._toggle_view),
            ("⊞", "Grid View",  self._toggle_view),
            ("🔒", "Encrypt",    self._encrypt_selected),
            ("🏠", "Home",       lambda: self._navigate(os.path.expanduser("~"))),
        ]:
            action = QAction(icon, self)
            action.setToolTip(tip)
            action.triggered.connect(slot)
            tb.addAction(action)

        # Central layout
        central = QWidget()
        self.setCentralWidget(central)
        main_layout = QHBoxLayout(central)
        main_layout.setContentsMargins(0, 0, 0, 0)
        main_layout.setSpacing(0)

        # Sidebar
        self.sidebar = Sidebar()
        self.sidebar.navigate.connect(self._navigate)
        main_layout.addWidget(self.sidebar)

        # File pane
        self.file_pane = FilePane(start_path)
        self.file_pane.file_selected.connect(self._on_file_selected)
        self.file_pane.dir_changed.connect(self.breadcrumb.set_path)
        main_layout.addWidget(self.file_pane, stretch=1)

        # Info panel
        self.info_panel = FileInfoPanel()
        main_layout.addWidget(self.info_panel)

        # Status bar
        self.status = QStatusBar()
        self.setStatusBar(self.status)
        self._update_status(start_path or os.path.expanduser("~"))

    def _navigate(self, path: str):
        self.file_pane.navigate_to(path)
        self._update_status(path)

    def _on_file_selected(self, path: str):
        self.info_panel.update_info(path)

    def _toggle_view(self):
        self.file_pane.toggle_view()

    def _update_status(self, path: str):
        try:
            items = os.listdir(path)
            n_files = sum(1 for x in items if os.path.isfile(os.path.join(path, x)))
            n_dirs  = sum(1 for x in items if os.path.isdir(os.path.join(path, x)))
            usage   = shutil.disk_usage(path)
            free_gb = usage.free / 1e9
            self.status.showMessage(
                f"  {path}   |   {n_dirs} folders, {n_files} files   |   {free_gb:.1f} GB free"
            )
        except Exception:
            self.status.showMessage(f"  {path}")

    def _encrypt_selected(self):
        QMessageBox.information(
            self, "KavShield Encryption",
            "Select files to encrypt with AES-256-GCM.\n"
            "(Full encryption available in KavShield settings)"
        )

def main():
    app = QApplication(sys.argv)
    app.setStyle("Fusion")
    palette = QPalette()
    palette.setColor(QPalette.ColorRole.Window, QColor(13, 13, 26))
    palette.setColor(QPalette.ColorRole.WindowText, QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Base, QColor(18, 18, 30))
    palette.setColor(QPalette.ColorRole.Text, QColor(232, 232, 255))
    palette.setColor(QPalette.ColorRole.Highlight, QColor(108, 99, 255))
    palette.setColor(QPalette.ColorRole.HighlightedText, QColor(255, 255, 255))
    app.setPalette(palette)
    start = sys.argv[1] if len(sys.argv) > 1 else None
    win = KavFiles(start)
    win.show()
    sys.exit(app.exec())

if __name__ == "__main__":
    main()
