#!/bin/bash

# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ryan Crepa

# sfd_tool RPM build script
set -e

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$SCRIPT_DIR/.."
cd "$REPO_ROOT"

VERSION=$(head -n1 VERSION.txt)
APPNAME="sfd_tool"
PKGNAME="sfd-tool"

echo "=== Building $PKGNAME RPM version $VERSION ==="

# 清理
make clean 2>/dev/null || true
rm -rf ~/rpmbuild

# 设置 RPM 构建环境
mkdir -p ~/rpmbuild/{SOURCES,SPECS,RPMS,SRPMS,BUILD}

# 创建源码包
rm -rf /tmp/$PKGNAME-$VERSION
mkdir -p /tmp/$PKGNAME-$VERSION
cp -r CMakeLists.txt version.h.in *.rc icon.* *.cpp *.h VERSION.txt LICENSE.txt *.md Makefile 80-spd.rules third_party ui packaging scripts locale core pages docs /tmp/$PKGNAME-$VERSION/
[ -f icon.png ] && cp icon.png /tmp/$PKGNAME-$VERSION/
cp packaging/sfd_tool.desktop /tmp/$PKGNAME-$VERSION/
cp packaging/man_sfd-tool.1 /tmp/$PKGNAME-$VERSION/

# 复制 spec 文件
if [ -f packaging/rpm-build/$PKGNAME.spec ]; then
    cp packaging/rpm-build/$PKGNAME.spec ~/rpmbuild/SPECS/
else
    echo "Error: $PKGNAME.spec not found"
    exit 1
fi

# 创建 tarball
cd /tmp
tar -czf ~/rpmbuild/SOURCES/$PKGNAME-$VERSION.tar.gz $PKGNAME-$VERSION
cd -

# 构建 RPM
rpmbuild -ba ~/rpmbuild/SPECS/$PKGNAME.spec

DIST_DIR="$REPO_ROOT/dist"
mkdir -p "$DIST_DIR"
cp ~/rpmbuild/RPMS/*/*.rpm "$DIST_DIR/"
cp ~/rpmbuild/RPMS/*/*.rpm ~/
cp ~/rpmbuild/SRPMS/*.rpm "$DIST_DIR/" 2>/dev/null || true

echo "=== RPM Build complete ==="
echo "RPM packages created in:"
ls -la "$DIST_DIR"/*.rpm 2>/dev/null || echo "Check ~/rpmbuild/RPMS/"
echo "Package copied to $DIST_DIR and home (~) directory."