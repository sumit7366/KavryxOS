#!/usr/bin/env bash
# ============================================================
# KAVRYX OS — build-kavcore.sh
# Builds the KavCore kernel to kavcore.elf
# Requires: gcc (cross-compile x86_64-elf), nasm, ld
# ============================================================

set -e
trap 'echo "[BUILD] ERROR at line $LINENO"; exit 1' ERR

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# ── Toolchain ─────────────────────────────────────────────────
CC="${CC:-gcc}"
NASM="${NASM:-nasm}"
LD="${LD:-ld}"

# If cross-compiler available, prefer it
if command -v x86_64-elf-gcc &>/dev/null; then
    CC="x86_64-elf-gcc"
    LD="x86_64-elf-ld"
fi

# ── Flags ─────────────────────────────────────────────────────
CFLAGS=(
    -std=c11
    -ffreestanding
    -fno-stack-protector
    -fno-pie
    -fno-pic
    -mno-red-zone
    -mno-mmx
    -mno-sse
    -mno-sse2
    -O2
    -Wall
    -Wextra
    -Iinclude
    -DKAVRYX_KERNEL
    -mcmodel=kernel
)

NASM_FLAGS=(-f elf64)

LD_FLAGS=(
    -T kernel.ld
    -nostdlib
    --no-dynamic-linker
    -z max-page-size=0x1000
)

OUT_DIR="build"
mkdir -p "$OUT_DIR"

echo "[BUILD] ══════════════════════════════════════════"
echo "[BUILD] KavCore Kernel v1.0-Phantom"
echo "[BUILD] CC:   $CC"
echo "[BUILD] LD:   $LD"
echo "[BUILD] NASM: $NASM"
echo "[BUILD] ══════════════════════════════════════════"

# ── Assembly files ─────────────────────────────────────────────
ASM_SOURCES=(
    arch/x86_64/boot.asm
    arch/x86_64/isr_stubs.asm
)

ASM_OBJECTS=()
for src in "${ASM_SOURCES[@]}"; do
    obj="$OUT_DIR/$(basename "${src%.asm}").o"
    echo "[NASM] $src → $obj"
    $NASM "${NASM_FLAGS[@]}" "$src" -o "$obj"
    ASM_OBJECTS+=("$obj")
done

# ── C source files ─────────────────────────────────────────────
C_SOURCES=(
    core/kernel_main.c
    core/syscall.c
    mm/mm.c
    proc/proc.c
    sched/sched.c
    fs/vfs.c
    security/kavshield.c
    ai/kavai_kernel.c
    arch/x86_64/idt.c
)

C_OBJECTS=()
for src in "${C_SOURCES[@]}"; do
    obj="$OUT_DIR/$(basename "${src%.c}").o"
    echo "[CC  ] $src → $obj"
    $CC "${CFLAGS[@]}" -c "$src" -o "$obj"
    C_OBJECTS+=("$obj")
done

# ── Stub objects for missing subsystems ────────────────────────
cat > "$OUT_DIR/stubs.c" << 'EOF'
/* Minimal stubs for subsystems not yet fully implemented */
void hal_init(void)     {}
void drivers_init(void) {}
void net_init(void)     {}
void power_init(void)   {}
__attribute__((noreturn)) void proc_exit_stub(void) { for(;;); }
EOF

$CC "${CFLAGS[@]}" -c "$OUT_DIR/stubs.c" -o "$OUT_DIR/stubs.o"
C_OBJECTS+=("$OUT_DIR/stubs.o")

# ── Link ───────────────────────────────────────────────────────
echo "[LD  ] Linking kavcore.elf..."
$LD "${LD_FLAGS[@]}" \
    "${ASM_OBJECTS[@]}" \
    "${C_OBJECTS[@]}" \
    -o "$OUT_DIR/kavcore.elf"

# ── Verify ────────────────────────────────────────────────────
if command -v readelf &>/dev/null; then
    echo "[INFO] ELF info:"
    readelf -h "$OUT_DIR/kavcore.elf" | grep -E "Type|Entry|Class"
fi

SIZE=$(du -sh "$OUT_DIR/kavcore.elf" | cut -f1)
echo ""
echo "[BUILD] ✅ kavcore.elf built successfully ($SIZE)"
echo "[BUILD] Output: kernel/build/kavcore.elf"
