# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ryan Crepa

# 禁用 debug 包
%global debug_package %{nil}
%global _enable_debug_package 0

# 禁用 LTO，避免 ld 在 .debug_* 段对 nlohmann/json 和内部静态符号报 undefined
%global _lto_cflags %{nil}

Name:           sfd-tool
Version:        3.7.1
Release:        1%{?dist}
Summary:        Spreadtrum Firmware Dumper Tool

License:        GPLv3+
URL:            https://github.com/C-Hidery/sfd_tool
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  cmake
BuildRequires:  ninja-build
BuildRequires:  gtk4-devel
BuildRequires:  libusb1-devel
BuildRequires:  libzip-devel
BuildRequires:  libxml2-devel
BuildRequires:  json-devel
BuildRequires:  gettext
BuildRequires:  ImageMagick
BuildRequires:  pkgconf-pkg-config
BuildRequires:  desktop-file-utils
BuildRequires:  gtk-update-icon-cache
Requires:       gtk4
Requires:       libusb1
Requires:       libzip

%description
GUI tool for dumping and programming Spreadtrum device firmware.

%prep
%autosetup

%build
# 使用 CMake + Ninja 构建，始终启用 GTK 与 libusb
cmake -S . -B build_cmake -G "Ninja" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=%{_prefix} \
  -DUSE_GTK=ON \
  -DUSE_LIBUSB=ON
cmake --build build_cmake

%install
# 使用 CMake 的安装规则安装到 RPM 构建根目录
DESTDIR="%{buildroot}" cmake --install build_cmake --prefix "%{_prefix}"

%post
%{_bindir}/gtk-update-icon-cache -q -t -f %{_datadir}/icons/hicolor || :

%postun
%{_bindir}/gtk-update-icon-cache -q -t -f %{_datadir}/icons/hicolor || :

%files
%license %{_datadir}/doc/%{name}/LICENSE.txt
%{_bindir}/sfd_tool
%{_datadir}/applications/*.desktop
%{_datadir}/icons/hicolor/*/apps/sfd-tool.png
%{_mandir}/man1/sfd-tool.1*
%{_datadir}/locale/*/LC_MESSAGES/sfd_tool.mo
%{_prefix}/lib/udev/rules.d/80-spd.rules
%doc %{_datadir}/doc/%{name}/*

%changelog
* Sat Dec 26 2026 RyanCrepa <Ryan110413@outlook.com> - 3.7.1-1-ltv
- 新增9种语言支持（暂定）

* Sat Dec 19 2026 RyanCrepa <Ryan110413@outlook.com> - 3.7.0-1-ltv
- 修复了一些已知问题

* Sun Dec 13 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.8-1-ltv
- 修复了libusb的rawdata传输(for PAC Flash)

* Sat Dec 12 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.7-1-ltv
- 新增从文件夹加载PAC的功能(GUI/CLI)

* Sun Dec 06 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.6-1-ltv
- 修复了一些已知问题

* Sat Nov 28 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.5-1-ltv
- 修复了一些已知问题

* Sun Nov 22 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.4-1-ltv
- 修复了一些已知问题

* Sat Nov 21 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.3-1-ltv
- 更新自动化任务功能

* Fri Nov 20 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.2-1-ltv
- 更严格的PAC刷写机制(RD-sytle)

* Fri Nov 20 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.1-1-ltv
- 完全修复了PAC刷写并通过测试

* Thu Nov 19 2026 RyanCrepa <Ryan110413@outlook.com> - 3.6.0-1-ltv
- 新增自动化任务功能(GUI)

* Sat Nov 07 2026 RyanCrepa <Ryan110413@outlook.com> - 3.5.3-1-ltv
- 同步上游Trustos修复逻辑

* Sun Nov 01 2026 RyanCrepa <Ryan110413@outlook.com> - 3.5.2-1-ltv
- 修复了一些已知问题

* Sun Nov 01 2026 RyanCrepa <Ryan110413@outlook.com> - 3.5.1-1-ltv
- 修复了file_io的流式操作

* Sun Nov 01 2026 RyanCrepa <Ryan110413@outlook.com> - 3.5.0-1-ltv
- 修复了一些已知问题

* Sat Oct 31 2026 RyanCrepa <Ryan110413@outlook.com> - 3.4.3-1-ltv
- 修复了RDA的PAC刷写

* Sat Oct 31 2026 RyanCrepa <Ryan110413@outlook.com> - 3.4.2-1-ltv
- 修复了一些已知问题

* Sun Oct 25 2026 RyanCrepa <Ryan110413@outlook.com> - 3.4.1-1-ltv
- 修复了一些已知问题

* Sat Oct 24 2026 RyanCrepa <Ryan110413@outlook.com> - 3.4.0-1-ltv
- 新增PAC分区表效验逻辑，PAC分区表不匹配则拒绝刷写

* Sat Oct 17 2026 RyanCrepa <Ryan110413@outlook.com> - 3.3.1-1-ltv
- 修复了一些已知问题

* Sun Oct 11 2026 RyanCrepa <Ryan110413@outlook.com> - 3.3.0-1-ltv
- 新增 e_* EXTENDED 命令行命令（e_readmem/e_bl/e_rpmb_*/e_efuse_read/e_pwn/e_checkpwn，需专用 loader）

* Sat Oct 10 2026 RyanCrepa <Ryan110413@outlook.com> - 3.2.3-1-ltv
- 修复了一些已知问题

* Sat Oct 10 2026 RyanCrepa <Ryan110413@outlook.com> - 3.2.2-1-ltv
- 修复了一些已知问题

* Tue Oct 06 2026 RyanCrepa <Ryan110413@outlook.com> - 3.2.1-1-ltv
- 修复了PAC刷写逻辑，去除PAC烧录时的A/B槽无效选择

* Mon Oct 05 2026 RyanCrepa <Ryan110413@outlook.com> - 3.2.0-1-ltv
- 新增磁盘GUID和分区UUID读取

* Sat Oct 03 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.9-1-ltv
- 修复了一些已知问题

* Sat Oct 03 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.8-1-ltv
- 修复了分区表修改功能

* Fri Oct 02 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.7-1-ltv
- 修复了一些已知问题

* Wed Sep 30 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.6-1-ltv
- 修复NV合并问题 (aa8c1b0b2)

* Thu Sep 24 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.5-1-ltv
- 修复了一些已知问题

* Thu Sep 24 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.4-1-ltv
- 修复了一些已知问题

* Fri Sep 18 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.3-1-ltv
- 使用libxml2解析xml

* Fri Sep 18 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.2-1-ltv
- 修复了一些已知问题

* Sat Sep 12 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.1-1-ltv
- 修复了一些已知问题

* Sat Sep 12 2026 RyanCrepa <Ryan110413@outlook.com> - 3.1.0-1-ltv
- 修复PAC刷写逻辑

* Sun Sep 06 2026 RyanCrepa <Ryan110413@outlook.com> - 3.0.0-1-ltv
- 重构PAC刷写逻辑

* Sat Sep 05 2026 RyanCrepa <Ryan110413@outlook.com> - 2.9.3-1-ltv
- 修复了一些已知问题

* Sun Aug 30 2026 RyanCrepa <Ryan110413@outlook.com> - 2.9.2-1-ltv
- 修复了一些已知问题

* Sat Aug 29 2026 RyanCrepa <Ryan110413@outlook.com> - 2.9.1-1-ltv
- 修复了一些已知问题

* Sat Aug 29 2026 RyanCrepa <Ryan110413@outlook.com> - 2.9.0-1-ltv
- 支持RDA分区表的PAC固件(CLI only)

* Fri Aug 28 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.5-1-ltv
- 修复了PAC刷写逻辑

* Wed Aug 26 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.4-1-ltv
- 完全支持中文输入(UTF-8)

* Tue Aug 25 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.3-1-ltv
- 修复了一些已知问题

* Thu Aug 20 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.2-1-ltv
- 修复了一些已知问题

* Thu Aug 20 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.1-1-ltv
- 修复了一些已知问题

* Thu Aug 20 2026 RyanCrepa <Ryan110413@outlook.com> - 2.8.0-1-ltv
- 修复了PAC刷写逻辑

* Tue Aug 18 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.7-1-ltv
- 修复了一些已知问题

* Tue Aug 18 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.6-1-ltv
- 修复了VAB检测逻辑（CLI）

* Tue Aug 18 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.5-1-ltv
- 修复一个严重的PAC刷写问题

* Tue Aug 18 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.4-1-ltv
- 修复了一些已知问题

* Mon Aug 17 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.3-1-ltv
- 修复了一些已知问题

* Mon Aug 17 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.2-1-ltv
- 修复了强制刷写稳定性检测(g_w_force)

* Mon Aug 17 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.1-1-ltv
- 更好的日志系统

* Sat Aug 15 2026 RyanCrepa <Ryan110413@outlook.com> - 2.7.0-1-ltv
- 将所有文件处理改为内存处理

* Sat Aug 15 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.19-1-ltv
- 修复了libusb热插拔问题，增强VAB检测

* Thu Aug 13 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.18-1-ltv
- 移除PAC执行FDL功能，用户需要自行执行FDL（可先解包）

* Wed Aug 12 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.17-1-ltv
- 修复了w_force检测逻辑

* Wed Aug 12 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.16-1-ltv
- 修复了一些已知问题

* Wed Aug 12 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.15-1-ltv
- 为自动执行FDL提供EXEC_ADDR支持

* Tue Aug 11 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.14-1-ltv
- 修复了一个对话框崩溃问题

* Tue Aug 11 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.13-1-ltv
- 修复了一些已知问题

* Mon Aug 10 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.12-1-ltv
- 修复了部分系统无法正常显示中文的问题

* Sat Aug 08 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.11-1-ltv
- 修复了分区表修改功能

* Sat Aug 08 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.10-1-ltv
- 修复了Windows端的libusb问题

* Fri Aug 07 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.9-1-ltv
- 新增w_force检测机制

* Wed Aug 05 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.8-1-ltv
- 修复了一些已知问题

* Mon Aug 03 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.7-1-ltv
- 修复了一个GUI崩溃问题

* Mon Aug 03 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.6-1-ltv
- 修复了Channel波特率设置问题

* Sun Aug 02 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.5-1-ltv
- 修复了一些已知问题

* Sun Aug 02 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.4-1-ltv
- Remove unstable blk_size detection

* Sun Aug 02 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.3-1-ltv
- 修复了分区表显示问题和块大小设置问题

* Sun Aug 02 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.2-1-ltv
- 修复Channel同步读写功能

* Sat Aug 01 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.1-1-ltv
- 修复Serial可能丢包的问题

* Sat Aug 01 2026 RyanCrepa <Ryan110413@outlook.com> - 2.6.0-1-ltv
- 使用新的SPRD端口驱动而非Channel9，提升用户体验

* Sun Jul 26 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.10-1-ltv
- 修复文件夹恢复分区功能（GUI）

* Sun Jul 26 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.9-1-ltv
- 修复了PAC读取问题

* Sun Jul 26 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.8-1-ltv
- 修复了强制刷写失效的问题

* Sat Jul 25 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.7-1-ltv
- 移除窗口大小设置的不稳定方案，合入上游chsize变更(a7a8b584c)

* Fri Jul 24 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.6-1-ltv
- 修复了一些已知问题

* Thu Jul 23 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.5-1-ltv
- 修复CLI的命令参数

* Thu Jul 23 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.4-1-ltv
- 修复可能的窗口卡死问题

* Wed Jul 22 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.3-1-ltv
- 修复GUI窗口大小自适应的问题

* Mon Jul 20 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.2-1-ltv
- 忽略大小写的GUI备份效验和批量刷写（恢复）

* Mon Jul 20 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.1-1-ltv
- 修复Windows平台文件大小读取错误的问题

* Sun Jul 19 2026 RyanCrepa <Ryan110413@outlook.com> - 2.5.0-1-ltv
- 将GUI升级到GTK4

* Fri Jul 17 2026 RyanCrepa <Ryan110413@outlook.com> - 2.4.2-1-ltv
- 修复了FDL在exec_addr时的执行问题

* Thu Jul 16 2026 RyanCrepa <Ryan110413@outlook.com> - 2.4.1-1-ltv
- 修复了一些已知问题

* Wed Jul 15 2026 RyanCrepa <Ryan110413@outlook.com> - 2.4.0-1-ltv
- 修复了FDL执行问题

* Tue Jul 14 2026 RyanCrepa <Ryan110413@outlook.com> - 2.3.1-1-ltv
- 修复国际化问题

* Tue Jul 14 2026 RyanCrepa <Ryan110413@outlook.com> - 2.3.0-1-ltv
- 修复了一些已知问题

* Mon Jul 13 2026 RyanCrepa <Ryan110413@outlook.com> - 2.2.4-1-ltv
- 修复了FDL可能执行失败的问题

* Mon Jul 13 2026 RyanCrepa <Ryan110413@outlook.com> - 2.2.3-1-ltv
- 修复了自动执行FDL的问题

* Fri Jul 10 2026 RyanCrepa <Ryan110413@outlook.com> - 2.2.2-1-ltv
- 修复AVB修补问题

* Fri Jul 10 2026 RyanCrepa <Ryan110413@outlook.com> - 2.2.1-1-ltv
- 修复一个CLI命令

* Thu Jul 09 2026 RyanCrepa <Ryan110413@outlook.com> - 2.2.0-1-ltv
- 修复了Trustos修补问题，CLI新增两个工具命令

* Sun Jul 05 2026 RyanCrepa <Ryan110413@outlook.com> - 2.1.0-1-ltv
- 新的CLI命令：loadexec

* Sun Jul 05 2026 RyanCrepa <Ryan110413@outlook.com> - 2.0.2-1-ltv
- 修复了PAC刷写downloadnv问题

* Sat Jul 04 2026 RyanCrepa <Ryan110413@outlook.com> - 2.0.1-1-ltv
- 修复了一些已知问题

* Sat Jul 04 2026 RyanCrepa <Ryan110413@outlook.com> - 2.0.0-1-ltv
- Enhanced partition list read

* Wed Jul 01 2026 RyanCrepa <Ryan110413@outlook.com> - 1.9.0-1-ltv
- 修复了一些已知问题

* Tue Jun 30 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.8-1-ltv
- 修复了一些已知问题

* Mon Jun 29 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.7-1-ltv
- 修复了libusb和spdio的资源管理问题

* Sat Jun 27 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.6-1-ltv
- 修复了一些已知问题

* Sat Jun 27 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.5-1-ltv
- 优化设备模式检测，新CLI命令

* Fri Jun 26 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.4-1-ltv
- 修复了downloadnv的刷写问题

* Fri Jun 26 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.3-1-ltv
- 修复了一些CLI问题

* Tue Jun 23 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.2-1-ltv
- 修复了一些已知bug, 优化用户体验

* Sat Jun 20 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.1-1-ltv
- 修复了GUI无法强制刷写的问题

* Fri Jun 19 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.9.0-1-ltv
- 修复了一些CLI的文本

* Sun Jun 14 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.8.5-1-ltv
- 修复了一些已知bug

* Sun May 31 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.8.0-1-ltv
- 修复了一些已知问题

* Sat May 23 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.7.5-1-ltv
- 修复了一些已知bug

* Sat May 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.7.0-1-ltv
- 修复了一些内存泄漏问题

* Sat May 09 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.6.0-1-ltv
- PAC刷写可自定义FDL; 恢复FDL自动执行

* Sun May 03 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.5.5-1-ltv
- PAC nvmerge issue(f50300bc)

* Tue Apr 14 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.5.0-1-ltv
- 修复PAC刷写逻辑，lambda获取错误

* Thu Apr 09 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.4.5-1-ltv
- 更新PAC刷写机制

* Sat Apr 04 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.4.0-1-ltv
- 修复已知bug, 工具进入长期状态

* Fri Apr 03 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.5-1-ltv
- 完善Trustos修补功能

* Wed Apr 01 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.4-1-ltv
- 完善：文件夹分区恢复并新增备份完整性检查；优化：修改分区导致线程阻塞

* Thu Mar 26 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.3-1-ltv
- 修复：super 分区备份状态栏显示问题；优化：分区操作页按钮布局；新增：分区操作页新增“抹除所有分区”功能

* Wed Mar 25 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.2-1-ltv
- 优化批量恢复刷机体验；修复连接时间误触

* Wed Mar 25 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.1-1-ltv
- 优化：统一分区读取与全盘备份的数据块配置与显示

* Wed Mar 25 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.3.0-1-ltv
- 重构：UI相关的目录结构

* Tue Mar 24 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.5-1-ltv
- -inf

* Tue Mar 24 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.4-1-ltv
- -inf

* Mon Mar 23 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.3-1-ltv
- -inf

* Sat Mar 21 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.2-1-ltv
- -inf

* Sat Mar 21 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.1-1-ltv
- -inf

* Sat Mar 21 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.2.0-1-ltv
- -inf

* Fri Mar 20 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.1.0-1-ltv
- -inf

* Wed Mar 18 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.0.2-1-ltv
- -inf

* Tue Mar 17 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.0.1-1-ltv
- -inf

* Tue Mar 17 2026 RyanCrepa <Ryan110413@outlook.com> - 1.8.0.0-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.16-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.15-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.14-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.13-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.12-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.11-1-ltv
- -inf

* Mon Mar 16 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.10-1-ltv
- -inf

* Sun Mar 15 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.9-1-ltv
- -inf

* Sun Mar 15 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.8-1-ltv
- -inf

* Sun Mar 15 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.7-1-ltv
- -inf

* Sun Mar 15 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.6-1-ltv
- -inf

* Sun Mar 15 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.5-1-ltv
- -inf

* Fri Feb 20 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.7.4-1-ltv
- Bump upstream to 1.7.7.4 LTV
- UI refactor and logic optimizations
- Fix CI build issues for x86 (GitHub Actions)
- Fix missing .mo file when packaging
- Fix build.yml parsing error
- Add version update helper scripts and docs/VERSION_LOG.md integration

* Fri Feb 20 2026 RyanCrepa <Ryan110413@outlook.com> - 1.7.6.0-1-ltv
- Initial RPM package (migrated to CMake-based build)
