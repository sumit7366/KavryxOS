#!/usr/bin/env bash
# ============================================================
# KAVRYX OS — build.sh  (ISO Build Script)
# Real, bootable Linux-based OS: Ubuntu base + Linux kernel
# (proven hardware support) + Kavryx desktop/security/AI layer.
# Requirements: Ubuntu 22.04+ / Debian, root, ~15GB free space
# Output: kavryx-1.0-phantom.iso
# ============================================================

set -e

# ── Error trap ────────────────────────────────────────────────
# Unmounts chroot virtual filesystems before exiting on ANY error,
# not just INT/TERM — prevents leaked mounts breaking next run.
on_error() {
    echo -e "\n\033[31m[BUILD ERROR] at line ${1} — ${2}\033[0m"
    if [ -n "${CHROOT_DIR:-}" ] && [ -d "${CHROOT_DIR:-}" ]; then
        for m in proc sys dev/pts dev run; do
            mountpoint -q "${CHROOT_DIR}/${m}" 2>/dev/null && \
                umount -lf "${CHROOT_DIR}/${m}" 2>/dev/null || true
        done
    fi
    exit 1
}
trap 'on_error "$LINENO" "$BASH_COMMAND"' ERR

# ── Config ────────────────────────────────────────────────────
OS_NAME="Kavryx OS"
OS_VERSION="1.0"
OS_CODENAME="Phantom"
OS_ARCH="amd64"
UBUNTU_MIRROR="http://archive.ubuntu.com/ubuntu"
UBUNTU_RELEASE="jammy"                  # Ubuntu 22.04 LTS base
ISO_LABEL="KAVRYX_LIVE"
ISO_NAME="kavryx-${OS_VERSION}-phantom-${OS_ARCH}.iso"
WORK_DIR="$(pwd)/build-iso"
CHROOT_DIR="${WORK_DIR}/chroot"
ISO_DIR="${WORK_DIR}/iso"
LOG_FILE="${WORK_DIR}/build.log"

# Source repo (this directory)
REPO_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

# ── Create log dir IMMEDIATELY so tee never fails ────────────
mkdir -p "${WORK_DIR}"
touch "${LOG_FILE}"

# ── Colours ──────────────────────────────────────────────────
RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[0;33m'
CYAN='\033[0;36m'; BOLD='\033[1m'; NC='\033[0m'

log()   { echo -e "${CYAN}[BUILD]${NC} $*" | tee -a "$LOG_FILE"; }
ok()    { echo -e "${GREEN}[  OK  ]${NC} $*" | tee -a "$LOG_FILE"; }
warn()  { echo -e "${YELLOW}[ WARN ]${NC} $*" | tee -a "$LOG_FILE"; }
error() { echo -e "${RED}[ERROR ]${NC} $*" | tee -a "$LOG_FILE"; exit 1; }

# ── Root check ───────────────────────────────────────────────
[ "$EUID" -ne 0 ] && error "This script must be run as root (sudo ./build.sh)"

# ── Dependencies check ────────────────────────────────────────
check_deps() {
    export DEBIAN_FRONTEND=noninteractive
    log "Enabling universe repo..."
    add-apt-repository universe -y >> "$LOG_FILE" 2>&1 || true

    log "Updating apt cache..."
    apt-get update -qq >> "$LOG_FILE" 2>&1 || warn "apt-get update had warnings"

    log "Installing build dependencies..."
    apt-get install -y --no-install-recommends \
        debootstrap \
        squashfs-tools \
        xorriso \
        grub-pc-bin \
        grub-efi-amd64-bin \
        grub-common \
        grub2-common \
        dosfstools \
        mtools \
        wget \
        curl \
        rsync \
        python3 \
        gcc \
        make \
        binutils \
        build-essential \
        >> "$LOG_FILE" 2>&1 || error "Critical deps failed to install"

    # nasm optional — kernel build uses it but GHA falls back gracefully
    apt-get install -y --no-install-recommends nasm >> "$LOG_FILE" 2>&1 || \
        warn "nasm not installed — kernel ASM compile will be skipped"

    ok "Dependencies installed"
}

# ── Clean previous build ──────────────────────────────────────
clean_build() {
    log "Cleaning previous build..."
    if [ -d "$CHROOT_DIR" ]; then
        # Unmount any lingering mounts
        for mount in proc sys dev/pts dev run; do
            mountpoint -q "${CHROOT_DIR}/${mount}" 2>/dev/null && \
                umount -lf "${CHROOT_DIR}/${mount}" || true
        done
        rm -rf "$CHROOT_DIR"
    fi
    rm -rf "$ISO_DIR"
    mkdir -p "$WORK_DIR" "$CHROOT_DIR" "$ISO_DIR"
    mkdir -p "$ISO_DIR"/{casper,boot/grub,boot/grub/fonts,EFI/BOOT}
    touch "$LOG_FILE"
    ok "Directories ready"
}

# ── Bootstrap base system ─────────────────────────────────────
bootstrap_base() {
    log "Bootstrapping Ubuntu ${UBUNTU_RELEASE} base system..."
    debootstrap \
        --arch="$OS_ARCH" \
        --variant=minbase \
        --include=systemd,systemd-sysv,dbus \
        "$UBUNTU_RELEASE" \
        "$CHROOT_DIR" \
        "$UBUNTU_MIRROR" >> "$LOG_FILE" 2>&1
    ok "Base system bootstrapped"
}

# ── Chroot mounts ─────────────────────────────────────────────
mount_chroot() {
    log "Mounting virtual filesystems..."
    mount --bind /dev     "${CHROOT_DIR}/dev"
    mount --bind /dev/pts "${CHROOT_DIR}/dev/pts"
    mount -t proc  proc  "${CHROOT_DIR}/proc"
    mount -t sysfs sysfs "${CHROOT_DIR}/sys"
    mount -t tmpfs tmpfs "${CHROOT_DIR}/run"
    ok "Virtual filesystems mounted"
}

umount_chroot() {
    log "Unmounting virtual filesystems..."
    for mount in proc sys dev/pts dev run; do
        mountpoint -q "${CHROOT_DIR}/${mount}" 2>/dev/null && \
            umount -lf "${CHROOT_DIR}/${mount}" || true
    done
    ok "Unmounted"
}

# ── Configure chroot ──────────────────────────────────────────
configure_chroot() {
    log "Configuring chroot environment..."

    # APT sources
    cat > "${CHROOT_DIR}/etc/apt/sources.list" << EOF
deb ${UBUNTU_MIRROR} ${UBUNTU_RELEASE} main restricted universe multiverse
deb ${UBUNTU_MIRROR} ${UBUNTU_RELEASE}-updates main restricted universe multiverse
deb ${UBUNTU_MIRROR} ${UBUNTU_RELEASE}-security main restricted universe multiverse
EOF

    # Hostname
    echo "kavryx" > "${CHROOT_DIR}/etc/hostname"
    cat > "${CHROOT_DIR}/etc/hosts" << EOF
127.0.0.1   localhost
127.0.1.1   kavryx
::1         localhost ip6-localhost ip6-loopback
EOF

    # Locale
    echo "LANG=en_IN.UTF-8" > "${CHROOT_DIR}/etc/locale.conf"
    echo "en_IN.UTF-8 UTF-8" >> "${CHROOT_DIR}/etc/locale.gen"
    echo "en_US.UTF-8 UTF-8" >> "${CHROOT_DIR}/etc/locale.gen"
    echo "hi_IN.UTF-8 UTF-8" >> "${CHROOT_DIR}/etc/locale.gen"

    # Timezone
    echo "Asia/Kolkata" > "${CHROOT_DIR}/etc/timezone"

    ok "Chroot configured"
}

# ── Install packages inside chroot ────────────────────────────
install_packages() {
    log "Installing packages inside chroot (this takes a while)..."

    # Script to run inside chroot
    cat > "${CHROOT_DIR}/tmp/install_pkgs.sh" << 'CHROOT_SCRIPT'
#!/bin/bash
set -o pipefail
export DEBIAN_FRONTEND=noninteractive
export LC_ALL=C

apt_install() {
    apt-get install -y --no-install-recommends "$@" 2>&1 || \
        echo "[WARN] Some packages in group failed: $*"
}

# Update
for i in 1 2 3; do
    apt-get update -qq && break || { echo "[WARN] apt-get update attempt $i failed, retrying..."; sleep 3; }
done

# Locale
apt_install locales tzdata
locale-gen
dpkg-reconfigure -f noninteractive tzdata

# Linux kernel — gives real hardware support (GPU, Wi-Fi, Bluetooth,
# USB, storage) out of the box. This IS the kernel that actually boots.
apt_install \
    linux-image-generic \
    linux-headers-generic \
    initramfs-tools \
    casper \
    live-config \
    live-config-systemd

# Core system
apt_install \
    systemd systemd-sysv dbus udev \
    sudo bash zsh fish \
    coreutils util-linux procps \
    apt apt-utils dpkg \
    wget curl ca-certificates gnupg2 \
    openssh-client \
    nano vim \
    less man-db \
    lsb-release \
    iputils-ping net-tools iproute2 \
    network-manager \
    grub-pc-bin grub-efi-amd64-bin grub-common \
    grub2-common \
    squashfs-tools \
    parted \
    gvfs-backends udisks2 || true

# Optional packages (fail silently)
for pkg in shim-signed gparted portaudio19-dev fonts-jetbrains-mono \
            network-manager-gnome picom; do
    apt-get install -y --no-install-recommends "$pkg" 2>/dev/null || true
done

# Display server
apt_install \
    xorg xserver-xorg xinit \
    xterm \
    lightdm lightdm-gtk-greeter \
    openbox obconf \
    feh nitrogen \
    rofi \
    dunst \
    pulseaudio pavucontrol

# Python + KavAI deps
apt_install \
    python3 python3-venv \
    python3-pyqt6 python3-psutil \
    python3-requests \
    python3-dev \
    alsa-utils alsa-base

# ffmpeg optional
apt_install ffmpeg 2>/dev/null || true

# Security tools
apt_install \
    apparmor apparmor-utils \
    ufw \
    fail2ban \
    nmap

# rkhunter clamav optional (large)
for pkg in rkhunter clamav; do
    apt_install "$pkg" 2>/dev/null || true
done

# Fonts — only confirmed jammy packages
apt_install \
    fonts-noto \
    fonts-noto-color-emoji \
    fonts-liberation

# These may or may not exist — silent fail
for pkg in fonts-noto-cjk fonts-ubuntu fonts-urw-base35; do
    apt-get install -y --no-install-recommends "$pkg" 2>/dev/null || true
done

# Dev tools — nasm/cmake from universe, may fail silently
apt_install git build-essential gcc make binutils || true
for pkg in nasm cmake pkg-config; do
    apt-get install -y --no-install-recommends "$pkg" 2>/dev/null || true
done

# pip via ensurepip since python3-pip unreliable in debootstrap
if ! command -v pip3 &>/dev/null; then
    python3 -m ensurepip --upgrade 2>/dev/null || true
fi

# Python packages for KavAI — best effort
python3 -m pip install --quiet --no-cache-dir \
    psutil requests 2>/dev/null || true

# Clean
apt-get clean
rm -rf /var/lib/apt/lists/*
rm -rf /tmp/*
CHROOT_SCRIPT

    chmod +x "${CHROOT_DIR}/tmp/install_pkgs.sh"
    chroot "${CHROOT_DIR}" /tmp/install_pkgs.sh >> "$LOG_FILE" 2>&1 || \
        warn "Some packages failed inside chroot — continuing"
    ok "Packages installed"
}

# ── Copy Kavryx files into chroot ─────────────────────────────
install_kavryx_files() {
    log "Installing Kavryx OS files..."

    # Create directory structure
    install -d "${CHROOT_DIR}/opt/kavryx"
    install -d "${CHROOT_DIR}/usr/share/kavryx/wallpapers"
    install -d "${CHROOT_DIR}/usr/share/kavryx/themes"
    install -d "${CHROOT_DIR}/usr/lib/kavai"
    install -d "${CHROOT_DIR}/etc/kavryx"
    install -d "${CHROOT_DIR}/var/log/kavryx"
    install -d "${CHROOT_DIR}/usr/share/xsessions"
    install -d "${CHROOT_DIR}/etc/lightdm"
    install -d "${CHROOT_DIR}/usr/local/bin"

    # Copy ALL repo files into chroot
    rsync -a \
        --exclude="build-iso" \
        --exclude="experimental" \
        --exclude="*.pyc" \
        --exclude="__pycache__" \
        --exclude=".git" \
        "${REPO_DIR}/" "${CHROOT_DIR}/opt/kavryx/" >> "$LOG_FILE" 2>&1

    # Install launcher wrappers for all apps
    declare -A APP_MAP=(
        [kavde]="desktop/kavde/kavde.py"
        [kavterm]="apps/kavterm/kavterm.py"
        [kavai]="apps/kavai/kavai.py"
        [kavfiles]="apps/kavfiles/kavfiles.py"
        [kavsettings]="apps/kavsettings/kavsettings.py"
        [kavstore]="apps/kavstore/kavstore.py"
        [kavshield]="security/kavshield/kavshield.py"
    )
    for bin in "${!APP_MAP[@]}"; do
        src="/opt/kavryx/${APP_MAP[$bin]}"
        cat > "${CHROOT_DIR}/usr/local/bin/${bin}" << EOF
#!/bin/bash
export QT_QPA_PLATFORM=xcb
export QT_STYLE_OVERRIDE=Fusion
export KAVRYX_SESSION=1
exec python3 ${src} "\$@"
EOF
        chmod +x "${CHROOT_DIR}/usr/local/bin/${bin}"
    done

    # kavde special wrapper (with compositor)
    cat > "${CHROOT_DIR}/usr/local/bin/kavde" << 'EOF'
#!/bin/bash
export QT_QPA_PLATFORM=xcb
export QT_STYLE_OVERRIDE=Fusion
export GDK_BACKEND=x11
export XDG_CURRENT_DESKTOP=KavDE
export KAVRYX_SESSION=1
# Start compositor if available
picom --daemon 2>/dev/null &
dunst 2>/dev/null &
exec python3 /opt/kavryx/desktop/kavde/kavde.py "$@"
EOF
    chmod +x "${CHROOT_DIR}/usr/local/bin/kavde"

    # XSession desktop file
    cp "${REPO_DIR}/desktop/kavde/kavde.desktop" \
       "${CHROOT_DIR}/usr/share/xsessions/kavde.desktop"

    # OS release info
    cat > "${CHROOT_DIR}/etc/os-release" << EOF
NAME="${OS_NAME}"
VERSION="${OS_VERSION} (${OS_CODENAME})"
ID=kavryx
ID_LIKE=ubuntu
PRETTY_NAME="${OS_NAME} ${OS_VERSION} ${OS_CODENAME}"
VERSION_ID="${OS_VERSION}"
HOME_URL="https://kavryx.in"
SUPPORT_URL="mailto:sumitranjanhisu@gmail.com"
BUG_REPORT_URL="https://github.com/kavryx-os/kavryx-os/issues"
BUILD_ID="$(date +%Y%m%d)"
LOGO="kavryx-logo"
EOF
    cp "${CHROOT_DIR}/etc/os-release" "${CHROOT_DIR}/etc/lsb-release" 2>/dev/null || true

    # KavShield config
    cat > "${CHROOT_DIR}/etc/kavryx/kavshield.conf" << 'EOF'
[kavshield]
enabled=true
mac_mode=enforce
audit_log=/var/log/kavryx/audit.log
threat_threshold=50
sandbox_default=app
firewall=ufw
auto_update_sigs=false
EOF

    # LightDM config — autologin kavryx user into kavde
    mkdir -p "${CHROOT_DIR}/etc/lightdm"
    cat > "${CHROOT_DIR}/etc/lightdm/lightdm.conf" << 'EOF'
[LightDM]
logind-check-graphical=false

[Seat:*]
autologin-guest=false
autologin-user=kavryx
autologin-user-timeout=0
user-session=kavde
greeter-session=lightdm-gtk-greeter
allow-guest=false
EOF

    # Live user setup — done OUTSIDE chroot using --root flag to avoid PAM issues
    log "Setting up live user..."

    # Create user inside chroot (useradd works fine)
    chroot "${CHROOT_DIR}" bash -c "
        groupadd -f sudo 2>/dev/null || true
        groupadd -f audio 2>/dev/null || true
        groupadd -f video 2>/dev/null || true
        groupadd -f plugdev 2>/dev/null || true
        groupadd -f netdev 2>/dev/null || true
        useradd -m -s /bin/bash kavryx 2>/dev/null || true
        usermod -aG sudo,audio,video,plugdev,netdev kavryx 2>/dev/null || true
        mkdir -p /home/kavryx/Desktop /home/kavryx/Downloads /home/kavryx/Documents
        chown -R kavryx:kavryx /home/kavryx 2>/dev/null || true
    " >> "$LOG_FILE" 2>&1

    # Set passwords directly via shadow — bypasses PAM completely
    # Generate SHA-512 hashed passwords
    KAVRYX_HASH=$(python3 -c "import crypt; print(crypt.crypt('kavryx', crypt.mksalt(crypt.METHOD_SHA512)))" 2>/dev/null || \
                  openssl passwd -6 'kavryx' 2>/dev/null || \
                  echo '\$6\$salt\$hash')
    ROOT_HASH=$(python3 -c "import crypt; print(crypt.crypt('kavryxroot', crypt.mksalt(crypt.METHOD_SHA512)))" 2>/dev/null || \
                openssl passwd -6 'kavryxroot' 2>/dev/null || \
                echo '\$6\$salt\$hash2')

    # Update shadow file directly
    SHADOW="${CHROOT_DIR}/etc/shadow"
    if [ -f "$SHADOW" ]; then
        # Remove existing entries and add new ones
        grep -v "^kavryx:\|^root:" "$SHADOW" > "${SHADOW}.tmp" || true
        echo "kavryx:${KAVRYX_HASH}:19000:0:99999:7:::" >> "${SHADOW}.tmp"
        echo "root:${ROOT_HASH}:19000:0:99999:7:::" >> "${SHADOW}.tmp"
        mv "${SHADOW}.tmp" "$SHADOW"
        chmod 640 "$SHADOW"
    fi

    # sudoers — create dir first, then file
    mkdir -p "${CHROOT_DIR}/etc/sudoers.d"
    echo "kavryx ALL=(ALL) NOPASSWD:ALL" > "${CHROOT_DIR}/etc/sudoers.d/kavryx-live"
    chmod 440 "${CHROOT_DIR}/etc/sudoers.d/kavryx-live"

    ok "Live user kavryx configured (password: kavryx)"

    # Enable lightdm
    chroot "${CHROOT_DIR}" bash -c "
        systemctl enable lightdm 2>/dev/null || true
        systemctl set-default graphical.target 2>/dev/null || true
    " >> "$LOG_FILE" 2>&1

    ok "Kavryx files installed"
}

# ── Verify installed Linux kernel ───────────────────────────────
verify_kernel() {
    log "Verifying installed Linux kernel..."
    # The real, working kernel is whatever linux-image-generic installed
    # inside the chroot above (apt_install in install_packages). This
    # gives genuine GPU/Wi-Fi/Bluetooth/USB/storage driver support —
    # the same kernel millions of real machines run.
    KERNEL_VERSION=$(ls "${CHROOT_DIR}/boot/vmlinuz-"* 2>/dev/null | sort -V | tail -1 | \
                     sed 's|.*/vmlinuz-||')
    if [ -n "$KERNEL_VERSION" ]; then
        ok "Using kernel: $KERNEL_VERSION"
    else
        warn "No kernel found in chroot — check package installation"
    fi
}

# ── Create squashfs ───────────────────────────────────────────
create_squashfs() {
    log "Creating squashfs filesystem (this takes several minutes)..."

    # Cleanup chroot before squash
    chroot "${CHROOT_DIR}" bash -c "
        apt-get clean 2>/dev/null || true
        rm -rf /var/lib/apt/lists/*
        rm -rf /tmp/* /var/tmp/*
        rm -f /etc/resolv.conf
        find /var/log -type f -exec truncate -s 0 {} \;
        history -c 2>/dev/null || true
    " 2>/dev/null || true

    # Remove /etc/resolv.conf symlink
    rm -f "${CHROOT_DIR}/etc/resolv.conf"

    install -d "${ISO_DIR}/casper"
    mksquashfs \
        "${CHROOT_DIR}" \
        "${ISO_DIR}/casper/filesystem.squashfs" \
        -comp xz \
        -Xbcj x86 \
        -b 1048576 \
        -noappend \
        -e boot \
        >> "$LOG_FILE" 2>&1

    # Filesystem size for installer
    du -sx --block-size=1 "${CHROOT_DIR}" | \
        awk '{print $1}' > "${ISO_DIR}/casper/filesystem.size"

    ok "Squashfs created ($(du -sh ${ISO_DIR}/casper/filesystem.squashfs | cut -f1))"
}

# ── Copy kernel + initrd to ISO ───────────────────────────────
copy_kernel() {
    log "Copying kernel and initrd..."

    KERNEL=$(ls "${CHROOT_DIR}/boot/vmlinuz-"* 2>/dev/null | sort -V | tail -1)
    INITRD=$(ls "${CHROOT_DIR}/boot/initrd.img-"* 2>/dev/null | sort -V | tail -1)

    [ -z "$KERNEL" ] && error "Kernel not found in chroot"
    [ -z "$INITRD" ] && error "Initrd not found in chroot"

    cp "$KERNEL" "${ISO_DIR}/casper/vmlinuz"
    cp "$INITRD" "${ISO_DIR}/casper/initrd"

    ok "Kernel: $(basename $KERNEL)"
    ok "Initrd: $(basename $INITRD)"
}

# ── Install GRUB ──────────────────────────────────────────────
install_grub() {
    log "Installing GRUB bootloader..."

    install -d "${ISO_DIR}/boot/grub/themes/kavryx"
    install -d "${ISO_DIR}/boot/grub/fonts"
    install -d "${ISO_DIR}/EFI/BOOT"
    install -d "${ISO_DIR}/boot/grub/i386-pc"
    install -d "${ISO_DIR}/boot/grub/x86_64-efi"

    # Copy GRUB config from repo
    cp "${REPO_DIR}/iso/grub/grub.cfg" "${ISO_DIR}/boot/grub/grub.cfg"

    # Copy GRUB modules for BIOS boot
    if [ -d "/usr/lib/grub/i386-pc" ]; then
        cp /usr/lib/grub/i386-pc/*.mod  "${ISO_DIR}/boot/grub/i386-pc/" 2>/dev/null || true
        cp /usr/lib/grub/i386-pc/*.lst  "${ISO_DIR}/boot/grub/i386-pc/" 2>/dev/null || true
        # Copy eltorito boot image
        cp /usr/lib/grub/i386-pc/cdboot.img   "${ISO_DIR}/boot/grub/i386-pc/eltorito.img" 2>/dev/null || \
        cp /usr/lib/grub/i386-pc/eltorito.img "${ISO_DIR}/boot/grub/i386-pc/eltorito.img" 2>/dev/null || true
        # Copy boot_hybrid.img for MBR hybrid
        cp /usr/lib/grub/i386-pc/boot_hybrid.img "${WORK_DIR}/boot_hybrid.img" 2>/dev/null || true
    fi

    # Copy GRUB EFI modules
    if [ -d "/usr/lib/grub/x86_64-efi" ]; then
        cp /usr/lib/grub/x86_64-efi/*.mod "${ISO_DIR}/boot/grub/x86_64-efi/" 2>/dev/null || true
        cp /usr/lib/grub/x86_64-efi/*.lst "${ISO_DIR}/boot/grub/x86_64-efi/" 2>/dev/null || true
    fi

    # Copy GRUB font
    if [ -f "/usr/share/grub/unicode.pf2" ]; then
        cp /usr/share/grub/unicode.pf2 "${ISO_DIR}/boot/grub/fonts/"
    fi

    # Minimal GRUB theme
    cat > "${ISO_DIR}/boot/grub/themes/kavryx/theme.txt" << 'EOF'
# Kavryx OS GRUB Theme
desktop-color: "#0A0A0F"
title-text: ""
+ label {
    text   = "KAVRYX OS 1.0 PHANTOM"
    font   = "Unknown Regular 18"
    color  = "#6C63FF"
    align  = "center"
    preferred_size = (0, 40)
}
+ boot_menu {
    left     = 20%
    width    = 60%
    top      = 30%
    height   = 40%
    item_font = "Unknown Regular 13"
    item_color       = "#8888AA"
    selected_item_color = "#E8E8FF"
    item_height = 32
    item_padding = 10
    scrollbar = false
}
EOF

    ok "GRUB configured"
}

# ── Create ISO manifest ────────────────────────────────────────
create_manifest() {
    log "Creating filesystem manifest..."
    chroot "${CHROOT_DIR}" dpkg-query -W \
        --showformat='${Package} ${Version}\n' \
        > "${ISO_DIR}/casper/filesystem.manifest" 2>/dev/null || true

    # Packages to remove after install (live-only)
    echo "casper
live-config
live-config-systemd" > "${ISO_DIR}/casper/filesystem.manifest-remove"

    # README
    cat > "${ISO_DIR}/README.diskdefines" << EOF
#define DISKNAME  ${OS_NAME} ${OS_VERSION} ${OS_CODENAME}
#define TYPE  binary
#define TYPEbinary  1
#define ARCH  amd64
#define ARCHamd64  1
#define DISKNUM  1
#define DISKNUM1  1
#define TOTALNUM  0
#define TOTALNUM0  1
EOF

    # Release notes
    cat > "${ISO_DIR}/release.txt" << EOF
${OS_NAME} ${OS_VERSION} (${OS_CODENAME})
Build Date: $(date '+%Y-%m-%d %H:%M:%S IST')
Architecture: ${OS_ARCH}
Base: Ubuntu ${UBUNTU_RELEASE} LTS (22.04)
Kernel: Linux (mainline, full hardware support — GPU/Wi-Fi/Bluetooth/USB)
Desktop: KavDE (custom Python/PyQt6 shell)
AI: KavAI (local assistant)
Security: KavShield (MAC/audit/sandbox wrapper)

Support: sumitranjanhisu@gmail.com
Website: https://kavryx.in
GitHub:  https://github.com/kavryx-os/kavryx-os
EOF

    ok "Manifest created"
}

# ── Build EFI image ───────────────────────────────────────────
build_efi() {
    log "Building EFI boot image..."

    # Create EFI bootloader using grub-mkimage
    if command -v grub-mkimage &>/dev/null && \
       [ -d "/usr/lib/grub/x86_64-efi" ]; then
        grub-mkimage \
            --directory /usr/lib/grub/x86_64-efi \
            --prefix /boot/grub \
            --output "${ISO_DIR}/EFI/BOOT/BOOTx64.EFI" \
            --format x86_64-efi \
            --compression auto \
            fat iso9660 part_gpt part_msdos \
            normal boot linux echo configfile \
            loopback chain efifwsetup efi_gop \
            sleep loadenv cat \
            >> "$LOG_FILE" 2>&1 && ok "EFI bootloader built" || \
            warn "EFI build failed (ISO will still boot BIOS via grub-mkrescue)"
    fi

    # Create EFI disk image for hybrid ISO
    if command -v mkdosfs &>/dev/null && \
       [ -f "${ISO_DIR}/EFI/BOOT/BOOTx64.EFI" ]; then
        EFI_IMG="${ISO_DIR}/boot/grub/efiboot.img"
        dd if=/dev/zero of="$EFI_IMG" bs=1M count=5 status=none
        mkdosfs -F 12 "$EFI_IMG" >> "$LOG_FILE" 2>&1
        mmd  -i "$EFI_IMG" ::/EFI ::/EFI/BOOT 2>/dev/null || true
        mcopy -i "$EFI_IMG" \
              "${ISO_DIR}/EFI/BOOT/BOOTx64.EFI" ::/EFI/BOOT/ 2>/dev/null || true
        ok "EFI disk image created"
    fi
}

# ── Assemble final ISO ────────────────────────────────────────
create_iso() {
    log "Creating ISO image: ${ISO_NAME}..."

    cd "$WORK_DIR"

    # Method 1: grub-mkrescue (most reliable, handles BIOS+EFI)
    if command -v grub-mkrescue &>/dev/null; then
        log "Using grub-mkrescue..."
        grub-mkrescue \
            --output="${WORK_DIR}/${ISO_NAME}" \
            --modules="all_video boot cat chain configfile echo \
                       ext2 fat font gfxmenu gfxterm gzio halt \
                       iso9660 jpeg linux loadenv loopback ls \
                       normal part_gpt part_msdos png reboot \
                       search search_fs_file search_fs_uuid \
                       search_label sleep squash4 test" \
            "${ISO_DIR}" \
            -- -volid "${ISO_LABEL}" \
               -appid "${OS_NAME} ${OS_VERSION} ${OS_CODENAME}" \
               -publisher "Kavryx OS Project" \
            >> "$LOG_FILE" 2>&1 && {
            ok "ISO created via grub-mkrescue"
        } || {
            warn "grub-mkrescue failed, trying xorriso..."
            _xorriso_build
        }
    else
        _xorriso_build
    fi

    ok "ISO: ${WORK_DIR}/${ISO_NAME}"
    ISO_SIZE=$(du -sh "${WORK_DIR}/${ISO_NAME}" | cut -f1)
    ok "Size: ${ISO_SIZE}"
    sha256sum "${WORK_DIR}/${ISO_NAME}" > "${WORK_DIR}/${ISO_NAME}.sha256"
    ok "SHA256: $(cut -d' ' -f1 ${WORK_DIR}/${ISO_NAME}.sha256)"
}

_xorriso_build() {
    log "Building ISO with xorriso..."

    # Build EFI image first if not done
    EFI_IMG="${ISO_DIR}/boot/grub/efiboot.img"

    # Try with BIOS+EFI hybrid
    if [ -f "${WORK_DIR}/boot_hybrid.img" ] && \
       [ -f "${ISO_DIR}/boot/grub/i386-pc/eltorito.img" ]; then
        xorriso -as mkisofs \
            -iso-level 3 \
            -full-iso9660-filenames \
            -volid "${ISO_LABEL}" \
            -appid "${OS_NAME} ${OS_VERSION} ${OS_CODENAME}" \
            -publisher "Kavryx OS Project" \
            -joliet -joliet-long \
            -rational-rock \
            -b boot/grub/i386-pc/eltorito.img \
            -no-emul-boot -boot-load-size 4 -boot-info-table \
            --grub2-boot-info \
            --grub2-mbr "${WORK_DIR}/boot_hybrid.img" \
            -output "${WORK_DIR}/${ISO_NAME}" \
            "${ISO_DIR}" >> "$LOG_FILE" 2>&1 && return 0
    fi

    # Simple fallback — BIOS only
    xorriso -as mkisofs \
        -iso-level 3 \
        -full-iso9660-filenames \
        -volid "${ISO_LABEL}" \
        -rational-rock \
        -joliet \
        -output "${WORK_DIR}/${ISO_NAME}" \
        "${ISO_DIR}" >> "$LOG_FILE" 2>&1
}

# ── Main ──────────────────────────────────────────────────────
main() {
    echo ""
    echo -e "${BOLD}${CYAN}════════════════════════════════════════════════════${NC}"
    echo -e "${BOLD}  KAVRYX OS ${OS_VERSION} (${OS_CODENAME}) — ISO Build System${NC}"
    echo -e "${CYAN}════════════════════════════════════════════════════${NC}"
    echo -e "  Build log: ${LOG_FILE}"
    echo -e "${CYAN}════════════════════════════════════════════════════${NC}"
    echo ""

    START_TIME=$SECONDS

    check_deps
    clean_build
    bootstrap_base
    mount_chroot

    # Ensure unmount on exit
    trap 'umount_chroot; echo -e "\n${RED}Build interrupted!${NC}"; exit 1' INT TERM

    configure_chroot

    # Fix DNS inside chroot — copying host's resolv.conf symlink
    # (systemd-resolved stub 127.0.0.53) is useless inside chroot.
    # Write real public DNS servers directly.
    rm -f "${CHROOT_DIR}/etc/resolv.conf"
    cat > "${CHROOT_DIR}/etc/resolv.conf" << 'EOF'
nameserver 8.8.8.8
nameserver 1.1.1.1
nameserver 8.8.4.4
EOF
    log "DNS configured inside chroot (8.8.8.8, 1.1.1.1)"

    install_packages
    install_kavryx_files
    verify_kernel
    umount_chroot

    copy_kernel
    create_squashfs
    install_grub
    create_manifest
    build_efi
    create_iso

    ELAPSED=$((SECONDS - START_TIME))
    MINS=$((ELAPSED/60))
    SECS=$((ELAPSED%60))

    echo ""
    echo -e "${BOLD}${GREEN}════════════════════════════════════════════════════${NC}"
    echo -e "${BOLD}  ✅ BUILD COMPLETE!${NC}"
    echo -e "${GREEN}════════════════════════════════════════════════════${NC}"
    echo -e "  ISO:      ${WORK_DIR}/${ISO_NAME}"
    echo -e "  Size:     $(du -sh ${WORK_DIR}/${ISO_NAME} | cut -f1)"
    echo -e "  Checksum: ${WORK_DIR}/${ISO_NAME}.sha256"
    echo -e "  Time:     ${MINS}m ${SECS}s"
    echo -e "${GREEN}════════════════════════════════════════════════════${NC}"
    echo ""
    echo -e "  Flash to USB:  sudo dd if=${ISO_NAME} of=/dev/sdX bs=4M status=progress"
    echo -e "  Or use:        sudo ${REPO_DIR}/scripts/make-usb.sh /dev/sdX"
    echo ""
}

main "$@"
