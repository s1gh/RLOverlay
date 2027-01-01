#!/usr/bin/env bash
# Run after CTest. Keep native Arch builds independent of the portable toolchain.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-arch}
case "$mode" in
    arch|portable) ;;
    *) echo "usage: bash packaging/linux.sh [arch|portable]" >&2; exit 2 ;;
esac
version=$(sed -n 's/^CMAKE_PROJECT_VERSION:STATIC=//p' build/CMakeCache.txt)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]
out="$PWD/build/packages"
mkdir -p "$out"
work=$(mktemp -d "$PWD/build/package.XXXXXXXX")
export RLO_STAGE="$work/stage"
DESTDIR="$RLO_STAGE" cmake --install build --prefix /usr
if [[ $mode == arch ]]; then
    sed "s/^pkgver=.*/pkgver=$version/" packaging/PKGBUILD > "$work/PKGBUILD"
    (cd "$work" && PKGDEST="$out" PKGEXT=.pkg.tar.zst makepkg --nodeps --force)
    test -s "$out/rloverlay-$version-1-x86_64.pkg.tar.zst"
    exit 0
fi

# The portable tree has a private Qt installation. Leave the dynamic loader,
# glibc and graphics drivers to the host.
bundle="$work/RLOverlay"
cp -a "$RLO_STAGE/usr" "$bundle"
mkdir -p "$bundle/lib" "$bundle/qt"
qt=$(qtpaths6 --query QT_INSTALL_PLUGINS)
libdir=$(qtpaths6 --query QT_INSTALL_LIBS)
test -f "$libdir/libssl.so.3"
for group in platforms platforminputcontexts imageformats iconengines sqldrivers tls \
             wayland-shell-integration wayland-decoration-client \
             wayland-graphics-integration-client xcbglintegrations; do
    if [[ -d "$qt/$group" ]]; then cp -a "$qt/$group" "$bundle/qt/"; fi
done
find "$bundle/qt/sqldrivers" -type f ! -name libqsqlite.so -delete
test -f "$bundle/qt/sqldrivers/libqsqlite.so"
test -f "$bundle/qt/iconengines/libqsvgicon.so"
test -f "$bundle/qt/imageformats/libqsvg.so"
test -f "$bundle/qt/tls/libqopensslbackend.so"
test -f "$bundle/qt/platforms/libqxcb.so"
test -f "$bundle/qt/platforms/libqoffscreen.so"
compgen -G "$bundle/qt/platforms/*wayland*.so" >/dev/null
compgen -G "$bundle/qt/wayland-shell-integration/*layer*.so" >/dev/null
printf '[Paths]\nPrefix=..\nPlugins=qt\n' > "$bundle/bin/qt.conf"
mapfile -t modules < <(find "$bundle/qt" -type f -name '*.so')
ldd "$bundle/bin/rloverlay" "${modules[@]}" "$libdir/libssl.so.3" > "$work/deps"
if grep 'not found' "$work/deps"; then exit 1; fi
while read -r lib; do
    case "${lib##*/}" in
        # Host font rules can require a newer parser than the build image has.
        libfontconfig.so.*) continue;;
        libc.so.*|libdl.so.*|libm.so.*|libpthread.so.*|libresolv.so.*|librt.so.*|libutil.so.*|libGL*.so.*|libEGL*.so.*|libdrm*.so.*|libgbm.so.*|libvulkan.so.*) continue;;
    esac
    cp -L "$lib" "$bundle/lib/"
done < <(awk '$2=="=>" && $3 ~ /^\// {print $3}' "$work/deps" | sort -u)
cp -L "$libdir/libssl.so.3" "$libdir/libcrypto.so.3" "$bundle/lib/"
# hyprctl must load the compositor's system libraries. In particular, the
# bundled libstdc++ may lack symbols required by a rolling-release desktop.
mkdir -p "$bundle/host-tools"
cat > "$bundle/host-tools/hyprctl" <<'HOST'
#!/bin/sh
export PATH="$RLO_HOST_PATH"
if [ -n "$RLO_HOST_LIBRARY_PATH" ]; then
    export LD_LIBRARY_PATH="$RLO_HOST_LIBRARY_PATH"
else
    unset LD_LIBRARY_PATH
fi
unset QT_PLUGIN_PATH
exec hyprctl "$@"
HOST
chmod +x "$bundle/host-tools/hyprctl"
cat > "$bundle/rloverlay" <<'LAUNCH'
#!/bin/sh
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
if command -v hyprctl >/dev/null 2>&1 && [ -z "${RLO_HOST_PATH:-}" ]; then
    export RLO_HOST_PATH="$PATH" RLO_HOST_LIBRARY_PATH="${LD_LIBRARY_PATH:-}"
    export PATH="$base/host-tools:$PATH"
fi
export LD_LIBRARY_PATH="$base/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$base/qt"
exec "$base/bin/rloverlay" "$@"
LAUNCH
chmod +x "$bundle/rloverlay"
(cd "$work" && QT_QPA_PLATFORM=offscreen ./RLOverlay/rloverlay --preview --mode static \
    --duration 400 --no-shortcuts --layout-file "$work/layouts.json" --diagnostics "$work/metrics.json")
grep -q scoreboard "$work/metrics.json"
tar -C "$work" -czf "$out/RLOverlay-Linux-x86_64.tar.gz" RLOverlay

# The archive and the AppImage ship the identical tested application tree.
appdir="$work/RLOverlay.AppDir"
mkdir "$appdir"
mv "$bundle" "$appdir/usr"
cp packaging/rloverlay.desktop packaging/rloverlay.svg "$appdir/"
ln -s rloverlay.svg "$appdir/.DirIcon"
cat > "$appdir/AppRun" <<'LAUNCH'
#!/bin/sh
base=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
exec "$base/usr/rloverlay" "$@"
LAUNCH
chmod +x "$appdir/AppRun"
desktop-file-validate "$appdir/rloverlay.desktop"
image="$out/RLOverlay-x86_64.AppImage"
python3 packaging/appimage-runtime.py "$work/runtime"
mksquashfs "$appdir" "$work/root.squashfs" -noappend -all-root -comp zstd -no-progress
cat "$work/runtime" "$work/root.squashfs" > "$image"
chmod +x "$image"
test "$("$image" --appimage-offset)" = "$(stat -c %s "$work/runtime")"
# Hosted runners have no FUSE mount. Exercise the actual runtime and AppRun.
QT_QPA_PLATFORM=offscreen "$image" --appimage-extract-and-run --version | grep -F "$version"
