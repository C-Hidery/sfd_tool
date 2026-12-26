#!/bin/bash

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ryan Crepa

# sfd_tool DEB build script
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$SCRIPT_DIR/.."
cd "$REPO_ROOT"

APPNAME="sfd_tool"
PKGNAME="sfd-tool"

# 统一使用根目录 VERSION.txt 中的版本号
VERSION=$(head -n1 VERSION.txt)
ARCHIVE="${PKGNAME}-${VERSION}"

# 设置环境变量
export DEBFULLNAME="RyanCrepa"
export DEBEMAIL="Ryan110413@outlook.com"

echo "=== Building $PKGNAME version $VERSION ==="

# 清理旧文件
rm -rf dist packaging/debian/$PKGNAME
make clean 2>/dev/null || true

# 创建临时构建目录
rm -rf /tmp/build-$PKGNAME
mkdir -p /tmp/build-$PKGNAME/$ARCHIVE

# 复制文件
cp -r CMakeLists.txt version.h.in *.rc icon.* *.cpp *.h VERSION.txt LICENSE.txt *.md Makefile 80-spd.rules \
    third_party ui packaging scripts locale core pages docs \
    /tmp/build-$PKGNAME/$ARCHIVE/
[ -f icon.png ] && cp icon.png /tmp/build-$PKGNAME/$ARCHIVE/
cp packaging/sfd_tool.desktop /tmp/build-$PKGNAME/$ARCHIVE/

# 复制 debian 目录
if [ -d packaging/debian ]; then
    cp -r packaging/debian /tmp/build-$PKGNAME/$ARCHIVE/
    cp packaging/man_sfd-tool.1 /tmp/build-$PKGNAME/$ARCHIVE/
else
    echo "Error: No debian directory found"
    exit 1
fi

# 进入构建目录
cd /tmp/build-$PKGNAME/$ARCHIVE

# 构建包
dpkg-buildpackage -us -uc -b

# 复制生成的包到 dist/ 和 home 目录
DIST_DIR="$REPO_ROOT/dist"
mkdir -p "$DIST_DIR"
cp ../*.deb "$DIST_DIR/"
cp ../*.deb ~/ 2>/dev/null || true

echo "=== Build complete ==="
echo "Packages:"
ls -la "$DIST_DIR"/*.deb

echo "Package copied to $DIST_DIR and home (~) directory."
