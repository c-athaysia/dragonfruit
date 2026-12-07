#!/bin/sh
# Builds the Void Linux package. Run as root on Void, from the repository root:
#
#   packaging/void/build.sh <version> <outdir>
#
# Writes dragonfruit-<version>_1.<arch>.xbps into <outdir>. The release
# workflow runs this in a Void container. The dependency lists follow Void's
# mangowc template, plus what the canvas shader needs.
set -eu

version=$1
out=$(mkdir -p "$2" && cd "$2" && pwd)
arch=$(xbps-uhelper arch)

xbps-install -Syu xbps
xbps-install -Syu
xbps-install -y gcc meson ninja pkg-config git \
	wayland-devel wayland-protocols wlroots0.20-devel scenefx-devel \
	pcre2-devel cJSON-devel pango-devel libglvnd-devel libgbm-devel \
	libinput-devel libxkbcommon-devel libdrm-devel pixman-devel \
	libxcb-devel xcb-util-wm-devel

work=$(mktemp -d)
meson setup "$work/build" --prefix=/usr --sysconfdir=/etc \
	--buildtype=release -Dxwayland=enabled
ninja -C "$work/build"
DESTDIR="$work/dest" meson install -C "$work/build" --no-rebuild
install -Dm644 LICENSE "$work/dest/usr/share/licenses/dragonfruit/LICENSE"

cd "$out"
xbps-create -A "$arch" -n "dragonfruit-${version}_1" \
	-s "An infinite-canvas Wayland compositor forked from Mango" \
	-H https://codeberg.org/central-lambda-group/dragonfruit \
	-l GPL-3.0-or-later \
	-m "Lucien <lucien09@proton.me>" \
	-D "glibc>=2.41_1 wayland>=1.23.1_1 wlroots0.20>=0.20.0_1 scenefx>=0.5_1 \
libinput>=1.27.1_1 libdrm>=0_1 libxkbcommon>=0_1 pixman>=0_1 pcre2>=0_1 \
cJSON>=0_1 pango>=0_1 cairo>=0_1 glib>=0_1 libglvnd>=0_1 libgbm>=0_1 \
libxcb>=0_1 xcb-util-wm>=0_1 xorg-server-xwayland>=0_1" \
	-F /etc/dragonfruit/config.conf \
	"$work/dest"
rm -rf "$work"
