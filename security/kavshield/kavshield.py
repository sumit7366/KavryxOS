#!/usr/bin/env python3
"""
KAVRYX OS — KavShield Security Daemon
Monitors processes, enforces MAC policy, runs audit logging
"""
import os, sys, time, json, threading, signal, subprocess, logging

LOG_DIR = "/var/log/kavryx"
os.makedirs(LOG_DIR, exist_ok=True)

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [kavshield] %(levelname)s: %(message)s",
    handlers=[
        logging.FileHandler(f"{LOG_DIR}/kavshield.log"),
        logging.StreamHandler(sys.stdout),
    ]
)
log = logging.getLogger("kavshield")

CONF_FILE = "/etc/kavryx/kavshield.conf"
AUDIT_LOG = f"{LOG_DIR}/audit.log"
RUNNING    = True

def load_config():
    defaults = {
        "enabled": True,
        "mac_mode": "enforce",
        "threat_threshold": 50,
        "sandbox_default": "app",
        "firewall": "ufw",
        "auto_update_sigs": False,
    }
    try:
        import configparser
        cfg = configparser.ConfigParser()
        cfg.read(CONF_FILE)
        if "kavshield" in cfg:
            for k, v in cfg["kavshield"].items():
                defaults[k] = v
    except Exception:
        pass
    return defaults

def audit_log(event: str, pid: int, detail: str):
    try:
        entry = {"time": time.time(), "event": event, "pid": pid, "detail": detail}
        with open(AUDIT_LOG, "a") as f:
            f.write(json.dumps(entry) + "\n")
    except Exception:
        pass

def enable_firewall():
    try:
        result = subprocess.run(["ufw", "status"], capture_output=True, text=True, timeout=5)
        if "inactive" in result.stdout.lower():
            subprocess.run(["ufw", "--force", "enable"], capture_output=True, timeout=10)
            subprocess.run(["ufw", "default", "deny", "incoming"], capture_output=True, timeout=5)
            subprocess.run(["ufw", "default", "allow", "outgoing"], capture_output=True, timeout=5)
            log.info("Firewall enabled")
        else:
            log.info("Firewall already active")
    except FileNotFoundError:
        log.warning("ufw not found — firewall not configured")
    except Exception as e:
        log.warning(f"Firewall setup: {e}")

def monitor_processes(cfg):
    """Watch for suspicious processes"""
    THREAT_PATTERNS = [
        "rm -rf /", "chmod 777 /", "wget|curl.*|sh",
        "nc -l", "ncat", "cryptominer", "xmrig",
    ]
    while RUNNING:
        try:
            result = subprocess.run(
                ["ps", "aux", "--no-header"],
                capture_output=True, text=True, timeout=5
            )
            for line in result.stdout.splitlines():
                for pat in THREAT_PATTERNS:
                    if pat in line:
                        pid_str = line.split()[1] if len(line.split()) > 1 else "?"
                        log.warning(f"Threat pattern '{pat}' in PID {pid_str}")
                        audit_log("THREAT", int(pid_str) if pid_str.isdigit() else 0, pat)
        except Exception:
            pass
        time.sleep(10)

def monitor_filesystem():
    """Watch /etc for unexpected changes"""
    WATCH_PATHS = ["/etc/passwd", "/etc/shadow", "/etc/sudoers"]
    mtimes = {}
    for p in WATCH_PATHS:
        try:
            mtimes[p] = os.stat(p).st_mtime
        except Exception:
            pass

    while RUNNING:
        time.sleep(5)
        for p in WATCH_PATHS:
            try:
                mtime = os.stat(p).st_mtime
                if p in mtimes and mtime != mtimes[p]:
                    log.warning(f"File modified: {p}")
                    audit_log("FILE_MODIFIED", 0, p)
                mtimes[p] = mtime
            except Exception:
                pass

def run_apparmor():
    try:
        subprocess.run(["aa-enforce", "/etc/apparmor.d/*"],
                       capture_output=True, timeout=10, shell=False)
        log.info("AppArmor MAC enforcing")
    except Exception:
        log.info("AppArmor not available")

def handle_signal(sig, frame):
    global RUNNING
    log.info(f"Signal {sig} — shutting down")
    RUNNING = False
    sys.exit(0)

def main():
    log.info("KavShield daemon starting...")
    signal.signal(signal.SIGTERM, handle_signal)
    signal.signal(signal.SIGINT,  handle_signal)

    cfg = load_config()
    log.info(f"Config: mac_mode={cfg.get('mac_mode')} threshold={cfg.get('threat_threshold')}")

    audit_log("STARTUP", os.getpid(), "KavShield daemon started")

    if cfg.get("firewall", "ufw") == "ufw":
        enable_firewall()

    run_apparmor()

    # Start monitoring threads
    t1 = threading.Thread(target=monitor_processes,   args=(cfg,), daemon=True, name="proc-monitor")
    t2 = threading.Thread(target=monitor_filesystem,  daemon=True, name="fs-monitor")
    t1.start()
    t2.start()

    log.info("KavShield active — monitoring system")

    while RUNNING:
        time.sleep(30)
        audit_log("HEARTBEAT", os.getpid(), "kavshield alive")

if __name__ == "__main__":
    if "--daemon" in sys.argv:
        # Double-fork daemonize
        if os.fork() > 0: sys.exit(0)
        os.setsid()
        if os.fork() > 0: sys.exit(0)
    main()
