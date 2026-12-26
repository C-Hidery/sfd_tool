# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ryan Crepa

cmake_minimum_required(VERSION 3.16)

project(sfd_tool LANGUAGES CXX)

# ================= 版本号（从 VERSION 文件生成） =================
file(STRINGS "${CMAKE_SOURCE_DIR}/VERSION.txt" SFD_TOOL_VERSION_STR LIMIT_COUNT 1)
string(STRIP "${SFD_TOOL_VERSION_STR}" SFD_TOOL_VERSION_STR)
message(STATUS "SFD Tool version: ${SFD_TOOL_VERSION_STR}")

configure_file(
    "${CMAKE_SOURCE_DIR}/version.h.in"
    "${CMAKE_BINARY_DIR}/generated/version.h"
    @ONLY
)

# ================= 通用编译配置 =================
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if ((UNIX AND NOT APPLE) OR (WIN32 AND MINGW))
    add_compile_definitions(_FILE_OFFSET_BITS=64)
endif()

# 对标 Makefile: -Wall -Wextra -pedantic -Wno-unused
if (MSVC)
    # Windows 下使用 MSVC，保持告警级别，但不强行添加 GCC/Clang 专用选项
else()
    add_compile_options(-Wall -Wextra -pedantic -Wno-unused)
endif()

# 对标 Makefile: LIBUSB / GTK 开关
option(USE_LIBUSB "Enable libusb backend" ON)
option(USE_GTK "Enable GTK4 UI" ON)

option(DEBUG_OP "Debug mode" OFF)

# Windows x86 (Win32) 不支持 libusb：强制关闭，统一走 Channel9 封装
if (WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4 AND USE_LIBUSB)
    message(STATUS "USE_LIBUSB=ON is not supported on Win32 (x86); forcing USE_LIBUSB=OFF")
    set(USE_LIBUSB OFF CACHE BOOL "Enable libusb backend" FORCE)
endif()

# Termux 支持：与 Makefile 的 termux 目标对应
option(TERMUX "Enable Termux specific build options" OFF)

# 编译类型对应 make debug/release
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if (DEBUG_OP)
    add_compile_definitions(_DEBUG=1)
    add_compile_options(-g)
endif()

# ================= 子目录模块 =================
add_subdirectory(core)
add_subdirectory(pages)

option(SFD_ENABLE_TESTS "Enable unit tests (ctest)" OFF)
if (SFD_ENABLE_TESTS)
    include(CTest)
    enable_testing()
    add_subdirectory(tests)
endif()

# ================= 公共 UI / CLI 静态库（主程序和测试共用） =================
add_library(sfd_ui STATIC
    common.cpp
    ui/GtkWidgetHelper.cpp
    ui/gtk_row_view.cpp
    ui/ui_common.cpp
    ui/layout/bottom_bar.cpp
)

# 注意：不在此处直接链接 core_lib/pages_lib，
# 由最终可执行文件和测试目标按需显式链接，
# 以避免在某些平台上出现静态库重复/顺序相关的警告。

target_include_directories(sfd_ui
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/core
        ${CMAKE_CURRENT_SOURCE_DIR}/pages
        ${CMAKE_BINARY_DIR}/generated
)

# ================= 主可执行程序 =================
add_executable(sfd_tool
    main.cpp
    main_console.cpp
)


# ================= Windows 资源文件 (.rc) 支持 =================
if (WIN32)
    # 添加资源文件
    set(RESOURCE_FILE "${CMAKE_CURRENT_SOURCE_DIR}/app.rc")
    
    if (EXISTS ${RESOURCE_FILE})
        # 方法1：使用 cmake 的 rc 编译（推荐）
        target_sources(sfd_tool PRIVATE ${RESOURCE_FILE})
        
        # 设置资源文件的编译选项
        set_source_files_properties(${RESOURCE_FILE} PROPERTIES
            LANGUAGE RC
        )
        
        message(STATUS "Including Windows resource file: ${RESOURCE_FILE}")
        
        # 定义版本宏供资源文件使用
        target_compile_definitions(sfd_tool PRIVATE
            SFD_TOOL_VERSION="${SFD_TOOL_VERSION_STR}"
            SFD_TOOL_VERSION_COMMA=${SFD_TOOL_VERSION_STR}
        )
    else()
        message(WARNING "Resource file not found: ${RESOURCE_FILE}")
    endif()
endif()

# 链接子模块和公共 UI 库
if(APPLE OR MSVC)
    set(SFD_TOOL_LIBS
        core_lib
        pages_lib
        sfd_ui
    )
else()
    # Linux，mingw-w64等使用静态库时，重复一遍以解决循环依赖链接顺序问题
    set(SFD_TOOL_LIBS
        core_lib
        pages_lib
        sfd_ui
        core_lib
        pages_lib
        sfd_ui
    )
endif()

target_link_libraries(sfd_tool
    PRIVATE
        ${SFD_TOOL_LIBS}
)

# Windows: 直接包含 BMPlatform 相关源文件
if (WIN32 AND NOT USE_LIBUSB)
        target_sources(sfd_tool PRIVATE
           BMPlatform.cpp
           serial/MySerialChannel.cpp
           Wrapper.cpp
        )
endif()

# 链接子模块和公共 UI 库
target_link_libraries(sfd_tool
    PRIVATE
        sfd_ui
)

# 公共目标列表，方便批量设置编译选项
set(SFD_COMMON_TARGETS sfd_tool core_lib pages_lib sfd_ui ${SFD_TEST_TARGETS})

# 头文件路径
target_include_directories(sfd_tool
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/core
        ${CMAKE_CURRENT_SOURCE_DIR}/pages
        ${CMAKE_BINARY_DIR}/generated
)

# ================= 平台宏 & 基础库 =================
if (APPLE)
    foreach(tgt IN LISTS SFD_COMMON_TARGETS)
        target_compile_definitions(${tgt} PRIVATE MACOS)
    endforeach()

    # 对标 Makefile 中的 CoreFoundation / IOKit
    target_link_libraries(sfd_tool PRIVATE
        "-framework CoreFoundation"
        "-framework IOKit"
    )
elseif (WIN32)
    foreach(tgt IN LISTS SFD_COMMON_TARGETS)
        target_compile_definitions(${tgt} PRIVATE WINDOWS)
    endforeach()

    # Windows 下不需要显式链接 libm，C 运行库已包含
elseif (UNIX)
    foreach(tgt IN LISTS SFD_COMMON_TARGETS)
        target_compile_definitions(${tgt} PRIVATE LINUX)
    endforeach()
endif()

# Termux 额外链接选项（与 Makefile 的 termux 目标对应）
if (TERMUX)
    target_compile_definitions(sfd_tool PRIVATE TERMUX)
    target_link_libraries(sfd_tool PRIVATE execinfo)
endif()

# 对标 LIBS = -lm -lpthread
find_package(Threads REQUIRED)
# m 库仅在类 Unix 平台需要；Windows 使用 MSVC 运行库
if (NOT WIN32)
    target_link_libraries(sfd_tool PRIVATE Threads::Threads m)
else()
    target_link_libraries(sfd_tool PRIVATE Threads::Threads)
endif()

if (WIN32)
    # Windows 平台：崩溃堆栈 (dbghelp) + 串口枚举 (setupapi) + UTF-8 argv (shell32)
    target_link_libraries(sfd_tool PRIVATE dbghelp setupapi shell32)

    # 同样为测试目标添加
    foreach(tgt IN LISTS SFD_TEST_TARGETS)
        target_link_libraries(${tgt} PRIVATE dbghelp setupapi shell32)
    endforeach()
endif()

# ================= 依赖：GTK4 / libusb =================
find_package(PkgConfig QUIET)

# ================= 依赖：libzip（ZIP 存档） =================
# Windows/MSYS2 的 libzip CMake 配置位于 UCRT64/MINGW32 前缀下，
# 显式加入 CMAKE_PREFIX_PATH，避免只设置 PATH 时 find_package 找不到。
if (WIN32)
    if (CMAKE_SIZEOF_VOID_P EQUAL 8)
        list(APPEND CMAKE_PREFIX_PATH "C:/msys64/ucrt64")
    else()
        list(APPEND CMAKE_PREFIX_PATH "C:/msys64/mingw32")
    endif()
endif()

# Debian/Ubuntu 的 libzip CMake config 会同时导入 zipcmp/zipmerge/ziptool
# 三个可执行目标，但 libzip-dev 并不提供这些工具。缺少工具时加载 config
# 会直接 FATAL_ERROR，因此先检查工具是否齐全，再决定是否使用 config 模式。
find_program(LIBZIP_ZIPCMP_EXECUTABLE zipcmp)
find_program(LIBZIP_ZIPMERGE_EXECUTABLE zipmerge)
find_program(LIBZIP_ZIPTOOL_EXECUTABLE ziptool)

if (LIBZIP_ZIPCMP_EXECUTABLE AND LIBZIP_ZIPMERGE_EXECUTABLE AND LIBZIP_ZIPTOOL_EXECUTABLE)
    find_package(libzip CONFIG QUIET)
endif()

if (TARGET libzip::zip)
    message(STATUS "Found libzip via CMake config: libzip::zip")
    # core 层提供 ZIP 服务，pages 通过 core/zipxx.hpp 使用同一依赖。
    target_link_libraries(core_lib PRIVATE libzip::zip)
    target_link_libraries(pages_lib PRIVATE libzip::zip)
else()
    message(STATUS "libzip CMake config not usable, falling back to pkg-config")
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBZIP REQUIRED libzip)

    foreach(tgt core_lib pages_lib)
        target_include_directories(${tgt} PRIVATE ${LIBZIP_INCLUDE_DIRS})
        target_link_directories(${tgt} PRIVATE ${LIBZIP_LIBRARY_DIRS})
        target_link_libraries(${tgt} PRIVATE ${LIBZIP_LIBRARIES})
    endforeach()
endif()

# ================= 依赖：libxml2 =================
if (PKG_CONFIG_FOUND)
    pkg_check_modules(LIBXML2 REQUIRED libxml-2.0)
else()
    find_package(LibXml2 REQUIRED)
    set(LIBXML2_INCLUDE_DIRS ${LIBXML2_INCLUDE_DIR})
    set(LIBXML2_LIBRARIES    ${LIBXML2_LIBRARIES})
    set(LIBXML2_LIBRARY_DIRS "")
endif()

message(STATUS "libxml2 include: ${LIBXML2_INCLUDE_DIRS}")
message(STATUS "libxml2 libs   : ${LIBXML2_LIBRARIES}")

# 关键：挂到所有公共目标上，跟 GTK4 / libusb 一样的处理方式
foreach(tgt IN LISTS SFD_COMMON_TARGETS)
    if (TARGET ${tgt})
        target_include_directories(${tgt} PRIVATE ${LIBXML2_INCLUDE_DIRS})
        target_link_libraries(${tgt} PRIVATE ${LIBXML2_LIBRARIES})
    endif()
endforeach()

if (APPLE)
    find_package(nlohmann_json CONFIG REQUIRED)
    target_link_libraries(sfd_ui PUBLIC nlohmann_json::nlohmann_json)
    target_link_libraries(core_lib PUBLIC nlohmann_json::nlohmann_json)
    target_link_libraries(pages_lib PUBLIC nlohmann_json::nlohmann_json)
endif()

# --- GTK4 ---
if (USE_GTK)
    if (WIN32)
        # Windows: headers/libraries are provided by MSYS2 GTK in the CI image.
        # Use ucrt64 for 64-bit builds and mingw32 for 32-bit (x86) builds.
        if (CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(_gtk_root "C:/msys64/ucrt64")
        else()
            set(_gtk_root "C:/msys64/mingw32")
        endif()

        foreach(tgt IN LISTS SFD_COMMON_TARGETS)
            target_compile_definitions(${tgt} PRIVATE USE_GTK=1)
            target_include_directories(${tgt} PRIVATE
                "${_gtk_root}/include"
                "${_gtk_root}/include/gtk-4.0"
                "${_gtk_root}/include/glib-2.0"
                "${_gtk_root}/lib/glib-2.0/include"
                "${_gtk_root}/include/pango-1.0"
                "${_gtk_root}/include/cairo"
                "${_gtk_root}/include/gdk-pixbuf-2.0"
                "${_gtk_root}/include/atk-1.0"
                "${_gtk_root}/include/harfbuzz"
                "${_gtk_root}/include/graphene-1.0"
                "${_gtk_root}/lib/graphene-1.0/include"
            )
        endforeach()

        # Link against GTK4/glib import libraries from MSYS2
        set(_gtk_win_libs
            "${_gtk_root}/lib/libgtk-4.dll.a"
            "${_gtk_root}/lib/libglib-2.0.dll.a"
            "${_gtk_root}/lib/libgobject-2.0.dll.a"
            "${_gtk_root}/lib/libgio-2.0.dll.a"
            "${_gtk_root}/lib/libharfbuzz.dll.a"
            "${_gtk_root}/lib/libpango-1.0.dll.a"
            "${_gtk_root}/lib/libpangocairo-1.0.dll.a"
            "${_gtk_root}/lib/libgraphene-1.0.dll.a"
            "${_gtk_root}/lib/libintl.dll.a"
        )

        target_link_libraries(sfd_tool PRIVATE ${_gtk_win_libs})
        foreach(tgt IN LISTS SFD_TEST_TARGETS)
            target_link_libraries(${tgt} PRIVATE ${_gtk_win_libs})
        endforeach()
    else()
        if (NOT PKG_CONFIG_FOUND)
            message(FATAL_ERROR "PkgConfig is required when USE_GTK=ON")
        endif()

        pkg_check_modules(GTK4 REQUIRED gtk4)

        # Fedora 等发行版在 RPM 构建环境中会默认启用 GNU ld 的 --as-needed/
        # --no-copy-dt-needed-entries，这在 GTK 这类有复杂依赖链的库上容易触发
        # “DSO missing from command line” 报错。这里为主可执行文件放宽该限制，
        # 确保所有被依赖的 DSO 都会被保留。
        # Termux 上也被证实为不支持
        if (UNIX AND NOT APPLE AND NOT TERMUX)
            target_link_options(sfd_tool PRIVATE "-Wl,--copy-dt-needed-entries")
        endif()

        foreach(tgt IN LISTS SFD_COMMON_TARGETS)
            target_compile_definitions(${tgt} PRIVATE USE_GTK=1)
            target_include_directories(${tgt} PRIVATE ${GTK4_INCLUDE_DIRS})
            target_link_directories(${tgt} PRIVATE ${GTK4_LIBRARY_DIRS})
        endforeach()

        # 在最终可执行文件和测试可执行文件上链接 GTK 库
        target_link_libraries(sfd_tool PRIVATE ${GTK4_LIBRARIES})
        foreach(tgt IN LISTS SFD_TEST_TARGETS)
            target_link_libraries(${tgt} PRIVATE ${GTK4_LIBRARIES})
        endforeach()

        # Work around GNU ld "DSO missing from command line" on some distros
        # by explicitly appending pango-1.0 at the end of the link line.
        # This ensures -lpango-1.0 appears after all static archives.
        find_library(PANGO_LIB NAMES pango-1.0)
        if (PANGO_LIB)
            target_link_libraries(sfd_tool PRIVATE ${PANGO_LIB})
            foreach(tgt IN LISTS SFD_TEST_TARGETS)
                target_link_libraries(${tgt} PRIVATE ${PANGO_LIB})
            endforeach()
        endif()
    endif()
else()
    foreach(tgt IN LISTS SFD_COMMON_TARGETS)
        target_compile_definitions(${tgt} PRIVATE USE_GTK=0)
    endforeach()
endif()
# --- libusb ---
if (USE_LIBUSB)
    if (WIN32 AND MINGW)
        # MinGW: 使用 MSYS2 的 libusb
        if (CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(_libusb_root "C:/msys64/ucrt64")
        else()
            set(_libusb_root "C:/msys64/mingw32")
        endif()

        foreach(tgt IN LISTS SFD_COMMON_TARGETS)
            target_compile_definitions(${tgt} PRIVATE USE_LIBUSB=1)
            target_include_directories(${tgt} PRIVATE "${_libusb_root}/include/libusb-1.0")
        endforeach()

        # 链接 MSYS2 的 libusb 导入库
        set(_libusb_win_lib "${_libusb_root}/lib/libusb-1.0.dll.a")
        target_link_libraries(sfd_tool PRIVATE ${_libusb_win_lib})
        foreach(tgt IN LISTS SFD_TEST_TARGETS)
            target_link_libraries(${tgt} PRIVATE ${_libusb_win_lib})
        endforeach()
    elseif (WIN32)
        # MSVC: 保持原样使用 third_party（如果需要）
        foreach(tgt IN LISTS SFD_COMMON_TARGETS)
            target_compile_definitions(${tgt} PRIVATE USE_LIBUSB=1)
            target_include_directories(${tgt} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party/Lib)
        endforeach()
        set(_libusb_win_lib "${CMAKE_CURRENT_SOURCE_DIR}/third_party/Lib/libusb-1.0.lib")
        target_link_libraries(sfd_tool PRIVATE ${_libusb_win_lib})
        foreach(tgt IN LISTS SFD_TEST_TARGETS)
            target_link_libraries(${tgt} PRIVATE ${_libusb_win_lib})
        endforeach()
    else()
        # Linux/macOS: 使用 pkg-config
        if (NOT PKG_CONFIG_FOUND)
            message(FATAL_ERROR "PkgConfig is required when USE_LIBUSB=ON")
        endif()

        pkg_check_modules(LIBUSB REQUIRED libusb-1.0)

        foreach(tgt IN LISTS SFD_COMMON_TARGETS)
            target_compile_definitions(${tgt} PRIVATE USE_LIBUSB=1)
            target_include_directories(${tgt} PRIVATE ${LIBUSB_INCLUDE_DIRS})
            target_link_directories(${tgt} PRIVATE ${LIBUSB_LIBRARY_DIRS})
        endforeach()

        target_link_libraries(core_lib PUBLIC ${LIBUSB_LIBRARIES})
    endif()
else()
    foreach(tgt IN LISTS SFD_COMMON_TARGETS)
        target_compile_definitions(${tgt} PRIVATE USE_LIBUSB=0)
    endforeach()
endif()

# ================= locales 生成 =================
# 每个 locale/<lang>/LC_MESSAGES/sfd_tool.po 都生成对应的 .mo
find_program(MSGFMT_EXECUTABLE msgfmt)
set(SFD_LOCALE_LANGS)
set(SFD_MO_FILES)
if (NOT MSGFMT_EXECUTABLE)
    message(WARNING "msgfmt not found; locale .mo files will not be built")
else()
    file(GLOB SFD_PO_RELATIVE
        RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/locale/*/LC_MESSAGES/sfd_tool.po)
    list(SORT SFD_PO_RELATIVE)
    foreach(SFD_PO_REL IN LISTS SFD_PO_RELATIVE)
        get_filename_component(SFD_LANG_DIR ${SFD_PO_REL} DIRECTORY)
        get_filename_component(SFD_LANG_CODE ${SFD_LANG_DIR} DIRECTORY)
        get_filename_component(SFD_LANG_CODE ${SFD_LANG_CODE} NAME)
        set(SFD_PO ${CMAKE_CURRENT_SOURCE_DIR}/${SFD_PO_REL})
        set(SFD_MO ${CMAKE_BINARY_DIR}/${SFD_LANG_DIR}/sfd_tool.mo)

        add_custom_command(
            OUTPUT ${SFD_MO}
            COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/${SFD_LANG_DIR}
            COMMAND ${MSGFMT_EXECUTABLE} ${SFD_PO} -o ${SFD_MO}
            DEPENDS ${SFD_PO}
            COMMENT "Generating ${SFD_LANG_CODE} sfd_tool.mo from .po"
            VERBATIM
        )
        list(APPEND SFD_MO_FILES ${SFD_MO})
        list(APPEND SFD_LOCALE_LANGS ${SFD_LANG_CODE})
    endforeach()

    add_custom_target(locales ALL
        DEPENDS ${SFD_MO_FILES}
    )
endif()

# ================= 安装规则 =================
include(GNUInstallDirs)

# 为运行时 About 页面提供已安装文档目录（用于查找 VERSION_LOG.md）
# 使用 CMAKE_INSTALL_FULL_DATADIR，确保包含安装前缀（例如 /usr/share）
add_compile_definitions(SFD_TOOL_DOC_DIR="${CMAKE_INSTALL_FULL_DATADIR}/doc/sfd-tool")

# 对标 Makefile 中的变量
# BINDIR -> CMAKE_INSTALL_BINDIR
# DATADIR -> CMAKE_INSTALL_DATADIR
# APPDIR -> share/applications
# ICONDIR -> share/icons/hicolor
# DOCDIR -> share/doc/sfd-tool
# LOCALEDIR -> share/locale

# 安装二进制
install(TARGETS sfd_tool
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# 安装文档
install(FILES
    LICENSE.txt
    README.md
    README_ZH.md
    docs/VERSION_LOG.md
    DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/sfd-tool
)

# 安装 desktop 文件（替换 Icon 名称与 Makefile 一致）
set(DESKTOP_IN  ${CMAKE_CURRENT_SOURCE_DIR}/packaging/sfd_tool.desktop)
set(DESKTOP_OUT ${CMAKE_CURRENT_BINARY_DIR}/sfd-tool.desktop)

if (EXISTS ${DESKTOP_IN})
    file(READ ${DESKTOP_IN} DESKTOP_CONTENT)
    string(REPLACE "Icon=sfd_tool" "Icon=sfd-tool" DESKTOP_CONTENT "${DESKTOP_CONTENT}")
    file(WRITE ${DESKTOP_OUT} "${DESKTOP_CONTENT}")

    install(FILES ${DESKTOP_OUT}
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
        PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ
    )
endif()

# 安装图标（需要 ImageMagick convert，行为与 Makefile 类似；Windows 上跳过）
if (NOT WIN32)
    find_program(CONVERT_EXECUTABLE convert)
    set(ICON_SRC ${CMAKE_CURRENT_SOURCE_DIR}/icon.png)

    if (EXISTS ${ICON_SRC} AND CONVERT_EXECUTABLE)
        set(ICON_SIZES 16 32 48 256)
        set(GENERATED_ICONS)

        foreach(size IN LISTS ICON_SIZES)
            set(OUT_ICON ${CMAKE_CURRENT_BINARY_DIR}/sfd-tool-${size}.png)
            add_custom_command(
                OUTPUT ${OUT_ICON}
                COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}
                COMMAND ${CONVERT_EXECUTABLE} ${ICON_SRC} -resize ${size}x${size} ${OUT_ICON}
                DEPENDS ${ICON_SRC}
                COMMENT "Generating icon ${size}x${size}"
                VERBATIM
            )
            list(APPEND GENERATED_ICONS ${OUT_ICON})

            install(FILES ${OUT_ICON}
                DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
                RENAME sfd-tool.png
            )
        endforeach()

        add_custom_target(icons ALL
            DEPENDS ${GENERATED_ICONS}
        )
    endif()
endif()

# 安装 locale .mo（如果已成功生成）
if (MSGFMT_EXECUTABLE)
    foreach(SFD_LANG_CODE IN LISTS SFD_LOCALE_LANGS)
        install(FILES ${CMAKE_BINARY_DIR}/locale/${SFD_LANG_CODE}/LC_MESSAGES/sfd_tool.mo
            DESTINATION ${CMAKE_INSTALL_LOCALEDIR}/${SFD_LANG_CODE}/LC_MESSAGES
        )
    endforeach()
endif()

# 可选：安装 man 手册页
if (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/man_sfd-tool.1)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/packaging/man_sfd-tool.1
        DESTINATION ${CMAKE_INSTALL_MANDIR}/man1
        RENAME sfd-tool.1
    )
endif()

# Linux: install udev rules so USB devices are accessible without root
if (UNIX AND NOT APPLE AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/80-spd.rules)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/80-spd.rules
        DESTINATION lib/udev/rules.d
    )
endif()

# 可选：gtk-update-icon-cache，保留与 Makefile 类似的行为
find_program(GTK_UPDATE_ICON_CACHE gtk-update-icon-cache)
if (GTK_UPDATE_ICON_CACHE)
    add_custom_target(update-icon-cache
        COMMAND ${GTK_UPDATE_ICON_CACHE} -q -t -f ${CMAKE_INSTALL_DATADIR}/icons/hicolor
        COMMENT "Updating GTK icon cache"
    )
endif()

# utf-8支持
if(MSVC)
    target_compile_options(sfd_tool PRIVATE /utf-8)
elseif(MINGW)
    target_compile_options(sfd_tool PRIVATE -finput-charset=UTF-8 -fexec-charset=UTF-8)
endif()