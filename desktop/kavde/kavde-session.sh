#!/bin/bash
# KavDE session wrapper
export QT_QPA_PLATFORM=xcb
export QT_STYLE_OVERRIDE=Fusion
export GDK_BACKEND=x11
export XDG_CURRENT_DESKTOP=KavDE
export KAVRYX_SESSION=1

# Start compositor if available
picom --daemon 2>/dev/null &

# Start notification daemon
dunst &

exec python3 /opt/kavryx/desktop/kavde/kavde.py "$@"
