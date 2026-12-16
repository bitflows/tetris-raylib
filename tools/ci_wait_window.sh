#!/bin/sh
# Wait for the Tetris game window to appear AND become focusable, then print
# its window ID (stdout). CI smoke steps call this instead of a fixed sleep +
# windowfocus.
#
# Why polling: under ASan + software GL the game takes seconds to initialize,
# and the X window can exist (xdotool search finds it) before it is mapped --
# X_SetInputFocus on an unmapped window fails with BadMatch, which killed the
# step once on CI. --onlyvisible restricts the search to mapped windows, and
# windowfocus is retried until it succeeds.
#
# Usage: WIN=$(bash tools/ci_wait_window.sh [timeout_seconds])
# Exits non-zero (with a message on stderr) if no focusable window appears.
deadline=$(( $(date +%s) + ${1:-15} ))
while [ "$(date +%s)" -lt "$deadline" ]; do
    win=$(xdotool search --onlyvisible --name "Tetris 3D" 2>/dev/null | head -1)
    if [ -n "$win" ] && xdotool windowfocus --sync "$win" 2>/dev/null; then
        echo "$win"
        exit 0
    fi
    sleep 0.2
done
echo "FAIL: game window never became focusable" >&2
exit 1