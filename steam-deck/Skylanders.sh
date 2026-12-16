#!/bin/bash
# Starts the launcher. "Skylanders.sh --check" only says whether this system has what the games need.
cd "$(dirname "$(readlink -f "$0")")" || exit 1

# Programs unpacked from a USB stick or the network may have lost their "may be run" mark.
programs=(coreoflight 3DS/*/ssa 3DS/*/giants 3DS/*/sf 3DS/*/tt 3DS/*/scr "SSAPort/build/runtime/Skylanders Spyro's Adventure")
for p in "${programs[@]}"; do [ -f "$p" ] && [ ! -x "$p" ] && chmod +x "$p"; done

# The system's own libraries are used. One that it does not have is taken from lib/spare (which may need another).
for round in 1 2 3 4 5 6; do
  missing=$(for p in "${programs[@]}"; do [ -f "$p" ] && env -u LD_PRELOAD ldd "$p" 2>/dev/null; done | sed -n 's/^[[:space:]]*\([^ ]*\) => not found.*/\1/p' | sort -u)
  found=
  for lib in $missing; do
    [ -f "lib/spare/$lib" ] && [ ! -e "lib/$lib" ] && cp "lib/spare/$lib" "lib/$lib" && found=1
  done
  [ -n "$found" ] || break
done

if [ "$1" = --check ]; then
  [ -z "$missing" ] && echo "Everything is there." || echo "Missing: $missing"
  exit
fi

# X11 (Desktop Mode has it too): the one way all the programs open their window in both modes.
export SDL_VIDEO_DRIVER=x11
exec ./coreoflight "$@"
