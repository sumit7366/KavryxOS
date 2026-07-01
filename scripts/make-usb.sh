#!/usr/bin/env bash
# ============================================================
# KAVRYX OS — make-usb.sh
# Flash Kavryx OS ISO to USB drive
# Usage: sudo ./scripts/make-usb.sh /dev/sdX
# ============================================================
set -e

RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[0;33m'
CYAN='\033[0;36m'; BOLD='\033[1m'; NC='\033[0m'

ISO=$(ls "$(dirname "$0")/../build-iso/"*.iso 2>/dev/null | head -1)
DEVICE="${1:-}"

[ "$EUID" -ne 0 ] && { echo -e "${RED}Run as root: sudo $0 /dev/sdX${NC}"; exit 1; }
[ -z "$DEVICE" ] && { echo -e "${RED}Usage: sudo $0 /dev/sdX${NC}"; exit 1; }
[ -z "$ISO" ]    && { echo -e "${RED}No ISO found. Run build.sh first.${NC}"; exit 1; }
[ ! -b "$DEVICE" ] && { echo -e "${RED}Not a block device: $DEVICE${NC}"; exit 1; }

echo -e "${BOLD}${RED}WARNING: ALL DATA ON $DEVICE WILL BE ERASED!${NC}"
echo -e "ISO: $ISO"
echo -e "Device: $DEVICE ($(lsblk -dno SIZE "$DEVICE" 2>/dev/null || echo '?'))"
echo -ne "${YELLOW}Type 'yes' to continue: ${NC}"
read -r confirm
[ "$confirm" != "yes" ] && { echo "Aborted."; exit 0; }

echo -e "${CYAN}Flashing...${NC}"
dd if="$ISO" of="$DEVICE" bs=4M status=progress oflag=sync
sync
echo -e "${GREEN}Done! Boot from $DEVICE to run Kavryx OS.${NC}"
