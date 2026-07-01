#!/usr/bin/env python3
"""
KAVRYX OS — kavryx-init  (Userspace Session Init)
Runs after PAM login / display manager as the session initializer
Starts all KavRyx services and launches KavDE
"""
import os
import sys
import subprocess
import signal
import time
import json
import threading
import logging
from pathlib import Path

# ── Logging ──────────────────────────────────────────────────
LOG_DIR = "/var/log/kavryx"
os.makedirs(LOG_DIR, exist_ok=True)
logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(name)s: %(message)s",
    handlers=[
        logging.FileHandler(f"{LOG_DIR}/session.log"),
        logging.StreamHandler(sys.stdout),
    ]
)
log = logging.getLogger("kavryx-init")

# ── Config ────────────────────────────────────────────────────
KAVRYX_DIR  = "/opt/kavryx"
HOME        = os.path.expanduser("~")
CONFIG_DIR  = os.path.join(HOME, ".config/kavryx")
os.makedirs(CONFIG_DIR, exist_ok=True)

# Services to start (in order)
SERVICES = [
    {
        "name":    "kavshield-daemon",
        "cmd":     ["python3", f"{KAVRYX_DIR}/security/kavshield/kavshield.py", "--daemon"],
        "delay":   0.0,
        "required": True,
        "restart":  True,
    },
    {
        "name":    "kavai-daemon",
        "cmd":     ["python3", f"{KAVRYX_DIR}/apps/kavai/kavai.py", "--daemon"],
        "delay":   1.0,
        "required": False,
        "restart":  True,
    },
    {
        "name":    "network-manager",
        "cmd":     ["NetworkManager"],
        "delay":   0.0,
        "required": False,
        "restart":  False,
    },
    {
        "name":    "pulseaudio",
        "cmd":     ["pulseaudio", "--start", "--log-target=syslog"],
        "delay":   0.5,
        "required": False,
        "restart":  False,
    },
    {
        "name":    "picom",
        "cmd":     ["picom", "--backend", "glx", "--vsync", "--shadow", "--fading"],
        "delay":   1.0,
        "required": False,
        "restart":  True,
    },
    {
        "name":    "dunst",
        "cmd":     ["dunst"],
        "delay":   1.5,
        "required": False,
        "restart":  True,
    },
]

# ── Process manager ────────────────────────────────────────────
class ServiceManager:
    def __init__(self):
        self.procs = {}     # name → Popen
        self.running = True

    def start_service(self, svc: dict) -> bool:
        name = svc["name"]
        cmd  = svc["cmd"]

        # Check if binary exists
        binary = cmd[0]
        if not self._which(binary):
            log.warning(f"Service '{name}': binary '{binary}' not found — skipping")
            return False

        try:
            proc = subprocess.Popen(
                cmd,
                stdout=subprocess.DEVNULL,
                stderr=subprocess.DEVNULL,
                start_new_session=True,
            )
            self.procs[name] = proc
            log.info(f"Started '{name}' (PID {proc.pid})")
            return True
        except FileNotFoundError:
            log.warning(f"Service '{name}': not found")
            return False
        except Exception as e:
            log.error(f"Service '{name}' failed to start: {e}")
            return False

    def _which(self, cmd: str) -> bool:
        import shutil
        return shutil.which(cmd) is not None

    def start_all(self):
        log.info("Starting all KavRyx services...")
        for svc in SERVICES:
            time.sleep(svc.get("delay", 0))
            self.start_service(svc)
        log.info("All services started")

    def stop_all(self):
        log.info("Stopping all services...")
        for name, proc in self.procs.items():
            try:
                proc.terminate()
                try:
                    proc.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    proc.kill()
                log.info(f"Stopped '{name}'")
            except Exception as e:
                log.warning(f"Error stopping '{name}': {e}")
        self.procs.clear()

    def watchdog(self):
        """Restart crashed services"""
        while self.running:
            time.sleep(5)
            for svc in SERVICES:
                if not svc.get("restart"):
                    continue
                name = svc["name"]
                if name in self.procs:
                    proc = self.procs[name]
                    if proc.poll() is not None:  # exited
                        log.warning(f"Service '{name}' crashed (exit {proc.returncode}), restarting...")
                        self.start_service(svc)

    def start_watchdog(self):
        t = threading.Thread(target=self.watchdog, daemon=True, name="watchdog")
        t.start()


# ── Environment setup ──────────────────────────────────────────
def setup_environment():
    log.info("Setting up environment...")

    # XDG directories
    for d in ["Desktop", "Documents", "Downloads", "Music",
              "Pictures", "Videos", "Templates", "Public"]:
        os.makedirs(os.path.join(HOME, d), exist_ok=True)

    # Kavryx config dirs
    for d in [CONFIG_DIR,
              os.path.join(CONFIG_DIR, "kavde"),
              os.path.join(CONFIG_DIR, "kavshield"),
              os.path.join(CONFIG_DIR, "kavai"),
              os.path.join(HOME, ".local/share/kavryx"),
              os.path.join(HOME, ".local/share/applications")]:
        os.makedirs(d, exist_ok=True)

    # Set environment variables
    os.environ.setdefault("XDG_DATA_HOME",    f"{HOME}/.local/share")
    os.environ.setdefault("XDG_CONFIG_HOME",  CONFIG_DIR)
    os.environ.setdefault("XDG_CACHE_HOME",   f"{HOME}/.cache")
    os.environ.setdefault("XDG_RUNTIME_DIR",  f"/run/user/{os.getuid()}")
    os.environ.setdefault("DISPLAY",           ":0")
    os.environ.setdefault("KAVRYX_SESSION",    "1")
    os.environ.setdefault("KAVRYX_VERSION",    "1.0-Phantom")
    os.environ.setdefault("QT_QPA_PLATFORM",   "xcb")
    os.environ.setdefault("QT_STYLE_OVERRIDE", "Fusion")
    os.environ.setdefault("GDK_BACKEND",       "x11")

    # Runtime dir
    runtime = f"/run/user/{os.getuid()}"
    os.makedirs(runtime, mode=0o700, exist_ok=True)

    log.info("Environment configured")

# ── Default config ─────────────────────────────────────────────
def write_default_configs():
    kavde_conf = os.path.join(CONFIG_DIR, "kavde/kavde.conf")
    if not os.path.exists(kavde_conf):
        config = {
            "theme":        "phantom-dark",
            "accent":       "#6C63FF",
            "wallpaper":    "/usr/share/kavryx/wallpapers/phantom-default.jpg",
            "dock_size":    52,
            "animations":   True,
            "blur":         True,
            "transparency": 0.85,
            "font":         "Ubuntu",
            "font_size":    13,
        }
        with open(kavde_conf, "w") as f:
            json.dump(config, f, indent=2)
        log.info("Default KavDE config written")

    kavai_conf = os.path.join(CONFIG_DIR, "kavai/kavai.conf")
    if not os.path.exists(kavai_conf):
        config = {
            "wake_word":   "kavai",
            "language":    "hi-IN",
            "voice_rate":  150,
            "local_only":  True,
            "model":       "kavnlp-mini",
        }
        with open(kavai_conf, "w") as f:
            json.dump(config, f, indent=2)

# ── Launch KavDE ───────────────────────────────────────────────
def launch_desktop(svc_mgr: ServiceManager) -> int:
    log.info("Launching KavDE desktop environment...")

    kavde_candidates = [
        ["python3", f"{KAVRYX_DIR}/desktop/kavde/kavde.py"],
        ["/usr/local/bin/kavde"],
        ["openbox", "--session"],
    ]

    for cmd in kavde_candidates:
        import shutil
        if shutil.which(cmd[0]):
            try:
                log.info(f"Starting desktop: {' '.join(cmd)}")
                proc = subprocess.Popen(
                    cmd,
                    env=os.environ.copy(),
                )
                # Wait for desktop to exit
                ret = proc.wait()
                log.info(f"Desktop exited with code {ret}")
                return ret
            except Exception as e:
                log.error(f"Desktop launch failed ({cmd[0]}): {e}")
                continue

    log.error("No desktop environment available!")
    return 1

# ── Signal handlers ────────────────────────────────────────────
svc_mgr_global = None

def handle_sigterm(sig, frame):
    log.info("SIGTERM received — shutting down...")
    if svc_mgr_global:
        svc_mgr_global.running = False
        svc_mgr_global.stop_all()
    sys.exit(0)

def handle_sighup(sig, frame):
    log.info("SIGHUP received — reloading config...")
    write_default_configs()

# ── Main ───────────────────────────────────────────────────────
def main():
    global svc_mgr_global

    log.info("=" * 55)
    log.info("  KAVRYX OS 1.0 (Phantom) — Session Initializer")
    log.info("=" * 55)

    signal.signal(signal.SIGTERM, handle_sigterm)
    signal.signal(signal.SIGHUP,  handle_sighup)

    setup_environment()
    write_default_configs()

    svc_mgr = ServiceManager()
    svc_mgr_global = svc_mgr

    # Start services
    svc_mgr.start_all()
    svc_mgr.start_watchdog()

    # Small delay for services to initialize
    time.sleep(2)

    # Launch desktop and wait
    exit_code = launch_desktop(svc_mgr)

    # Desktop exited — clean up
    log.info("Session ending...")
    svc_mgr.running = False
    svc_mgr.stop_all()

    log.info(f"Kavryx session ended (exit {exit_code})")
    sys.exit(exit_code)

if __name__ == "__main__":
    main()
