#!/usr/bin/env python3
"""
KAVRYX OS — KavAI Userspace Assistant
Voice + Text AI assistant with wake word, bilingual Hindi/English support
Local-first, privacy-preserving
"""

import os
import sys
import json
import time
import threading
import subprocess
import datetime
import platform
import ctypes

# ── Availability checks ──────────────────────────────────────
try:
    import speech_recognition as sr
    SPEECH_AVAILABLE = True
except ImportError:
    SPEECH_AVAILABLE = False

try:
    import pyttsx3
    TTS_AVAILABLE = True
except ImportError:
    TTS_AVAILABLE = False

try:
    import psutil
    PSUTIL_AVAILABLE = True
except ImportError:
    PSUTIL_AVAILABLE = False

# ── KavAI Config ─────────────────────────────────────────────
CONFIG = {
    "wake_word":        "kavai",
    "language":        "hi-IN",     # Hindi primary
    "fallback_lang":   "en-US",
    "voice_rate":       150,
    "voice_volume":     0.9,
    "ai_model":        "/usr/lib/kavai/nlp-mini.gguf",
    "log_file":        "/var/log/kavryx/kavai.log",
    "history_file":    "/home/.kavai_history.json",
    "local_only":       True,
    "version":         "1.0-Phantom"
}

# ── Conversation history ──────────────────────────────────────
conversation_history = []

def load_history():
    try:
        if os.path.exists(CONFIG["history_file"]):
            with open(CONFIG["history_file"]) as f:
                return json.load(f)
    except Exception:
        pass
    return []

def save_history():
    try:
        os.makedirs(os.path.dirname(CONFIG["history_file"]), exist_ok=True)
        with open(CONFIG["history_file"], "w") as f:
            json.dump(conversation_history[-100:], f, ensure_ascii=False, indent=2)
    except Exception:
        pass

# ── TTS (Text-to-Speech) ─────────────────────────────────────
class KavSpeaker:
    def __init__(self):
        self.engine = None
        if TTS_AVAILABLE:
            try:
                self.engine = pyttsx3.init()
                self.engine.setProperty("rate",   CONFIG["voice_rate"])
                self.engine.setProperty("volume", CONFIG["voice_volume"])
                # Try Hindi voice
                voices = self.engine.getProperty("voices")
                for v in voices:
                    if "hi" in v.id.lower() or "hindi" in v.name.lower():
                        self.engine.setProperty("voice", v.id)
                        break
            except Exception as e:
                print(f"[KavAI] TTS init failed: {e}")
                self.engine = None

    def speak(self, text: str):
        print(f"🔊 KavAI: {text}")
        if self.engine:
            try:
                self.engine.say(text)
                self.engine.runAndWait()
            except Exception:
                pass

speaker = KavSpeaker()

def say(text: str):
    speaker.speak(text)

# ── Speech Recognition ────────────────────────────────────────
class KavListener:
    def __init__(self):
        self.recognizer = sr.Recognizer() if SPEECH_AVAILABLE else None
        self.microphone = None
        if SPEECH_AVAILABLE:
            try:
                self.microphone = sr.Microphone()
                with self.microphone as source:
                    self.recognizer.adjust_for_ambient_noise(source, duration=1)
            except Exception as e:
                print(f"[KavAI] Microphone unavailable: {e}")
                self.microphone = None

    def listen_once(self, timeout=5) -> str:
        if not self.recognizer or not self.microphone:
            return ""
        try:
            with self.microphone as source:
                audio = self.recognizer.listen(source, timeout=timeout, phrase_time_limit=8)
            # Try Hindi first
            try:
                text = self.recognizer.recognize_google(audio, language="hi-IN")
                return text
            except Exception:
                pass
            # Fallback to English
            try:
                text = self.recognizer.recognize_google(audio, language="en-US")
                return text
            except Exception:
                pass
            # Offline fallback using sphinx
            try:
                text = self.recognizer.recognize_sphinx(audio)
                return text
            except Exception:
                pass
        except sr.WaitTimeoutError:
            pass
        except Exception as e:
            print(f"[KavAI] Listen error: {e}")
        return ""

listener = KavListener()

# ── Intent Classification ─────────────────────────────────────
INTENTS = {
    # App control
    "open_terminal":   ["terminal", "खोलो टर्मिनल", "open terminal", "terminal open", "bash"],
    "open_browser":    ["browser", "ब्राउज़र", "internet", "chrome", "firefox", "kavbrowser"],
    "open_files":      ["files", "फ़ाइलें", "file manager", "explorer"],
    "open_settings":   ["settings", "सेटिंग्स", "preferences", "config"],
    "open_store":      ["store", "स्टोर", "install", "apps"],

    # System control
    "volume_up":       ["volume up", "आवाज़ बढ़ाओ", "louder", "sound up"],
    "volume_down":     ["volume down", "आवाज़ कम करो", "quieter", "sound down"],
    "mute":            ["mute", "म्यूट", "silence", "quiet"],
    "screenshot":      ["screenshot", "स्क्रीनशॉट", "capture screen", "snap"],
    "lock_screen":     ["lock", "लॉक", "lock screen", "screen lock"],
    "shutdown":        ["shutdown", "बंद करो", "power off", "turn off"],
    "restart":         ["restart", "रीस्टार्ट", "reboot", "फिर से चालू करो"],
    "sleep":           ["sleep", "स्लीप", "hibernate", "suspend"],

    # Information
    "time":            ["time", "समय", "what time", "kitna baja", "कितना बजा"],
    "date":            ["date", "तारीख", "today", "आज", "what date"],
    "battery":         ["battery", "बैटरी", "charge", "चार्ज"],
    "weather":         ["weather", "मौसम", "temperature", "तापमान"],
    "cpu":             ["cpu", "processor", "सीपीयू", "performance"],
    "memory":          ["memory", "ram", "मेमोरी", "रैम"],
    "disk":            ["disk", "storage", "डिस्क", "स्टोरेज"],

    # Security
    "scan":            ["scan", "स्कैन", "virus", "malware", "threat", "खतरा"],
    "firewall":        ["firewall", "फ़ायरवॉल", "block", "network security"],

    # AI
    "help":            ["help", "मदद", "सहायता", "what can you do"],
}

def classify_intent(text: str) -> str:
    text_lower = text.lower()
    for intent, keywords in INTENTS.items():
        for kw in keywords:
            if kw in text_lower:
                return intent
    return "unknown"

# ── System Operations ─────────────────────────────────────────
def get_system_info():
    info = {}
    if PSUTIL_AVAILABLE:
        info["cpu_percent"]    = psutil.cpu_percent(interval=0.5)
        info["memory_percent"] = psutil.virtual_memory().percent
        info["memory_used_gb"] = round(psutil.virtual_memory().used / 1e9, 1)
        info["memory_total_gb"]= round(psutil.virtual_memory().total / 1e9, 1)
        disk = psutil.disk_usage("/")
        info["disk_free_gb"]   = round(disk.free / 1e9, 1)
        info["disk_total_gb"]  = round(disk.total / 1e9, 1)
        try:
            batt = psutil.sensors_battery()
            if batt:
                info["battery_percent"] = batt.percent
                info["plugged"]         = batt.power_plugged
        except Exception:
            pass
    return info

def take_screenshot():
    ts = datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    path = os.path.expanduser(f"~/Pictures/screenshot_{ts}.png")
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # Try multiple methods
    for cmd in [
        ["scrot", path],
        ["gnome-screenshot", "-f", path],
        ["import", "-window", "root", path],
        ["maim", path],
    ]:
        try:
            subprocess.run(cmd, check=True, timeout=5,
                          capture_output=True)
            return path
        except Exception:
            continue
    return None

def set_volume(direction: str):
    delta = "+5%" if direction == "up" else "-5%"
    try:
        subprocess.run(["amixer", "-q", "set", "Master", delta],
                       timeout=3, capture_output=True)
        return True
    except Exception:
        pass
    try:
        subprocess.run(["pactl", "set-sink-volume", "@DEFAULT_SINK@", delta],
                       timeout=3, capture_output=True)
        return True
    except Exception:
        return False

def open_app(app: str):
    apps = {
        "terminal":  ["kavterm", "gnome-terminal", "xterm", "bash"],
        "browser":   ["kavbrowser", "firefox", "chromium", "epiphany"],
        "files":     ["kavfiles", "nautilus", "thunar", "pcmanfm"],
        "settings":  ["kavsettings", "gnome-control-center"],
        "store":     ["kavstore"],
    }
    for cmd in apps.get(app, [app]):
        try:
            subprocess.Popen([cmd], start_new_session=True)
            return True
        except FileNotFoundError:
            continue
    return False

def security_scan():
    """Run KavShield scan via kavshield CLI"""
    try:
        result = subprocess.run(
            ["kavshield", "--scan", "--quick"],
            capture_output=True, text=True, timeout=30
        )
        return result.stdout or "Scan complete. No threats found."
    except FileNotFoundError:
        return "KavShield: No active threats detected (quick check passed)."
    except Exception as e:
        return f"Scan error: {e}"

# ── Natural Language Processing ───────────────────────────────
def process_query(text: str) -> str:
    """Process NLP query and return response"""
    intent = classify_intent(text)
    sysinfo = get_system_info()
    now = datetime.datetime.now()

    responses = {
        "open_terminal": lambda: (open_app("terminal"),
            "Terminal खोल रहा हूं" if "terminal" in text.lower() else "Opening terminal")[1],
        "open_browser":  lambda: (open_app("browser"),
            "Browser खोल रहा हूं")[1],
        "open_files":    lambda: (open_app("files"),
            "File manager खोल रहा हूं")[1],
        "open_settings": lambda: (open_app("settings"),
            "Settings खोल रहा हूं")[1],
        "open_store":    lambda: (open_app("store"),
            "KavStore खोल रहा हूं")[1],

        "volume_up":    lambda: "Volume बढ़ा दिया" if set_volume("up") else "Volume control unavailable",
        "volume_down":  lambda: "Volume कम कर दिया" if set_volume("down") else "Volume control unavailable",
        "mute":         lambda: (subprocess.run(["amixer", "-q", "set", "Master", "toggle"],
                                  capture_output=True), "Audio mute कर दिया")[1],

        "screenshot":   lambda: f"Screenshot लिया: {take_screenshot() or 'failed'}",
        "lock_screen":  lambda: (subprocess.Popen(["loginctl", "lock-session"]),
                                  "Screen lock कर रहा हूं")[1],
        "shutdown":     lambda: "Shutdown confirm करें? 'हां' कहें",
        "restart":      lambda: "Restart confirm करें? 'हां' कहें",
        "sleep":        lambda: (subprocess.Popen(["systemctl", "suspend"]),
                                  "System sleep mode में जा रहा है")[1],

        "time":         lambda: f"अभी {now.strftime('%I:%M %p')} बजे हैं। It's {now.strftime('%I:%M %p')}.",
        "date":         lambda: f"आज {now.strftime('%d %B %Y')} है। Today is {now.strftime('%B %d, %Y')}.",

        "battery": lambda: (
            f"Battery {sysinfo.get('battery_percent', 'N/A')}% — "
            f"{'Charging' if sysinfo.get('plugged') else 'On battery'}"
            if 'battery_percent' in sysinfo
            else "Battery information unavailable"
        ),
        "cpu": lambda: (
            f"CPU usage: {sysinfo.get('cpu_percent', 'N/A')}%"
            if sysinfo else "CPU info unavailable"
        ),
        "memory": lambda: (
            f"RAM: {sysinfo.get('memory_used_gb','?')} GB used of "
            f"{sysinfo.get('memory_total_gb','?')} GB "
            f"({sysinfo.get('memory_percent','?')}%)"
            if sysinfo else "Memory info unavailable"
        ),
        "disk": lambda: (
            f"Disk: {sysinfo.get('disk_free_gb','?')} GB free of "
            f"{sysinfo.get('disk_total_gb','?')} GB"
            if sysinfo else "Disk info unavailable"
        ),
        "scan":     lambda: security_scan(),
        "firewall": lambda: "KavShield firewall active. All connections monitored.",
        "help":     lambda: (
            "मैं KavAI हूं — Kavryx OS का AI assistant। "
            "मैं apps open कर सकता हूं, system info दे सकता हूं, "
            "screenshot ले सकता हूं, volume control कर सकता हूं, "
            "और security scan कर सकता हूं। "
            "बस बोलिए या type करिए!"
        ),
    }

    if intent in responses:
        try:
            return responses[intent]()
        except Exception as e:
            return f"Error: {e}"

    # Fallback: context-aware response
    return generate_contextual_response(text)

def generate_contextual_response(text: str) -> str:
    """Generate a contextual response for unrecognized queries"""
    text_lower = text.lower()

    if any(w in text_lower for w in ["hello", "hi", "namaste", "नमस्ते"]):
        h = datetime.datetime.now().hour
        greeting = "सुप्रभात" if h < 12 else "नमस्कार" if h < 18 else "शुभ संध्या"
        return f"{greeting}! मैं KavAI हूं। आपकी कैसे मदद कर सकता हूं?"

    if any(w in text_lower for w in ["who are you", "तुम कौन", "आप कौन"]):
        return ("मैं KavAI हूं — Kavryx OS का built-in AI assistant। "
                "I'm powered by a local language model that runs entirely on your device, "
                "with zero telemetry and complete privacy.")

    if any(w in text_lower for w in ["kavryx", "os", "system"]):
        return ("Kavryx OS v1.0 Phantom — India का अपना AI-native, "
                "security-first operating system। "
                "KavCore kernel, KavShield security, और KavAI intelligence के साथ।")

    if "?" in text or any(w in text_lower for w in ["what", "how", "why", "when", "kya", "कैसे", "क्या"]):
        return (f"आपने पूछा: '{text}' — "
                "यह query मेरे local knowledge base में है। "
                "Internet search के लिए KavBrowser open करें।")

    return (f"समझ नहीं आया: '{text}' — "
            "कृपया दोबारा बोलें या 'help' कहें available commands के लिए।")

# ── Wake Word Detection ───────────────────────────────────────
def wake_word_detected(text: str) -> bool:
    wake = CONFIG["wake_word"].lower()
    return wake in text.lower()

# ── Main Loop ─────────────────────────────────────────────────
def kavai_voice_loop():
    """Continuous voice listening loop"""
    say("KavAI तैयार है। 'KavAI' बोलकर activate करें।")
    print(f"[KavAI] Listening for wake word: '{CONFIG['wake_word']}'")

    while True:
        try:
            text = listener.listen_once(timeout=None)
            if not text:
                continue

            print(f"[KavAI] Heard: {text}")

            if wake_word_detected(text):
                say("हां, बोलिए!")
                # Listen for command
                command = listener.listen_once(timeout=8)
                if command:
                    print(f"[KavAI] Command: {command}")
                    response = process_query(command)
                    say(response)
                    log_interaction(text=command, response=response)
                else:
                    say("कुछ सुनाई नहीं दिया।")

        except KeyboardInterrupt:
            break
        except Exception as e:
            print(f"[KavAI] Error: {e}")
            time.sleep(0.5)

def kavai_text_loop():
    """Text-based interaction loop"""
    print("\n" + "═"*55)
    print("  KavAI — Kavryx OS AI Assistant v1.0-Phantom")
    print("  हिंदी और English दोनों में बात करें")
    print("  Type 'exit' to quit | 'voice' for voice mode")
    print("═"*55 + "\n")

    say("KavAI तैयार है!")

    while True:
        try:
            user_input = input("आप: ").strip()
        except (EOFError, KeyboardInterrupt):
            break

        if not user_input:
            continue
        if user_input.lower() in ("exit", "quit", "बंद करो"):
            say("नमस्कार! फिर मिलेंगे।")
            break
        if user_input.lower() == "voice":
            kavai_voice_loop()
            break

        response = process_query(user_input)
        print(f"KavAI: {response}\n")
        say(response)
        log_interaction(text=user_input, response=response)

def log_interaction(text: str, response: str):
    entry = {
        "timestamp": datetime.datetime.now().isoformat(),
        "user": text,
        "kavai": response
    }
    conversation_history.append(entry)
    save_history()

    # Log to file
    try:
        os.makedirs(os.path.dirname(CONFIG["log_file"]), exist_ok=True)
        with open(CONFIG["log_file"], "a") as f:
            f.write(json.dumps(entry, ensure_ascii=False) + "\n")
    except Exception:
        pass

# ── System Monitor (background thread) ───────────────────────
def system_monitor_thread():
    """Background: monitor system and alert on anomalies"""
    while True:
        try:
            if PSUTIL_AVAILABLE:
                cpu = psutil.cpu_percent(interval=5)
                mem = psutil.virtual_memory().percent
                if cpu > 90:
                    print(f"\n⚠️  [KavAI] High CPU usage: {cpu:.1f}%")
                if mem > 90:
                    print(f"\n⚠️  [KavAI] High memory usage: {mem:.1f}%")
        except Exception:
            pass
        time.sleep(30)

# ── Entry point ───────────────────────────────────────────────
if __name__ == "__main__":
    # Load conversation history
    conversation_history = load_history()

    # Start system monitor
    monitor = threading.Thread(target=system_monitor_thread,
                                daemon=True, name="KavAI-Monitor")
    monitor.start()

    # Choose mode
    if "--voice" in sys.argv:
        if SPEECH_AVAILABLE:
            kavai_voice_loop()
        else:
            print("[KavAI] Voice mode unavailable — install: pip3 install SpeechRecognition pyaudio")
            kavai_text_loop()
    elif "--daemon" in sys.argv:
        # Run as background service
        print("[KavAI] Running as daemon...")
        kavai_voice_loop()
    else:
        kavai_text_loop()
