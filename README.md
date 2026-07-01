# ⬡ KAVRYX OS — v1.0 Phantom

> **Secure Future of India 🇮🇳**

![Build](https://github.com/kavryx-os/kavryx-os/actions/workflows/build-iso.yml/badge.svg)
![License](https://img.shields.io/badge/license-Proprietary-red)
![Kernel](https://img.shields.io/badge/kernel-Linux-blue)
![Base](https://img.shields.io/badge/base-Ubuntu%2022.04-orange)

---

## 🖥️ What is Kavryx OS?

Kavryx OS is a **real, bootable operating system** you can put on a USB
drive and boot on actual hardware (UEFI or Legacy BIOS). It is built on
the **Linux kernel** — the same proven kernel that runs millions of real
machines, giving genuine support for GPUs, Wi-Fi, Bluetooth, USB, and
storage devices out of the box — with a custom Kavryx layer on top:

- **KavDE** — custom dark desktop shell (PyQt6)
- **KavShield** — security daemon: MAC policy enforcement, audit logging, firewall, sandboxing
- **KavAI** — local assistant (Hindi + English, rule-based intent matching, no cloud)
- **KavTerm / KavFiles / KavSettings / KavStore** — built-in apps

This is **not** a fake or simulated OS. It boots, has a real login, a
real desktop, and runs real Linux binaries.

### What this is *not* (being upfront)
This is **not** a from-scratch competitor to Windows/macOS with a custom
kernel, GPU drivers, hypervisor, Android runtime, etc. Building that is
a multi-decade, thousands-of-engineers effort (that's what Linux/Windows/
macOS actually are). Kavryx OS takes the pragmatic, honest path: reuse
the battle-tested Linux kernel for hardware support, and build original
value in the desktop experience, security tooling, and AI layer on top —
the same approach Ubuntu, Fedora, Pop!_OS, and every other Linux
distribution uses.

---

## 🚀 Build ISO from GitHub Actions

Push to `main` → ISO auto-builds and uploads as an artifact (Actions tab → latest run → Artifacts).

**For a tagged release:**
```bash
git tag v1.0.0
git push origin v1.0.0
```
GitHub Actions builds the ISO and creates a GitHub Release automatically.

Typical build time on a GitHub-hosted runner: **45–70 minutes**.

---

## 💻 Build Locally

### Requirements
- Ubuntu 22.04+ (bare metal or VM)
- 15 GB free disk space
- Root access
- Internet connection (downloads Ubuntu base packages)

### Steps
```bash
git clone https://github.com/YOUR_USERNAME/kavryx-os.git
cd kavryx-os
chmod +x build.sh
sudo ./build.sh
```

Output: `build-iso/kavryx-1.0-phantom-amd64.iso`

### Flash to USB
```bash
sudo dd if=build-iso/kavryx-1.0-phantom-amd64.iso \
        of=/dev/sdX bs=4M status=progress oflag=sync
```
Or use the helper script:
```bash
sudo ./scripts/make-usb.sh /dev/sdX
```

### Boot it
1. Plug the USB into the target machine (or attach the ISO in a VM — UTM, VirtualBox, QEMU, VMware all work).
2. Boot from USB (most machines: hold F12/F2/Esc at power-on to pick boot device).
3. Pick "Kavryx OS — Live Session" at the GRUB menu.
4. Desktop loads automatically (autologin as `kavryx`).

---

## 📁 Repository Structure

```
kavryx-os/
├── desktop/
│   └── kavde/kavde.py           # Desktop environment (PyQt6)
│
├── apps/
│   ├── kavai/kavai.py           # AI assistant (voice + text)
│   ├── kavterm/kavterm.py       # Terminal emulator
│   ├── kavfiles/kavfiles.py     # File manager
│   ├── kavsettings/             # System settings
│   └── kavstore/kavstore.py     # App store
│
├── security/
│   └── kavshield/kavshield.py   # Security daemon (MAC, audit, firewall)
│
├── userspace/
│   └── init/
│       ├── kavryx-init.py       # Session init (service manager)
│       └── kavshield.service    # Systemd unit
│
├── iso/
│   ├── grub/grub.cfg            # GRUB boot config
│   ├── casper/lightdm.conf      # Display manager / autologin config
│   └── preseed/preseed.cfg      # Unattended-install answers
│
├── scripts/
│   └── make-usb.sh              # Flash ISO to USB
│
├── experimental/
│   └── kavcore-experimental/    # Archived custom toy kernel (learning
│                                 # project, NOT used in the boot pipeline)
│
├── .github/
│   └── workflows/build-iso.yml  # CI/CD → ISO build
│
├── build.sh                     # Main ISO build script
└── README.md
```

---

## ⚙️ Architecture

| Layer | What it actually is |
|---|---|
| Kernel | Linux (`linux-image-generic`, Ubuntu 22.04) — real driver support |
| Base OS | Ubuntu 22.04 LTS minimal install via `debootstrap` |
| Bootloader | GRUB2, BIOS + UEFI hybrid (via `grub-mkrescue`) |
| Desktop | Custom KavDE shell (PyQt6) running on Openbox/X11 |
| Security | KavShield daemon — UFW firewall, AppArmor MAC, audit log, process monitor |
| AI | KavAI — local Python intent-matching assistant (Hindi+English), no cloud calls |
| Init | systemd, with `kavryx-init.py` handling Kavryx service startup |

---

## 🛡️ KavShield Security

- Firewall (UFW) auto-enabled on boot
- AppArmor MAC enforcement
- JSON audit log of security-relevant events (`/var/log/kavryx/audit.log`)
- Background process/file monitor flags suspicious patterns
- This is a real, running daemon — not a placeholder

---

## 🤖 KavAI

- Runs **locally**, no internet calls
- Hindi + English keyword/intent matching → launches apps, reports
  system stats, takes screenshots, controls volume
- Honest scope: this is rule-based intent matching today, not an LLM.
  Swapping in a local GGUF model (llama.cpp) is a natural next step —
  the hook point is `process_query()` in `apps/kavai/kavai.py`

---

## 🖥️ System Requirements

| | Minimum | Recommended |
|--|---------|-------------|
| CPU | x86_64 dual-core | Quad-core+ |
| RAM | 2 GB | 4 GB+ |
| Storage | 20 GB | 50 GB+ |
| Display | 1024×768 | 1920×1080 |
| Boot | UEFI or Legacy BIOS | UEFI |

---

## 👤 Default Credentials (Live Session)

| | |
|--|--|
| Username | `kavryx` |
| Password | `kavryx` |
| Root password | `kavryxroot` |

**Change these before any real-world / non-test use.**

---

## 🗺️ Honest Roadmap

What's real today vs. what's still aspirational:

| Feature | Status |
|---|---|
| Boots on real hardware (USB/UTM/VM) | ✅ Works |
| Real Linux driver support (GPU/Wi-Fi/BT/USB) | ✅ Works (inherited from kernel) |
| Custom desktop shell | ✅ Works |
| Firewall + MAC + audit logging | ✅ Works |
| Local AI assistant (rule-based) | ✅ Works |
| Local AI assistant (real LLM) | 🔲 Not yet — needs llama.cpp/GGUF integration |
| Graphical installer (Calamares/Ubiquity-style) | 🔲 Not yet — currently preseed-only |
| Full disk encryption option in installer | 🔲 Not yet |
| Package manager GUI with real apt backend | 🟡 Partial — KavStore UI exists, backend is demo |
| Custom kernel (KavCore) | 🔲 Archived experiment in `experimental/`, not used |

---

## 📬 Contact

**Developer:** Kisan
**Email:** sumitranjanhisu@gmail.com
**Website:** https://kavryx.in

---

## 📜 License

Proprietary — All Rights Reserved © 2024 Kavryx OS Project
Source shared for educational and build purposes only.
