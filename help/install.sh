#!/bin/bash

# Copyright (©) 2003-2026 Teus Benschop.

# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 3 of the License, or
# (at your option) any later version.

# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.

# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.

set -euo pipefail

if [[ $EUID -ne 0 ]]; then
    echo Error: this script must be run as root
    false
fi

script_path=$(readlink -f -- "${BASH_SOURCE[0]}")
echo "Running script $script_path"

echo Updating the software sources
if command -v apt; then
    apt update
fi

# One could think of running $ apt upgrade now.
# But this could lead to more problems than it would resolve.
# So, the script does not run that.

echo Installing the software Bibledit relies on

if command -v apt; then
  apt update
  echo Installing dependencies through apt...
  # On Debian and derivates it is sufficient to use the --yes switch only.
  # The package manager apt is also found on openSUSE, and there is also needs --assume-yes.
  apt --yes --assume-yes install build-essential
  apt --yes --assume-yes install cmake
  apt --yes --assume-yes install git
  apt --yes --assume-yes install zip
  apt --yes --assume-yes install pkgconf
  apt --yes --assume-yes install libcurl4-openssl-dev
  apt --yes --assume-yes install libssl-dev
  apt --yes --assume-yes install libatspi2.0-dev
  apt --yes --assume-yes install libgtk-3-dev
  apt --yes --assume-yes install libwebkit2gtk-4.1-dev
  apt --yes --assume-yes install libxml2-dev
  apt --yes --assume-yes install curl
  apt --yes --assume-yes install libutf8proc-dev
  apt --yes --assume-yes install libpugixml-dev
fi

# Fedora.
if command -v dnf; then
  echo Installing dependencies through dnf...
  dnf --assumeyes install cmake
  dnf --assumeyes install gcc-c++
  dnf --assumeyes install git
  dnf --assumeyes install zip
  dnf --assumeyes install pkgconfig
  dnf --assumeyes install libcurl-devel
  dnf --assumeyes install openssl-devel
  dnf --assumeyes install gtk3-devel
  dnf --assumeyes install webkitgtk4-devel
  dnf --assumeyes install curl
  dnf --assumeyes install make
  dnf --assumeyes install utf8proc-devel
  dnf --assumeyes install pugixml-devel
  dnf --assumeyes install gst-devtools-devel
fi

# CentOS
if command -v yum; then
  echo Installing dependencies through yum...
  yum --assumeyes install cmake
  yum --assumeyes install gcc-c++
  yum --assumeyes install git
  yum --assumeyes install zip
  yum --assumeyes install unzip
  yum --assumeyes install pkgconfig
  yum --assumeyes install libcurl-devel
  yum --assumeyes install openssl-devel
  yum --assumeyes install gtk3-devel
  yum --assumeyes install webkitgtk3-devel
  yum --assumeyes install libwebkit2gtk-devel
  yum --assumeyes install webkitgtk4-devel
  yum --assumeyes install curl
  yum --assumeyes install make
  yum --assumeyes install utf8proc-devel
  yum --assumeyes install pugixml-devel
fi

# openSUSE
if command -v zypper; then
  echo Installing dependencies through zypper...
  zypper -n --non-interactive --no-gpg-checks install cmake
  zypper -n --non-interactive --no-gpg-checks install gcc-c++
  zypper -n --non-interactive --no-gpg-checks install git
  zypper -n --non-interactive --no-gpg-checks install zip
  zypper -n --non-interactive --no-gpg-checks install pkg-config
  zypper -n --non-interactive --no-gpg-checks install libcurl-devel
  zypper -n --non-interactive --no-gpg-checks install libopenssl-devel
  zypper -n --non-interactive --no-gpg-checks install cairo-devel
  zypper -n --non-interactive --no-gpg-checks install gtk3-devel
  zypper -n --non-interactive --no-gpg-checks install webkit2gtk3-devel
  zypper -n --non-interactive --no-gpg-checks install curl
  zypper -n --non-interactive --no-gpg-checks install make
  zypper -n --non-interactive --no-gpg-checks install utf8proc-devel
  zypper -n --non-interactive --no-gpg-checks install pugixml-devel
  zypper -n --non-interactive --no-gpg-checks install libxml2-devel
fi

cd
URL=$(curl -s https://api.github.com/repos/bibledit/linux/releases/latest | grep "browser_download_url.*gz" | cut -d : -f 2,3 | tr -d \")
TARBALL=$(basename $URL)
# shellcheck disable=SC2086
rm -f $TARBALL
# Don't use quotes to avoid "Scheme missing" error from wget.
wget --continue --tries=100 $URL
tar xf "$TARBALL"
cd bibledit*/
cmake -B build -DBUILD_UNITTESTS=OFF -DHAVE_LINUX=ON
cmake --build build -j3
cmake --install build
# Remove the script, so people cannot reuse it.
# Reusing scripts have given problems in the past as newer scripts were different.
rm "$SCRIPT_PATH"
echo Completed installing Bibledit
