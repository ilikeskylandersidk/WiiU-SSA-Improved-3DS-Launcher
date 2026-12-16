# Builds SDL3 for the Steam Deck version (setup.ps1 puts its source in linux/src/SDL) into linux/sdl.
set -e
cd "$(dirname "$0")/linux/src/SDL"
# The sysroot's links are copies on Windows: the library's own name comes from its header instead.
grep -q 'deckso' cmake/sdlchecks.cmake || sed -i '/^    set(${_LNAME}_LIB_SONAME ${_LIB_REGEXD})/i\    execute_process(COMMAND llvm-readelf -d "${_LIB_REALPATH}" OUTPUT_VARIABLE _deckso)\n    if(_deckso MATCHES "SONAME[^\\[]*\\\\[([^]]+)\\\\]")\n      set(_LIB_REGEXD "${CMAKE_MATCH_1}")\n    endif()' cmake/sdlchecks.cmake
rm -rf ../../sdl-build
cmake -S . -B ../../sdl-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$(cygpath -m "$PWD/../../../linux.cmake")" -DSDL_WAYLAND=OFF -DSDL_X11_XTEST=OFF -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_INSTALL_DOCS=OFF -DSDL_STATIC=OFF -DCMAKE_INSTALL_PREFIX="$(cygpath -m "$PWD/../../sdl")" > ../../sdl.log 2>&1 || { tail -30 ../../sdl.log; exit 1; }
ninja -C ../../sdl-build install >> ../../sdl.log 2>&1 || { grep -A5 'error' ../../sdl.log | head -40; exit 1; }
ls -la ../../sdl/lib
