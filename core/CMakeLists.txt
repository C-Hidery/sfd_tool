# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Ryan Crepa

add_library(core_lib STATIC
    logging.cpp
    aes128.cpp
    file_io.cpp
    pac_extract.cpp
    pac_generate.cpp
    nv_preserve.cpp
    spd_calibration.cpp
    usb_transport.cpp
    spd_protocol.cpp
    device_attach_helpers.cpp
    flash_service.cpp
        automated_task.cpp
        automated_task.h
        config_service.cpp
        language_service.cpp
        Unpac.cpp
        pac_generate.h
        xmlutil.hpp
        PacXMLParser.hpp
        file_buf.h
        zipxx.hpp
)

target_include_directories(core_lib
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
)
