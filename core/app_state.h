/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 */
#pragma once
#include <cstdint>
#include <string>
#include "file_io.h"
#include "Unpac.h"
#include "PacXMLParser.hpp"

struct spdio_t; // 前向声明，避免头文件循环依赖

// 设备连接与协议阶段等“业务状态”
struct DeviceState {
    int m_bOpened = 0;      // 当前设备连接状态（0 未连接，1 已连接，-1 已拔出等待退出等）
    int device_stage = -1;  // 设备当前阶段（参考 core/spd_protocol.h::Stages）
    int device_mode = -1;   // 设备当前模式（SPRD3 / SPRD4 等）
};

// 引导 / 分区 / 刷机相关的业务状态
struct FlashState {
    int gpt_failed = 1;     // GPT 读取是否失败：1 初始/未读，0 成功，其它为错误
    bool is_pgpt = true;
    // 当前内存中的分区表是否来自 XML（scan_partition / GUI 选择 XML）。
    // 为 true 时分区 GUID 不再对应设备实际表项，GUI/CLI 只显示磁盘 GUID。
    bool ptable_from_xml = false;
    int isCMethod = 0;      // 兼容模式标志（PartList 等）
    int selected_ab = -1;   // 当前使用的 slot（0=无，1=a，2=b）
    int g_w_force = 0;     // 是否自动启用强制写入（针对部分特殊分区）
    int rpmb_pagecnt = -1; // EXTENDED e_rpmb_* 使用的 RPMB 页数（<0 表示未查询/不支持）
    bool w_force_repart = false; // w_force 自我修复：内存表已改名，待回写设备分区表
    bool isPacFlashing = false; // 是否正在进行 PAC 刷机（影响分区选择和写入策略）
    bool isPacMergingNV = false;
    bool isPacWritePhaseCheck = false; // PAC 页勾选：生成并写入 PhaseCheck（miscdata）
    bool isPacWriteApr = false;        // PAC 页勾选：写 APR 信息（PAC 构建时间）
    bool isPacWriteIse = false;        // PAC 页勾选：按 ini 生成 ISE/ISE_DATA
    bool isPacWriteProdnv = false;     // PAC 页勾选：写 ProdNV（会覆盖 IMEI/SN 等产测数据）
    std::string phasecheckIniPath;     // 用户显式选择的 PhaseCheck.ini（为空=未指定）
    std::string pacFilePath;           // 当前 PAC 文件路径（APR 时间戳等使用）
    std::string pac_folder;  // PAC 刷机时解压的临时文件夹路径，或已解包 PAC 目录
    std::string pac_xmlPath; // PAC 刷机时解析出的 XML 路径，供后续分区信息查询使用
    std::vector<std::string> selected_pacptable; // PAC 刷机时用户选择的分区表（仅包含分区名）
    bool isToolMode = false; // 是否处于 Tool 模式（影响日志输出、错误处理、用户交互等）
    bool isPacRdaTable = false; // PAC是否使用 RDA 分区表（影响分区选择和写入策略）
    // 当前 PAC 是否直接来自已解包目录（没有原始 PAC 文件表/头部）。
    // 此模式下依赖 PAC 文件本身的功能（如 APR 时间戳、完整性自检）会告警后跳过。
    bool isPacFromFolder = false;
};

// 与具体传输实现相关的状态（平台/IO 细节），暂时仍放在这里，后续可进一步下沉到传输层
struct TransportState {
    int bListenLibusb = -1; // 是否正在监听 libusb 事件 / 设备热插拔
    spdio_t* io = nullptr;  // 设备 I/O 句柄（底层传输对象）
};

// 错误/返回值相关的临时状态（待后续用统一 Result/ErrorCode 替代）
struct ErrorState {
    int last_ret = 0;       // 最近一次核心操作返回值
};

struct PacNVMem
{
    // NV 合并改为“写前按需读回分区”（见 pac_merge_nv_from_device），
    // 不再长期持有旧 NV 的临时文件。
    std::vector<std::string> missing_parts;
    std::vector<std::string> extra_parts;
    bool isHasMissingParts() const { return !missing_parts.empty(); }
    bool isHasExtraParts() const { return !extra_parts.empty(); }
};

// 集中管理应用运行时状态，替代分散的 extern 全局变量
// 注意：AppState 仅承载“业务相关状态”及少量过渡期传输/错误状态，
// 不包含任何 UI 控件、窗口句柄或直接的平台 API 资源。
struct AppState {
    DeviceState    device;    // 设备连接 & 协议阶段
    FlashState     flash;     // 分区/GPT/A/B slot 等刷机相关状态
    TransportState transport; // 传输相关（libusb 监听标志、IO 句柄），后续可进一步收缩
    ErrorState     error;     // 临时错误状态，占位以便后续 T2-02 引入统一错误模型
    PacNVMem        pac;
    PacFile        pacFile;
    PacXMLParser    pacXml;
};

extern AppState g_app_state;
