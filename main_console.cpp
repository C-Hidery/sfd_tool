/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 */
#ifndef MAIN_CONSOLE_IMPLEMENTATION
#define MAIN_CONSOLE_IMPLEMENTATION


#include <stdio.h>
#include "common.h"
#include "core/device_attach_helpers.h"
#include "version.h"
#include "GenTosNoAvb.h"
#include "core/flash_service.h"
#include "core/pac_generate.h"
#ifdef __linux__
#include <unistd.h>
#endif

extern AppState g_app_state;
char** str2;
int in_quote;
const char* Version = "[1.5.0.0@_250726]";

// 兼容旧代码的便捷访问器：直接操作 AppState::flash.isCMethod
static int& isCMethod = g_app_state.flash.isCMethod;
static int& selected_ab = g_app_state.flash.selected_ab;

bool& isToolMode = g_app_state.flash.isToolMode;
char* temp;
int pwnexec_ack = 0;

// 有些命令没有显式输出路径，依赖 `path`(savepath)。未设置时只提示一次，
// 避免用户以为文件写到了别处（安装版可能落到程序目录）。
static void warn_if_savepath_unset(const char* cmd)
{
    static bool warned = false;
    if (!save_path.empty() || warned) return;
    warned = true;
    DEG_LOG(W, "`%s` has no output path set; files will be written to the current directory.", cmd);
    DEG_LOG(W, "Set one first with: path <DIR>");
}

void print_help()
{
    fprintf(stderr, "Usage:\n"
            "\nOne-line mode example:\n"
            "\tsfd_tool --wait 300 fdl path/to/fdl 0x0000 fdl path/to/fdl 0x0000 exec read_part boot write_part boot boot.img reset\n"
            "\nInteractive mode example:\n"
            "\tsfd_tool --wait 300 fdl path/to/fdl 0x0000 fdl path/to/fdl 0x0000 exec\n"
            "\nOptions\n"
            "\t--wait [TIME(second)]\n"
            "\t\tSpecifies the time to wait for the device to connect.\n"
            "\t--stage [NUMBER]|-r|--reconnect\n"
            "\t\tTry to reconnect device in BROM/FDL1/FDL2 stage. Any number behaves the same way.\n"
            "\t\t(A device in BROM/FDL1 stage can be reconnected infinite times, but may only once in fdl2 stage)\n"
            "\t--verbose [LEVEL]\n"
            "\t\tSets the verbosity level of the output (supports 0, 1, or 2).\n"
            "\t--kick\n"
            "\t\tConnects the device using the route boot_diag -> cali_diag -> dl_diag.\n"
            "\t--kickto [MODE]\n"
            "\t\tConnects the device using a custom route boot_diag -> custom_diag. Supported modes are 0-127.\n"
            "\t\t(mode 0 is `kickto 2` on ums9621, mode 1 = cali_diag, mode 2 = dl_diag; not all devices support mode 2).\n"
            "\t-?|-h|--help\n"
            "\t\tShow help and usage information\n"
            "\t--sync\n"
            "\t\tSync flashing setting on Windows.\n"
            "\t--nor-bar\n"
            "\t\tShow original progress bar.\n"
            "\t--cptable\n"
            "\t\tRead the partition table in compatibility mode\n"
            "\t--no-gui\n"
            "\t\tRun sfd_tool without GUI\n"
            "\t--tool-mode\n"
            "\t\tThis option can make you use some tool commands that are not depend on device connection\n"
            "\t\tSuch as `pac`, `mergenv-xml-ex`, `mergenv-cfg-ex`\n"
    );
#ifdef __ANDROID__
    fprintf(stderr,
            "\t--usb-fd[CODE]\n"
            "\t\tConvert termux transfered usb port fd.(Android platform only!!!)\n"
    );

#endif // __ANDROID__
    fprintf(stderr,
            "\t--no-fdl\n"
            "\t\tSkip sending the FDL file and execute FDL2(Sprd4 mode only)\n"
    );
    fprintf(stderr,
            "\nRuntime Commands\n"
            "\t1.verbose [LEVEL]\n"
            "\t\tSets the verbosity level of the output (supports 0, 1, or 2).\n"
            "\t2.timeout [TIME(ms)]\n"
            "\t\tSets the command timeout in milliseconds.\n"
            "\t3.baudrate [RATE]\n\t\t(Windows SPRD driver only, and BROM/FDL2 stage only)\n"
            "\t\tSupported baudrates are 57600, 115200, 230400, 460800, 921600, 1000000, 2000000, 3250000, and 4000000.\n"
            "\t\t(While in u-boot/littlekernel source code, only 115200, 230400, 460800, and 921600 are listed.)\n"
            "\t4.exec_addr [BINARY FILE] [ADDR] \n\t\t(BROM stage only)\n"
            "\t\tSend a binary file to the specified memory address for advanced maintenance operations.\n"
            "\t5.loadexec [BINARY FILE(addr_in_name)]\n"
            "\t\tLoad Binary file to the address encoded in filename for exec_addr.\n"
            "\t\tNote: This low-level command is intended for developers and advanced users only.\n"
            "\t6.fdl [FILE PATH] [ADDR]\n"
            "\t\tSend a file (splloader, FDL1, FDL2, sml, trustos, teecfg) to the specified memory address.\n"
            "\t7.loadfdl [FILE_ADDR(addr_in_name)]\n"
            "\t\tLoad FDL file to the address encoded in filename.\n"
            "\t8.send|send_no_enddata\n"
            "\t\tSends a file to the device without executing it. The file path and address must be specified before using this command.\n"
            "\t\t(send_no_enddata will not send end_data command after file transfer.)\n"
            "\t9.exec <ADDR>\n"
            "\t\tExecutes a sent file. Typically used with sml or FDL2 (also known as uboot/lk).\n"
            "\t\t(When you execute FDL1, you need to provide FDL1 address)\n"
            "\t10.path [SAVE PATH]\n"
            "\t\tChanges the save directory for commands like r, read_part, read_spec, read_flash, and read_mem.\n"
            "\t11.nand_id [ID]\n"
            "\t\tSpecifies the 4th NAND ID, affecting `read_part` or `read_spec` size calculation, default value is 0x15.\n"
            "\t12.rawdata {0,1,2}\n\t\t(FDL2 stage only)\n"
            "\t\tRawdata protocol helps speed up `w` and `write_part(s)` commands, when rawdata > 0, `blk_size` will not effect write speed.\n"
            "\t\t(rawdata relays on u-boot/lk, so don't set it manually.\n"
            "\t13.blk_size [VALUE(byte)]\n\t\t(FDL2 stage only)\n"
            "\t\tSets the block size, with a maximum of 65535 bytes. This option helps speed up `r`, `w`,`read_part`,`read_spec` and `write_part` commands.\n"
            "\t14.r|read_part all|part_name|part_id\n"
            "\t\tWhen the partition table is available:\n"
            "\t\t\tr|read_part all: full backup (excludes blackbox, cache, userdata)\n"
            "\t\t\tr|read_part all_lite: full backup (excludes inactive slot partitions, blackbox, cache, and userdata)\n"
            "\t\t\tall/all_lite is not usable on NAND\n"
            "\t\tWhen the partition table is unavailable:\n"
            "\t\t\tr|read_part will auto-calculate part size (supports emmc/ufs and NAND).\n"
            "\t15.read_spec part_name|part_id offset size [FILE]\n"
            "\t\tReads a specific partition to a file at the given offset and size.\n"
            "\t\t(You must give offset and read_size.)"
            "\t\t(read ubi on nand) read_spec system 0 ubi40m system.bin\n"
            "\t16.read_parts [PARTITION TABLE XML]\n"
            "\t\tDump partitions from a list file (If the file name starts with \"ubi\", the size will be calculated using the NAND ID).\n"
            "\t17.w|write_part part_name|part_id [FILE PATH]\n"
            "\t\tWrites the specified file to a partition.\n"
            "\t18.write_parts|write_parts_a|write_parts_b save_location\n"
            "\t\tWrites all partitions dumped by read_parts.\n"
            "\t19.wof part_name offset FILE\n"
            "\t\tWrites the specified file to a partition at the given offset.\n"
            "\t20.wov part_name offset VALUE\n"
            "\t\tWrites the specified value (max is 0xFFFFFFFF) to a partition at the given offset.\n"
            "\t21.e|erase_part part_name|part_id\n"
            "\t\tErases the specified partition.\n"
            "\t22.erase_all\n"
            "\t\tErases all partitions. Use with caution!\n"
            "\t23.part_table [FILE PATH]\n"
            "\t\tRead the partition table on emmc/ufs and save partition xml, not all FDL2 supports this command.\n"
            "\t24.repartition [PARTITION TABLE XML]\n"
            "\t\tRepartitions based on partition list XML.\n"
            "\t25.p|print\n"
            "\t\tPrints partition table\n"
            "\t26.ps|part_size part_name\n"
            "\t\tDisplays the size of the specified partition.\n"
            "\t27.cp|check_part part_name\n"
            "\t\tChecks if the specified partition exists.\n"
            "\t28.verity {0,1}\n"
            "\t\tEnables or disables dm-verity on android 10(+).\n"
            "\t\tNote: This command may not work on all devices, and enabling verity may cause the device to fail to boot if the partition table or certain partitions are modified. Use with caution!\n"
            "\t29.set_active {a,b}\n"
            "\t\tSets the active slot on VAB devices.\n"
            "\t30.firstmode [MODE ID]\n"
            "\t\tSets the mode the device will enter after reboot.\n"
            "\t31.add_part [PARTITION NAME]\n"
            "\t\tAdd a partition to the partition table (FDL2 stage only).\n"
            "\t\t(Only compatibility-method mode)\n"
            "\t32.bl {0,1}\n"
            "\t\tSet the bootloader status (FDL2 stage only).\n"
            "\t33.show_cmd\n"
            "\t\tShow BSL commands\n"
            "\t34.find_cmd [TYPE]\n"
            "\t\tFind BSL command by hex number\n"
            "\t35.cptable\n"
            "\t\tRead the partition table in compatibility mode\n"
            "\t36.dis_avb_tos [BACKUP FILE]\n"
            "\t\tDisable AVB verification by patching trustos(FDL2 only)\n"
            "\t37.scan_partition [PARTITION TABLE XML]\n"
            "\t\tGet partition table through scanning a partition xml file\n"
            "\t38.pac FILE [EXTRACT PATH(Optional)]\n"
            "\t\tFlash PAC firmware to the device. If FILE is a PAC file, EXTRACT PATH is required;\n"
            "\t\tif FILE is an already-unpacked PAC directory, it is loaded directly (EXTRACT PATH is ignored).\n"
            "\t39.g_w_force {0,1}\n"
            "\t\tSet if w_force action allowed, default is 0.\n"
            "\t40.w_force [PARTITION NAME] [FILE]\n"
            "\t\tForce write a file to a partition, use with caution!\n"
            "\t41.mergenv-xml [XML] new_nv\n"
            "\t\tGeneric TLV merge with an XML config (works widely, but NOT RD-compatible and less stable; prefer mergenv-xml-rd).\n"
            "\t42.mergenv-cfg [CONFIG] new_nv\n"
            "\t\tGeneric TLV merge with a special config (NOT RD-compatible, less stable; prefer mergenv-cfg-rd).\n"
            "\t43.mergenv-xml-ex [XML] old_nv new_nv FILE\n"
            "\t\tGeneric TLV merge with XML config; old nv image needed (less stable; prefer mergenv-xml-ex-rd).\n"
            "\t44.mergenv-cfg-ex [CONFIG] old_nv new_nv FILE\n"
            "\t\tGeneric TLV merge with special config; old nv image needed (less stable; prefer mergenv-cfg-ex-rd).\n"
            "\t45.status\n"
            "\t\tShow device status.\n"
            "\t46.gen_tos [TRUSTOS IMAGE] [SAVE PATH]\n"
            "\t\tPatch trustos.\n"
            "\t47.bsp_patch [ORIG IMAGE SIGNED] [MODIFIED IMAGE] [SAVE PATH]\n"
            "\t\tPatch bsp signature.\n"
            "\t48.get_pgpt [FILE]\n"
            "\t\tSave pgpt.bin to a specified file name if support.\n"
            "\t49.get_sprdpart [FILE]\n"
            "\t\tSave sprdpart.bin to a specified file name if support.\n"
            "\nEXTENDED Commands (need special loaders)\n"
            "\t50.e_readmem addr length FILE\n"
            "\t\tReads memory at addr for length bytes and saves to FILE.\n"
            "\t51.e_bl [BACKUP MISCDATA PATH]\n"
            "\t\tSet bootloader status.\n"
            "\t52.e_rpmb_pagecount\n"
            "\t\tQueries RPMB page count.\n"
            "\t53.e_rpmb_counter\n"
            "\t\tQueries RPMB write counter.\n"
            "\t54.e_rpmb_read page_start page_count FILE\n"
            "\t\tReads RPMB pages starting at page_start and saves to FILE.\n"
            "\t55.e_rpmb_read_auto\n"
            "\t\tAutomatically reads all RPMB pages to file rpmb_dump.\n"
            "\t56.e_rpmb_write page_start FILE\n"
            "\t\tWrites FILE data to RPMB starting at page_start.\n"
            "\t57.e_efuse_read block_id\n"
            "\t\tReads eFuse block at given index, returns 4 bytes.\n"
            "\t58.e_pwn\n"
            "\t\tpwn trustos (bypass verification in modem).\n"
            "\t59.e_checkpwn\n"
            "\t\tChecks if device's trustos is pwned.\n"
            "Debug commands:\n"
            "\t60.skip_confirm {0,1}\n"
            "\t\tSkips all confirmation prompts(use with caution!)\n"
            "\t61.keep_charge\n"
            "\t\tKeep charge in FDL1/FDL2 stage.\n"
            "\t62.send_end_data {0,1}\n"
            "\t\tSends end data after file transfer.\n"
            "\t63.rawdata {0,1,2}\n"
            "\t\tEnable raw_data mode for file sending to get better speed.\n"
            "\t\t(Not all FDL2 support.)\n"
            "\t64.slot {0,1,2}\n"
            "\t\tSelect slot auto|a|b on VAB devices.\n"
            "\t65.chip_uid\n"
            "\t\tReads the chip UID (FDL2 stage only).\n"
            "\t66.transcode {0,1}\n"
            "\t\tEnable or disable transcode mode (FDL2 stage only).\n"
            "\t67.sendloop [ADDR]\n"
            "\t\tSend [0, 0, 0, 0] packet to a specified address, then send addresses in a loop of [0, 0, 0, 0] packet to sequentially decrease by 8\n"
            "\t68.write_word\n"
            "\t\tWrite a HEX number word to a specified address.\n"
            "\t69.read_nand\n"
            "\t\tDetermine whether the current device is a NAND model; not all devices are supported.(through 0x0D)\n"
            "\t70.sendcmd [TYPE] <FILE>\n"
            "\t\tSend a specified command (with a file)\n"
            "\t71.pactime\n"
            "\t\tRead the last time the PAC firmware was flashed.\n"
            "\t72.read_flash [ADDR] [OFFSET] [SIZE] [FILE]\n"
            "\t\tRead flash content to a file; SIZE 0 means auto-detect until a short read.\n"
            "\t\t`read_flash_dhtb` for reading DHTB Signature for ums9117\n"
            "\t73.mergenv-xml-rd [XML] new_nv\n"
            "\t\tRD-compatible merge (per-item preserve, calibration-aware). Stable, but only handles RD NV types and aborts on mismatch.\n"
            "\t74.mergenv-cfg-rd [CONFIG] new_nv\n"
            "\t\tRD-compatible merge with a special config. Stable but less generic (aborts on mismatch).\n"
            "\t75.mergenv-xml-ex-rd [XML] old_nv new_nv FILE\n"
            "\t\tRD-compatible merge with XML config; old nv image needed. Stable but less generic.\n"
            "\t76.mergenv-cfg-ex-rd [CONFIG] old_nv new_nv FILE\n"
            "\t\tRD-compatible merge with special config; old nv image needed. Stable but less generic.\n"
            "\t77.read_mem [ADDR] [SIZE] [FILE]\n"
            "\t\tRead memory content to a file\n"
            "\t78.erase_flash [ADDR] [SIZE]\n"
            "\t\tErase flash content\n"
            "\t79.part_guid\n"
            "\t\tDump the GPT disk GUID (and per-partition GUIDs when the table is read from the device), FDL2 stage only.\n"
            "\t80.pwnexec [9360|9632]\n"
            "\t\tLet FDL1 execute a custom FDL2. (ums9360/ums9632 only).\n"
            "\t\tUses the FDL1 image cached when it was sent to 0x65008000.\n"
            "\t81.pwnexecd [9360|9632] FILE\n"
            "\t\tSame as pwnexec, but resends FDL1 from FILE.\n"
            "Notice:\n"
            "\t1.The compatibility method to get part table sometimes can not get all partitions on your device\n"
            "\t2.Command `bl` : It is only supported on special FDL2 and requires trustos and sml partition files.\n"
            "\t3.Command `sendloop` : sfd_tool has a debugging command called sendloop [ADDR], \n          which sends four zeros to write to the specified address,\n          and then sends four more zeros to (initial address - 8), (initial -16), and so on until the device becomes unresponsive.\n          The following are u2s accessed via keypad (SPL not erased; if SPL is erased, the resulting addresses will change):\n\t\tsc98xx: sfd_tool sendloop 0x5000\n\t\tums312/512: sfd_tool sendloop 0x4000 -> device enters while loop at 0x3f68\n\t\tud710: sfd_tool sendloop 0x4000 -> device enters while loop at 0x3fa0\n\t\tums9230: sfd_tool sendloop 0x65016000\n\t\tums9230: sfd_tool sendloop 0x65013000\n          Since the FDL addresses of 9230 and 9620 are both 0x65000800,\n          a better approach is to increment in a loop from 0x65000800; \n          By the time you reach 0x65013000, you can tell which one it is.\n          The send loop was written as a loop decrementing.\n          (Getting message: 7E 01 00 00 00 08 00 00 00 ... 7E)"
    );
    fprintf(stderr,
            "\nExit Commands\n"
            "\t82.reboot-recovery\n\t\tFDL2 only\n"
            "\t83.reboot-fastboot\n\t\tFDL2 only\n"
            "\t84.reset\n\t\tFDL2 and new FDL1\n"
            "\t85.poweroff\n\t\tFDL2 and new FDL1\n"
            "\t86.exit\n\t\tExit the program (Tool mode only.)\n"
    );
}

void ThrowExit()
{
    if (init_stage == -1)
    {
        o_exception = "Can not init program functions";
    }
    else if (init_stage == 0)
    {
        o_exception = "Device connected with wrong mode";
    }
    else if (init_stage == 1)
    {
        o_exception = "Failed to handshake";
    }
    else if (init_stage == 2)
    {
        o_exception = "Failed to get device info";
    }
}

std::string readConsoleLineUtf8()
{
    std::string buffer;
    if (!std::getline(std::cin, buffer))
    {
        return "";
    }

    // 获取当前控制台的实际字符编码
    const char* charset = nullptr;
    g_get_console_charset(&charset);

    // 如果编码不是 UTF-8，则进行转换
    if (charset && strcmp(charset, "UTF-8") != 0)
    {
        GError* error = nullptr;
        gchar* utf8 = g_convert(buffer.c_str(), -1, "UTF-8", charset, nullptr, nullptr, &error);
        if (error)
        {
            // 转换失败时打印错误并返回原始字符串
            g_printerr("Code convert failed: %s\n", error->message);
            g_error_free(error);
            return buffer;
        }
        std::string result(utf8);
        g_free(utf8);
        if (io->verbose == 2)
        {
            DEG_LOG(I, "Converted input from %s to UTF-8: %s", charset, result.c_str());
        }
        return result;
    }

    // 已经是 UTF-8，直接返回
    return buffer;
}

typedef struct pac_part_select_t
{
    char name[36] = {0};
    bool Selected = true;
} pac_part_select_t;

extern bool showCanceled;

// Send EXEC_DATA from FDL1 and initialize the freshly started FDL2.
// Shared by the `exec` command and the `pwnexec` command.
static void exec_fdl1_to_fdl2(spdio_t* io)
{
    memset(&Da_Info, 0, sizeof(Da_Info));
    encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
    send_msg(io);
    // Feature phones respond immediately,
    // but it may take a second for a smartphone to respond.
    ret = recv_msg_timeout(io, 15000);
    if (!ret)
    {
        ThrowExit();
        ERR_EXIT("%s: timeout reached\n", o_exception);
    }
    ret = recv_type(io);
    if (pwnexec_ack && ret == BSL_ERROR_CHECKSUM)
    {
        pwnexec_ack = 0;
        ret = recv_msg_timeout(io, 15000);
        if (!ret) ERR_EXIT("timeout reached\n");
        ret = recv_type(io);
    }
    int da_ver = 1;

    // Is it always bullshit?
    if (ret == BSL_REP_INCOMPATIBLE_PARTITION)
        da_ver = get_Da_Info(io);
    else if (ret != BSL_REP_ACK)
    {
        ThrowExit();
        const char* name = get_bsl_enum_name(ret);
        ERR_EXIT("%s: unexpected response (%s : 0x%04x)\n", name, o_exception, ret);
    }
    DEG_LOG(OP, "Execute FDL2");
    //remove 0d detection for nand device
    //This is not supported on certain devices.
    /*
    encode_msg_nocpy(io, BSL_CMD_READ_FLASH_INFO, 0);
    send_msg(io);
    ret = recv_msg(io);
    if (ret) {
        ret = recv_type(io);
        if (ret != BSL_REP_READ_FLASH_INFO) DEG_LOG(E,"unexpected response (0x%04x)\n", ret);
        else Da_Info.dwStorageType = 0x101;
        // need more samples to cover BSL_REP_READ_MCP_TYPE packet to nand_id/nand_info
        // for nand_id 0x15, packet is 00 9b 00 0c 00 00 00 00 00 02 00 00 00 00 08 00
    }
    */
    if (Da_Info.bDisableHDLC)
    {
        encode_msg_nocpy(io, BSL_CMD_DISABLE_TRANSCODE, 0);
        if (!send_and_check(io))
        {
            io->flags &= ~FLAGS_TRANSCODE;
            DEG_LOG(OP, "Try to disable transcode 0x7D.");
            da_ver++;
        }
    }
    DEG_LOG(I, "da_ver: %d", da_ver);
    if (da_ver)
    {
        int o = io->verbose;
        io->verbose = -1;
        g_spl_size = check_partition(io, "splloader", 1);
        io->verbose = o;
        if (Da_Info.bSupportRawData)
        {
            blk_size = 0xf800;
            io->ptable = partition_list(io, &io->part_count);
            if (fdl2_executed)
            {
                Da_Info.bSupportRawData = 0;
                DEG_LOG(OP, "Raw data mode disabled for SPRD4.");
            }
            else
            {
                encode_msg_nocpy(io, BSL_CMD_ENABLE_RAW_DATA, 0);
                if (!send_and_check(io)) DEG_LOG(OP, "Raw data mode enabled.");
            }
        }


        else if (highspeed || Da_Info.dwStorageType == 0x103)
        {
            blk_size = 0xf800;
            io->ptable = partition_list(io, &io->part_count);
        }
        else if (Da_Info.dwStorageType == 0x102)
        {
            io->ptable = partition_list(io, &io->part_count);
        }
        else if (Da_Info.dwStorageType == 0x101) DEG_LOG(I, "Device storage is nand.");
        if (selected_ab < 0) select_ab(io);
        if (g_app_state.flash.selected_ab == 2) DEG_LOG(I, "Device is using slot b");
        else if (g_app_state.flash.selected_ab == 1) DEG_LOG(I, "Device is using slot a");
        else DEG_LOG(I, "Device is not using VAB");
        if (g_app_state.flash.gpt_failed != 1)
        {
            if (selected_ab != 1 && selected_ab != 2)
            {
                if (Da_Info.bSupportRawData)
                {
                    DEG_LOG(
                        I,
                        "Raw data mode is supported (level is %u) ,but DISABLED for stability, you can set it manually.",
                        (unsigned)Da_Info.bSupportRawData);
                    Da_Info.bSupportRawData = 0;
                }
            }
        }
        else if (isUseCptable)
        {
            io->Cptable = partition_list_d(io);
            if (io->Cptable) isCMethod = 1;
        }
        if (!isUseCptable && !io->part_count)
        {
            DEG_LOG(W, "No partition table found on current device");
            DEG_LOG(I, "You may get partition table through compatibility method.");
            DEG_LOG(I, "(Use command `cptable` to do it.)");
        }
        if (nand_id == DEFAULT_NAND_ID)
        {
            nand_info[0] = (uint8_t)pow(2, nand_id & 3); //page size
            nand_info[1] = 32 / (uint8_t)pow(2, (nand_id >> 2) & 3); //spare area size
            nand_info[2] = 64 * (uint8_t)pow(2, (nand_id >> 4) & 3); //block size
        }
        if (g_app_state.flash.w_force_repart) w_force_self_repair(io, isCMethod);
    }

    fdl2_executed = 1;
    g_app_state.device.device_stage = FDL2;
    if (exec_addr > 0)
    {
        DEG_LOG(OP, "w_force enabled (exec_addr > 0)");
        g_app_state.flash.g_w_force = 1;
    }
}

int main_console(int argc, char** argv)
{
    ThrowExit();
    int skip_confirm = 1, exec_addr_v2 = 0;
    int argcount = 0;
    //Set up environment
    std::string execfile;
    io = spdio_init(0);

#if USE_LIBUSB
#ifdef __ANDROID__
    int xfd = -1; // This store termux gived fd
    //libusb_device_handle *handle; // Use spdio_t.dev_handle
    //libusb_device* device; //use curPort
    struct libusb_device_descriptor desc;
    libusb_set_option(nullptr, LIBUSB_OPTION_NO_DEVICE_DISCOVERY);
#endif
    ret = libusb_init(nullptr);
    if (ret < 0)
        ERR_EXIT("libusb_init failed: %s\n", libusb_error_name(ret));
#else
    io->handle = createClass();
    call_Initialize(io->handle);
#endif
    printf("sfd_tool Long-time version %s Console mode\n", SFD_TOOL_VERSION);
    printf("Copyright 2026 Ryan Crepa\n");
#ifdef _DEBUG
    DBG_LOG("version:debug, core version:%s\n", Version);
#else
    DBG_LOG("version:stable, core version:%s\n", Version);
#endif
    int i = 1;
    while (argc > 1)
    {
        if (!strcmp(argv[1], "--wait"))
        {
            if (argc <= 2)
            {
                ThrowExit();
                ERR_EXIT("%s: bad option\n", o_exception);
            }
            conn_wait = atoi(argv[2]) * REOPEN_FREQ;
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(argv[1], "--verbose"))
        {
            if (argc <= 2)
            {
                ThrowExit();
                ERR_EXIT("%s: bad option\n", o_exception);
            }
            io->verbose = atoi(argv[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(argv[1], "--stage"))
        {
            if (argc <= 2)
            {
                ThrowExit();
                ERR_EXIT("%s: bad option\n", o_exception);
            }
            stage = 99;
            argc -= 2;
            argv += 2;
        }
        else if (strstr(argv[1], "-r"))
        {
            stage = 99;
            argc -= 1;
            argv += 1;
        }
        else if (strstr(argv[1], "help") || strstr(argv[1], "-h") || strstr(argv[1], "-?"))
        {
            print_help();
            return 0;
#ifdef __ANDROID__
		} else if (!strcmp(argv[1], "--usb-fd"))
            {
                // Termux spec
                if (argc <= 2)
                {
                    ThrowExit();
                    ERR_EXIT("%s: bad option\n", o_exception);
                }
                xfd = atoi(argv[argc - 1]);
                argc -= 2;
                argv += 1;
#endif
        }
        else if (!strcmp(argv[1], "--kick"))
        {
            isKickMode = 1;
            at = 1;
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(argv[1], "--kickto"))
        {
            isKickMode = 1;
            if (argc <= 2)
            {
                ThrowExit();
                ERR_EXIT("%s: bad option\n", o_exception);
            }
            bootmode = strtol(argv[2], nullptr, 0);
            at = 0;
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(argv[1], "--nor-bar"))
        {
            io->nor_bar = 1;
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(argv[1], "--no-fdl"))
        {
            no_fdl_mode = 1;
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(argv[1], "--cptable"))
        {
            isUseCptable = true;
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(argv[1], "--sync"))
        {
            async = 0;
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(argv[1], "--tool-mode"))
        {
            isToolMode = true;
            argc -= 1;
            argv += 1;
#if defined(_WIN32) && !USE_LIBUSB
		} else if (!strcmp(argv[1], "--chnl-log"))
            {
                call_SetLogVisible(io->handle, true);
                argc -= 1;
                argv += 1;
#endif
        }
        else break;
    }
    if (stage == 99)
    {
        bootmode = -1;
        at = 0;
    }
#if !defined(_WIN32) && !defined(__ANDROID__)
    if (geteuid() != 0 && !isToolMode)
    {
        DEG_LOG(W, "You are running this tool without root permission.");
        DEG_LOG(W, "It may cause device connecting issue without device rule.");
    }
#endif
    if (!isToolMode)
    {
#ifdef __ANDROID__
        g_app_state.transport.bListenLibusb = 0;
        DEG_LOG(OP, "Try to convert termux transfered usb port fd.");
        // handle
        if (xfd < 0)
            ERR_EXIT("Example: termux-usb -e './sfd_tool --no-gui --usb-fd' /dev/bus/usb/xxx/xxx\n"
                "Error: Please provide --usb-fd if run on android\n");

        if (libusb_wrap_sys_device(nullptr, (intptr_t)xfd, &io->dev_handle))
            ERR_EXIT("libusb_wrap_sys_device exit unconditionally!\n");

        curPort = libusb_get_device(io->dev_handle);
        if (libusb_get_device_descriptor(curPort, &desc))
            ERR_EXIT("libusb_get_device exit unconditionally!");

        DBG_LOG("Vendor ID: %04x\nProduct ID: %04x\n", desc.idVendor, desc.idProduct);
        if (desc.idVendor != 0x1782 || desc.idProduct != 0x4d00)
        {
            ERR_EXIT("It seems spec device not a spd device!\n");
        }
        call_Initialize_libusb(io);
#else
#if !USE_LIBUSB
        g_app_state.transport.bListenLibusb = 0;
        if (at || bootmode >= 0)
        {
            io->hThread = CreateThread(nullptr, 0, ThrdFunc, nullptr, 0, &io->iThread);
            if (io->hThread == nullptr) return -1;
            ChangeMode(io, conn_wait / REOPEN_FREQ * 1000, bootmode, at);
            conn_wait = 30 * REOPEN_FREQ;
            stage = -1;
        }
#else
        if (!libusb_has_capability(LIBUSB_CAP_HAS_HOTPLUG))
        {
            DBG_LOG("hotplug unsupported on this platform\n");
            g_app_state.transport.bListenLibusb = 0;
            bootmode = -1;
            at = 0;
        }
        if (at || bootmode >= 0)
        {
            startUsbEventHandle();
            ChangeMode(io, conn_wait / REOPEN_FREQ * 1000, bootmode, at);
            conn_wait = 30 * REOPEN_FREQ;
            stage = -1;
        }
        if (g_app_state.transport.bListenLibusb < 0) startUsbEventHandle();
#endif
#if _WIN32
        if (!g_app_state.transport.bListenLibusb)
        {
            if (io->hThread == nullptr) io->hThread = CreateThread(nullptr, 0, ThrdFunc, nullptr, 0, &io->iThread);
            if (io->hThread == nullptr) return -1;
        }
#if !USE_LIBUSB
        if (!m_bOpened && async)
        {
            if (FALSE == CreateRecvThread(io))
            {
                io->m_dwRecvThreadID = 0;
                DEG_LOG(E, "Create Receive Thread Fail.");
            }
        }
#endif
#endif
        init_stage = 0;
        if (!m_bOpened)
        {
            DBG_LOG("Waiting for connection of diag: dl_diag (%ds)\n", conn_wait / REOPEN_FREQ);

            ThrowExit();
            for (i = 0; ; i++)
            {
#if USE_LIBUSB
                if (g_app_state.transport.bListenLibusb)
                {
                    if (curPort)
                    {
                        if (libusb_open(curPort, &io->dev_handle) >= 0) call_Initialize_libusb(io);
                        else ERR_EXIT("Failed to connect\n");
                        break;
                    }
                }
                if (!(i % 4))
                {
                    if ((ports = FindPort(0x4d00)))
                    {
                        for (libusb_device** port = ports; *port != nullptr; port++)
                        {
                            if (libusb_open(*port, &io->dev_handle) >= 0)
                            {
                                call_Initialize_libusb(io);
                                curPort = *port;
                                break;
                            }
                        }
                        libusb_free_device_list(ports, 1);
                        ports = nullptr;
                        if (m_bOpened) break;
                    }
                }
                if (i >= conn_wait)
                    ERR_EXIT("libusb_open_device failed\n");
#else
                if (io->verbose)
                    DBG_LOG("Cost: %.1f, Found: %d\n", (float)i / REOPEN_FREQ, curPort);
                if (curPort)
                {
                    if (!call_ConnectChannel(io->handle, curPort, WM_RCV_CHANNEL_DATA, io->m_dwRecvThreadID))
                        ERR_EXIT(
                            "Connection failed\n");
                    break;
                }
                if (!(i % 4))
                {
                    if ((ports = FindPort("SPRD U2S Diag")))
                    {
                        for (DWORD* port = ports; *port != 0; port++)
                        {
                            if (call_ConnectChannel(io->handle, *port, WM_RCV_CHANNEL_DATA, io->m_dwRecvThreadID))
                            {
                                curPort = *port;
                                break;
                            }
                        }
                        delete[](ports);
                        ports = nullptr;
                        if (m_bOpened) break;
                    }
                }
                if (i >= conn_wait)
                {
                    ThrowExit();
                    ERR_EXIT("%s: Failed to find port.\n", o_exception);
                }
#endif
                usleep(1000000 / REOPEN_FREQ);
            }
        }
#endif
        io->flags |= FLAGS_TRANSCODE;
        if (stage != -1)
        {
            io->flags &= ~FLAGS_CRC16;
            encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
        }
        else encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
        //handshake
        for (int i = 0; ; ++i)
        {
            //check if device is connected correctly.
            if (io->recv_buf[2] == BSL_REP_VER)
            {
                ret = BSL_REP_VER;
                memcpy(io->raw_buf + 4, io->recv_buf + 5, 5);
                io->raw_buf[2] = 0;
                io->raw_buf[3] = 5;
                io->recv_buf[2] = 0;
            }
            else if (io->recv_buf[2] == BSL_REP_VERIFY_ERROR ||
                io->recv_buf[2] == BSL_REP_UNSUPPORTED_COMMAND)
            {
                if (!fdl1_loaded)
                {
                    ret = io->recv_buf[2];
                    io->recv_buf[2] = 0;
                }
                else
                    ERR_EXIT(
                        "Failed to connect to device: %s, please reboot your phone by pressing POWER and VOLUME_UP for 7-10 seconds.\n",
                        o_exception);
            }
            else
            {
                //device correct, handshake operation
                send_msg(io);
                recv_msg(io);
                ret = recv_type(io);
            }
            //device can only recv BSL_REP_ACK or BSL_REP_VER or BSL_REP_VERIFY_ERROR
            init_stage = 1;
            ThrowExit();
            if (ret == BSL_REP_ACK || ret == BSL_REP_VER || ret == BSL_REP_VERIFY_ERROR)
            {
                //check stage
                if (ret == BSL_REP_VER)
                {
                    if (fdl1_loaded == 1)
                    {
                        g_app_state.device.device_stage = FDL1;
                        DEG_LOG(OP, "FDL1 connected.");
                        if (!memcmp(io->raw_buf + 4, "SPRD4", 5) && no_fdl_mode) fdl2_executed = -1;
                        if (!memcmp(io->raw_buf + 4, "SPRD4", 5)) g_app_state.device.device_mode = SPRD4;
                        break;
                    }
                    else
                    {
                        g_app_state.device.device_stage = BROM;
                        DEG_LOG(OP, "Check baud BROM");
                        if (!memcmp(io->raw_buf + 4, "SPRD4", 5) && no_fdl_mode)
                        {
                            fdl1_loaded = -1;
                            fdl2_executed = -1;
                        }
                        if (!memcmp(io->raw_buf + 4, "SPRD4", 5)) g_app_state.device.device_mode = SPRD4;
                    }
                    DBG_LOG("Device mode version: ");
                    print_string(stdout, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
                    print_to_string(mode_str, sizeof(mode_str), io->raw_buf + 4, READ16_BE(io->raw_buf + 2), 0);

                    encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                    if (send_and_check(io)) ERR_EXIT("FDL connect failed\n");
                }
                else if (ret == BSL_REP_VERIFY_ERROR)
                {
                    encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                    if (fdl1_loaded != 1)
                    {
                        if (send_and_check(io)) ERR_EXIT("FDL connect failed\n");
                    }
                    else
                    {
                        i = -1;
                        continue;
                    }
                }
                if (fdl1_loaded == 1)
                {
                    DEG_LOG(OP, "FDL1 connected.");
                    g_app_state.device.device_stage = FDL1;
                    if (keep_charge)
                    {
                        encode_msg_nocpy(io, BSL_CMD_KEEP_CHARGE, 0);
                        if (!send_and_check(io)) DEG_LOG(OP, "Keep charge FDL1.");
                    }
                    break;
                }
                else
                {
                    DEG_LOG(OP, "BROM connected.");
                    g_app_state.device.device_stage = BROM;
                    break;
                }
            }
            //FDL2 response:UNSUPPORTED
            else if (ret == BSL_REP_UNSUPPORTED_COMMAND)
            {
                encode_msg_nocpy(io, BSL_CMD_DISABLE_TRANSCODE, 0);
                if (!send_and_check(io))
                {
                    io->flags &= ~FLAGS_TRANSCODE;
                    DEG_LOG(OP, "Try to disable transcode 0x7D.");
                    fdl2_executed = 1;
                    g_app_state.device.device_stage = FDL2;
                    int o = io->verbose;
                    io->verbose = -1;
                    g_spl_size = check_partition(io, "splloader", 1);
                    io->verbose = o;
                    if (isUseCptable)
                    {
                        io->Cptable = partition_list_d(io);
                        if (io->Cptable && !io->part_count) isCMethod = 1;
                    }
                    if (!isUseCptable && !io->part_count)
                    {
                        DEG_LOG(W, "No partition table found on current device");
                        DEG_LOG(I, "You may get partition table through compatibility method.");
                        DEG_LOG(I, "(Use command `cptable` to do it.)");
                    }
                    if (selected_ab < 0) select_ab(io);

                    if (g_app_state.flash.selected_ab == 2) DEG_LOG(I, "Device is using slot b\n");
                    else if (g_app_state.flash.selected_ab == 1) DEG_LOG(I, "Device is using slot a\n");
                    else
                    {
                        DEG_LOG(I, "Device is not using VAB");
                    }


                    if (Da_Info.dwStorageType == 0x101) DEG_LOG(I, "Device storage is nand.");
                    if (nand_id == DEFAULT_NAND_ID)
                    {
                        nand_info[0] = (uint8_t)pow(2, nand_id & 3); //page size
                        nand_info[1] = 32 / (uint8_t)pow(2, (nand_id >> 2) & 3); //spare area size
                        nand_info[2] = 64 * (uint8_t)pow(2, (nand_id >> 4) & 3); //block size
                    }
                    break;
                }
            }

            //fail
            else if (i == 4)
            {
                init_stage = 1;
                ThrowExit();
                if (stage != -1)
                {
                    ERR_EXIT(
                        "Failed to connect: %s, please reboot your phone by pressing POWER and VOLUME_UP for 7-10 seconds.\n",
                        o_exception);
                }
                else
                {
                    encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                    stage++;
                    i = -1;
                }
            }
        }
        size_t sub_len = strlen("SPRD3");
        size_t str_len = strlen(mode_str);
        int found = 0;
        if (str_len >= sub_len)
        {
            for (size_t i = 0; i <= str_len - sub_len; i++)
            {
                if (strncmp(mode_str + i, "SPRD3", sub_len) == 0)
                {
                    found = 1;
                    break;
                }
            }
        }
        DEG_LOG(I, "SPRD3 Current : %d", found);
        if (found && g_app_state.device.device_mode != SPRD4) g_app_state.device.device_mode = SPRD3;
        else if (g_app_state.device.device_mode != SPRD4) g_app_state.device.device_mode = Nothing;

        if (fdl1_loaded == -1) argc += 2;
        if (fdl2_executed == -1) argc += 1;
        init_stage = 2;
        ThrowExit();
        if (fdl2_executed > 0)
        {
            if (g_app_state.device.device_mode == SPRD3)
            {
                DEG_LOG(I, "Device status: FDL2/SPRD3");
            }
            else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: FDL2/SPRD4(AutoD)");
            else DEG_LOG(I, "Device status: FDL2/Unknown");
        }
        else if (fdl1_loaded > 0)
        {
            if (g_app_state.device.device_mode == SPRD3)
            {
                DEG_LOG(I, "Device status: FDL1/SPRD3");
            }
            else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: FDL1/SPRD4(AutoD)");
            else DEG_LOG(I, "Device status: FDL1/Unknown");
        }
        else if (g_app_state.device.device_stage == BROM)
        {
            if (g_app_state.device.device_mode == SPRD3)
            {
                DEG_LOG(I, "Device status: BROM/SPRD3");
            }
            else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: BROM/SPRD4(AutoD)");
            else DEG_LOG(I, "Device status: BROM/Unknown");
        }
        else
        {
            if (g_app_state.device.device_mode == SPRD3) DEG_LOG(I, "Device status: Unknown/SPRD3");
            else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: Unknown/SPRD4(AutoD)");
            else DEG_LOG(I, "Device status: Unknown/Unknown");
        }
        if (g_app_state.device.device_mode == SPRD4 && g_app_state.device.device_stage != FDL2 && !no_fdl_mode)
        {
            DEG_LOG(I, "SPRD4 mode detected, but No-FDL mode not enabled.");
            DEG_LOG(I, "You can get in FDL2 without FDL manually.");
            DEG_LOG(I, "By execute following commands:");
            DEG_LOG(I, "In BROM:");
            DEG_LOG(I, "    exec 0x0");
            DEG_LOG(I, "    exec");
            DEG_LOG(I, "In FDL1:");
            DEG_LOG(I, "    exec");
            DEG_LOG(I, "(You can enable No-FDL mode by setting parameter `--no-fdl`)");
        }
    }

    //get in interaction
    char** save_argv = nullptr;
    while (true)
    {
        signal(SIGINT, SIG_DFL);
        // str2 的存储：交互模式用 std::vector<std::string>，argv 模式用指针视图。
        // 都不再有定长/定数量上限，命令长度与参数个数不受限。
        std::vector<std::string> tokens;
        std::vector<char*> str2_ptrs;
        if (argc > 1)
        {
            // 多留两个槽位：下面可能写入合成的 str2[1]/str2[2]
            str2_ptrs.assign((size_t)argc + 2, nullptr);
            if (fdl1_loaded == -1)
            {
                save_argv = argv;
                str2_ptrs[1] = const_cast<char*>("loadfdl");
                str2_ptrs[2] = const_cast<char*>("0x0");
            }
            else if (fdl2_executed == -1)
            {
                if (!save_argv) save_argv = argv;
                str2_ptrs[1] = const_cast<char*>("exec");
            }
            else
            {
                if (save_argv)
                {
                    argv = save_argv;
                    save_argv = nullptr;
                }
                for (i = 1; i < argc; i++) str2_ptrs[i] = argv[i];
            }
            str2 = str2_ptrs.data();
            argcount = argc;
            in_quote = -1;
        }
        else
        {
            char ifs = '"';
            argcount = 0;
            in_quote = 0;
            if (!isToolMode)
            {
                if (fdl2_executed > 0)
                    DBG_LOG("[FDL2]: ");
                else if (fdl1_loaded > 0)
                    DBG_LOG("[FDL1]: ");
                else
                    DBG_LOG("[BROM]: ");
            }
            else
            {
                DBG_LOG("[TMODE]: ");
            }
            std::string inputLine = readConsoleLineUtf8();
            if (inputLine.empty())
            {
                continue;
            }

            // strtok 需要可写缓冲：按输入实际长度分配，不再有长度上限
            std::vector<char> line_buf(inputLine.begin(), inputLine.end());
            line_buf.push_back('\0');

            temp = strtok(line_buf.data(), " ");
            while (temp)
            {
                if (!in_quote) tokens.emplace_back();
                const size_t idx = tokens.size(); // 1-based，对应旧的 argcount
                if (temp[0] == '\'') ifs = '\'';
                if (temp[0] == ifs)
                {
                    in_quote = 1;
                    temp += 1;
                }
                else if (in_quote)
                {
                    tokens[idx - 1] += " ";
                }

                const size_t tlen = strlen(temp);
                if (tlen > 0 && temp[tlen - 1] == ifs)
                {
                    in_quote = 0;
                    temp[tlen - 1] = 0;
                }

                tokens[idx - 1] += temp;
                temp = strtok(nullptr, " ");
            }
            if (tokens.empty()) tokens.emplace_back(); // 空输入兜底（等价旧的 argcount==1）

            str2_ptrs.assign(tokens.size() + 1, nullptr);
            for (size_t k = 0; k < tokens.size(); ++k) str2_ptrs[k + 1] = tokens[k].data();
            str2 = str2_ptrs.data();
            argcount = (int)tokens.size() + 1; // 与旧的“末尾 argcount++”语义一致
        }
        //parse args and interacting command
        if (!strcmp(str2[1], "sendloop"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            uint32_t addr = 0;
            if (argcount <= 2)
            {
                DEG_LOG(W, "sendloop [ADDR]");
                argc = 1;
                continue;
            }

            uint8_t data[4] = {0};
            addr = strtoul(str2[2], nullptr, 0);
            while (true)
            {
                send_buf(io, addr, 0, 528, data, 4);
                DEG_LOG(OP, "SEND 4 bytes to 0x%x", addr);
                addr -= 8;
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "write_word"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            uint32_t addr, data;
            if (argc <= 3)
            {
                DEG_LOG(W, "write_word [ADDR] [VALUE](max is 0xFFFFFFFF)");
                argc = 1;
                continue;
            }

            addr = strtoul(str2[2], nullptr, 0);
            data = strtoul(str2[3], nullptr, 0);
            send_buf(io, addr, end_data, 528, (uint8_t*)&data, 4);
            argc -= 3;
            argv += 3;
        }
        else if (!memcmp(str2[1], "exec_addr", 9))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (0 == fdl1_loaded && argcount > 2)
            {
                exec_addr = strtoul(str2[3], nullptr, 0);
                execfile = std::string(str2[2]);
                EnhancedFile fi = my_oxfopen_enhanced(execfile.c_str(), "r");
                if (!fi)
                {
                    DEG_LOG(W, "%s does not exist", execfile.c_str());
                    exec_addr = 0;
                }
                fi.close();
            }
            DEG_LOG(I, "Current exec_addr is 0x%x", exec_addr);
            if (!strncmp(str2[1], "exec_addr2", 10)) exec_addr_v2 = 1;
            argc -= 3, argv += 3;
        }
        else if (!strncmp(str2[1], "loadexec", 8))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* fn;
            char* ch;
            EnhancedFile fi;
            if (argcount <= 2)
            {
                DEG_LOG(W, "loadexec FILE\n");
                argc = 1;
                continue;
            }
            if (0 == fdl1_loaded)
            {
                execfile = std::string(str2[2]);

                if ((ch = const_cast<char*>(strrchr(execfile.c_str(), '/')))) fn = ch + 1;
                else if ((ch = const_cast<char*>(strrchr(execfile.c_str(), '\\')))) fn = ch + 1;
                else fn = execfile.c_str();
                char straddr[9] = {0};
                ret = sscanf(fn, "custom_exec_no_verify_%[0-9a-fA-F]", straddr);
                exec_addr = strtoul(straddr, nullptr, 16);
                fi = oxfopen_enhanced(execfile.c_str(), "r");
                if (!fi)
                {
                    DEG_LOG(W, "%s does not exist\n", execfile.c_str());
                    exec_addr = 0;
                }
                fi.close();
            }
            DEG_LOG(I, "current exec_addr is 0x%x\n", exec_addr);
            if (!strcmp(str2[1], "loadexec2")) exec_addr_v2 = 1;
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "send") || !strcmp(str2[1], "send_no_enddata"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            const char* fn;
            uint32_t addr = 0;
            if (argcount <= 3)
            {
                DEG_LOG(W, "send/send_no_enddata FILE addr");
                argc = 1;
                continue;
            }

            fn = str2[2];
            EnhancedFile fi = my_oxfopen_enhanced(fn, "r");
            if (!fi)
            {
                DEG_LOG(E, "File does not exist.");
                argc -= 3;
                argv += 3;
                continue;
            }
            fi.close();
            addr = strtoul(str2[3], nullptr, 0);
            if (!strcmp(str2[1], "send_file")) send_file(io, fn, addr, end_data, 528, 0, 0);
            else send_file(io, fn, addr, 0, 528, 0, 0);
            argc -= 3;
            argv += 3;
        }
        else if (!strncmp(str2[1], "fdl", 3) || !strncmp(str2[1], "loadfdl", 7))
        {
#if _DEBUG
            DEG_LOG(DE, "fdl1_loaded = %d, fdl2_executed = %d", fdl1_loaded, fdl2_executed);
#endif
            int addr_in_name = !strncmp(str2[1], "loadfdl", 7);
            const char* fn;
            uint32_t addr = 0;
            int argchange;
            fn = str2[2];
            if (isToolMode)
            {
                if (addr_in_name) argchange = 2;
                else argchange = 3;
                if (argcount <= argchange)
                {
                    argc = 1;
                }
                else
                {
                    argc -= argchange;
                    argv += argchange;
                }
                continue;
            }
            if (addr_in_name)
            {
                argchange = 2;
                if (argcount <= argchange)
                {
                    DEG_LOG(W, "loadfdl FILE\n");
                    argc = 1;
                    continue;
                }
                char *pos = nullptr, *last_pos = nullptr;

                pos = (char*)strstr(fn, "0X");
                while (pos)
                {
                    last_pos = pos;
                    pos = strstr(pos + 2, "0X");
                }
                if (last_pos == nullptr)
                {
                    pos = (char*)strstr(fn, "0x");
                    while (pos)
                    {
                        last_pos = pos;
                        pos = strstr(pos + 2, "0x");
                    }
                }
                if (last_pos) addr = strtoul(last_pos, nullptr, 16);
                else
                {
                    DEG_LOG(E, "\"0x\" not found in name.\n");
                    argc -= argchange;
                    argv += argchange;
                    continue;
                }
            }
            else
            {
                argchange = 3;
                if (argcount <= argchange)
                {
                    DEG_LOG(W, "fdl FILE addr");
                    argc = 1;
                    continue;
                }
                //convert to ulong
                addr = strtoul(str2[3], nullptr, 0);
            }


            //???
            //e_addr = addr;
            //IS FDL2, NO NEED
            if (fdl2_executed > 0)
            {
                DEG_LOG(W, "FDL2 is already executed, skipped.");
                argc -= argchange;
                argv += argchange;
                continue;
            }
            //FDL2, NOT NEED TO SEND CVE FILE
            else if (fdl1_loaded > 0)
            {
                if (fdl2_executed != -1)
                {
                    EnhancedFile fi = my_oxfopen_enhanced(fn, "r");
                    if (!fi)
                    {
                        DEG_LOG(W, "File does not exist.");
                        argc -= argchange;
                        argv += argchange;
                        continue;
                    }
                    fi.close();
                    if (g_app_state.device.device_mode == SPRD3)
                        send_file(
                            io, fn, addr, end_data, blk_size ? blk_size : 528, 0, 0);
                    else send_file(io, fn, addr, 0, 528, 0, 0);
                }
            }
            //FDL1, MAY NEED TO SEND CVE FILE
            else
            {
                if (fdl1_loaded != -1)
                {
                    EnhancedFile fi = my_oxfopen_enhanced(fn, "r");
                    if (!fi)
                    {
                        DEG_LOG(W, "File does not exist.\n");
                        argc -= argchange;
                        argv += argchange;
                        continue;
                    }
                    fi.close();
                    // pwnexec needs the original FDL1 bytes later.
                    if (addr == 0x65008000)
                    {
                        size_t n = 0;
                        uint8_t* m = loadfile(fn, &n, 0);
                        if (m)
                        {
                            delete[](g_fdl1_img);
                            g_fdl1_img = m;
                            g_fdl1_img_size = n;
                            DEG_LOG(I, "Cached FDL1 image for pwnexec (%u bytes)", (unsigned)n);
                        }
                    }
                    if (exec_addr_v2)
                    {
                        size_t execsize = send_file(io, fn, addr, 0, 528, 0, 0);
                        int n, gapsize = exec_addr - addr - execsize;
                        for (i = 0; i < gapsize; i += n)
                        {
                            n = gapsize - i;
                            if (n > 528) n = 528;
                            encode_msg_nocpy(io, BSL_CMD_MIDST_DATA, n);
                            if (send_and_check(io)) ERR_EXIT("exec_addr v2 failed");;
                        }
                        fi = my_oxfopen_enhanced(execfile.c_str(), "rb");
                        if (fi)
                        {
                            fi.seek(0, SEEK_END);
                            n = fi.tell();
                            fi.seek(0, SEEK_SET);
                            execsize = fi.read(io->temp_buf, 1, n);
                        }
                        encode_msg_nocpy(io, BSL_CMD_MIDST_DATA, execsize);
                        if (send_and_check(io)) ERR_EXIT("exec_addr v2 failed");
                        // if (execfile) delete[](execfile);
                    }
                    else
                    {
                        send_file(io, fn, addr, end_data, 528, 0, 0);
                        if (exec_addr)
                        {
                            send_file(io, execfile.c_str(), exec_addr, 0, 528, 0, 0);
                            // if (execfile) delete[](execfile);
                        }
                        else
                        {
                            encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
                            if (send_and_check(io)) ERR_EXIT("FDL exec failed");
                        }
                    }
                }
                else
                {
                    encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
                    if (send_and_check(io)) ERR_EXIT("FDL exec failed\n");
                }
                // if (execfile) delete[](execfile);
                DEG_LOG(OP, "Execute FDL1");

                if (addr == 0x5500 || addr == 0x65000800)
                {
                    highspeed = 1;
                    if (!baudrate) baudrate = 921600;
                }

                /* FDL1 (chk = sum) */
                io->flags &= ~FLAGS_CRC16;

                encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
                for (i = 0; ; i++)
                {
                    send_msg(io);
                    recv_msg(io);
                    if (recv_type(io) == BSL_REP_VER) break;
                    DEG_LOG(W, "Failed to check baud, retry...");
                    if (i == 4)
                    {
                        o_exception = "Failed to check baud FDL1";
                        ERR_EXIT(
                            "Can not execute FDL: %s,please reboot your phone by pressing POWER and VOL_UP for 7-10 seconds.\n",
                            o_exception);
                    }
                    usleep(500000);
                }
                DEG_LOG(I, "Check baud FDL1 done.");

                DBG_LOG("Device REP_Version: ");
                print_string(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));

                if (!memcmp(io->raw_buf + 4, "SPRD4", 5) && no_fdl_mode) fdl2_executed = -1;
                if (!memcmp(io->raw_buf + 4, "SPRD4", 5)) g_app_state.device.device_mode = SPRD4;
                //special FDL1 MEM, DISABLED FOR STABILITY
#if FDL1_DUMP_MEM
                //read dump mem
                int pagecount = 0;
                char* pdump;
                char chdump;
                EnhancedFile fdump = my_oxfopen_enhanced("memdump.bin", "wb");
                encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
                while (1)
                {
                    send_msg(io);
                    ret = recv_msg(io);
                    if (!ret) ERR_EXIT("timeout reached\n");
                    if (recv_type(io) == BSL_CMD_READ_END) break;
                    pdump = (char*)(io->raw_buf + 4);
                    for (i = 0; i < 512; i++)
                    {
                        chdump = *(pdump++);
                        if (chdump == 0x7d)
                        {
                            if (*pdump == 0x5d || *pdump == 0x5e) chdump = *(pdump++) + 0x20;
                        }
                        fdump.putc(chdump);
                    }
                    DEG_LOG(I, "dump page count %d", ++pagecount);
                }
                DEG_LOG(I, "dump mem end");
                //end
#endif

                encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                if (send_and_check(io)) ERR_EXIT("FDL connect failed\n");
                DEG_LOG(I, "FDL1 connected.");
#if !USE_LIBUSB
                if (baudrate)
                {
                    uint8_t* data = io->temp_buf;
                    WRITE32_BE(data, baudrate);
                    encode_msg_nocpy(io, BSL_CMD_CHANGE_BAUD, 4);
                    if (!send_and_check(io))
                    {
                        DEG_LOG(OP, "Change baud FDL1 to %d", baudrate);
                        call_SetProperty(io->handle, 0, 100, (LPCVOID) & baudrate);
                    }
                }
#endif
                if (keep_charge)
                {
                    encode_msg_nocpy(io, BSL_CMD_KEEP_CHARGE, 0);
                    if (!send_and_check(io)) DEG_LOG(OP, "Keep charge FDL1.");
                }
                fdl1_loaded = 1;
                g_app_state.device.device_stage = FDL1;
            }
            argc -= argchange;
            argv += argchange;
        }
        else if (!strcmp(str2[1], "exec"))
        {
            //sfd_tool exec command
            if (isToolMode)
            {
                if ((argcount <= 2 && fdl1_loaded <= 0) || (argcount <= 1 && fdl1_loaded > 0))
                {
                    argc = 1;
                }
                else
                {
                    if (fdl1_loaded <= 0)
                    {
                        argc -= 2;
                        argv += 2;
                    }
                    else
                    {
                        argc -= 1;
                        argv += 1;
                    }
                }
                continue;
            }
            if (fdl2_executed > 0)
            {
                DEG_LOG(W, "FDL2 is already executed, skipped.");
                argc -= 1;
                argv += 1;
                continue;
            }
            else if (fdl1_loaded > 0)
            {
                exec_fdl1_to_fdl2(io);
                argc -= 1;
                argv += 1;
            }
            else if (fdl1_loaded != 1)
            {
                //Execute FDL1 manually
                if (argcount <= 2)
                {
                    DEG_LOG(W, "`exec` command need fdl addr when exec in FDL1");
                    argc = 1;
                    continue;
                }
                uint32_t addr = strtoul(str2[2], nullptr, 0);
                encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
                if (send_and_check(io)) ERR_EXIT("FDL exec failed\n");
                DEG_LOG(OP, "Execute FDL1");
                if (addr == 0x5500 || addr == 0x65000800)
                {
                    highspeed = 1;
                    if (!baudrate) baudrate = 921600;
                }

                /* FDL1 (chk = sum) */
                io->flags &= ~FLAGS_CRC16;

                encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
                for (i = 0; ; i++)
                {
                    send_msg(io);
                    recv_msg(io);
                    if (recv_type(io) == BSL_REP_VER) break;
                    DEG_LOG(W, "Failed to check baud, retry...");
                    if (i == 4)
                    {
                        o_exception = "Failed to check baud FDL1";
                        ERR_EXIT(
                            "Can not execute FDL: %s,please reboot your phone by pressing POWER and VOL_UP for 7-10 seconds.\n",
                            o_exception);
                    }
                    usleep(500000);
                }
                DEG_LOG(I, "Check baud FDL1 done.");

                DBG_LOG("Device REP_Version: ");
                print_string(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
                if (!memcmp(io->raw_buf + 4, "SPRD4", 5) && no_fdl_mode) fdl2_executed = -1;
                if (!memcmp(io->raw_buf + 4, "SPRD4", 5)) g_app_state.device.device_mode = SPRD4;
                //special FDL1 MEM, DISABLED FOR STABILITY
#if FDL1_DUMP_MEM
                //read dump mem
                int pagecount = 0;
                char* pdump;
                char chdump;
                EnhancedFile fdump = my_oxfopen_enhanced("memdump.bin", "wb");
                encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
                while (1)
                {
                    send_msg(io);
                    ret = recv_msg(io);
                    if (!ret) ERR_EXIT("timeout reached\n");
                    if (recv_type(io) == BSL_CMD_READ_END) break;
                    pdump = (char*)(io->raw_buf + 4);
                    for (i = 0; i < 512; i++)
                    {
                        chdump = *(pdump++);
                        if (chdump == 0x7d)
                        {
                            if (*pdump == 0x5d || *pdump == 0x5e) chdump = *(pdump++) + 0x20;
                        }
                        fdump.putc(chdump);
                    }
                    DEG_LOG(I, "dump page count %d", ++pagecount);
                }
                DEG_LOG(I, "dump mem end");
                //end
#endif

                encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                if (send_and_check(io)) ERR_EXIT("FDL connect failed\n");
                DEG_LOG(I, "FDL1 connected.");
#if !USE_LIBUSB
                if (baudrate)
                {
                    uint8_t* data = io->temp_buf;
                    WRITE32_BE(data, baudrate);
                    encode_msg_nocpy(io, BSL_CMD_CHANGE_BAUD, 4);
                    if (!send_and_check(io))
                    {
                        DEG_LOG(OP, "Change baud FDL1 to %d", baudrate);
                        call_SetProperty(io->handle, 0, 100, (LPCVOID) & baudrate);
                    }
                }
#endif
                if (keep_charge)
                {
                    encode_msg_nocpy(io, BSL_CMD_KEEP_CHARGE, 0);
                    if (!send_and_check(io)) DEG_LOG(OP, "Keep charge FDL1.");
                }
                fdl1_loaded = 1;
                g_app_state.device.device_mode = FDL1;
                argc -= 2;
                argv += 2;
            }


#if !USE_LIBUSB
		} else if (!strcmp(str2[1], "baudrate"))
            {
                if (isToolMode)
                {
                    if (argcount <= 2)
                    {
                        argc = 1;
                    }
                    else
                    {
                        argc -= 2;
                        argv += 2;
                    }
                    continue;
                }
                if (argcount > 2)
                {
                    baudrate = strtoul(str2[2], nullptr, 0);
                    if (fdl2_executed) call_SetProperty(io->handle, 0, 100, (LPCVOID) & baudrate);
                }
                DEG_LOG(I, "Baudrate is %u", baudrate);
                argc -= 2;
                argv += 2;
#else
        }
        else if (!strcmp(str2[1], "baudrate"))
        {
            if (argcount > 2)
            {
                argc -= 2;
                argv += 2;
            }
            else argc = 1;
            DEG_LOG(E, "Only Windows Driver support this command.");
#endif
        }
        else if (!strcmp(str2[1], "path"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount > 2)
            {
                // save_path 是 std::string：路径长度不再受限，整段保存
                save_path = str2[2];
            }
            DEG_LOG(I, "Save dir is %s", save_path.c_str());
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "nand_id"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            //sfd_tool func
            if (argcount > 2)
            {
                nand_id = strtol(str2[2], nullptr, 0);
                nand_info[0] = (uint8_t)pow(2, nand_id & 3); //page size
                nand_info[1] = 32 / (uint8_t)pow(2, (nand_id >> 2) & 3); //spare area size
                nand_info[2] = 64 * (uint8_t)pow(2, (nand_id >> 4) & 3); //block size
            }
            DEG_LOG(I, "Current nand ID is 0x%x", nand_id);
            argc -= 2;
            argv += 2;
        }
        else if (!strncmp(str2[1], "read_flash", 10))
        {
            if (isToolMode)
            {
                if (argcount <= 5)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 5;
                    argv += 5;
                }
                continue;
            }
            const char* fn;
            uint64_t addr, offset, size;
            if (argcount <= 5)
            {
                DEG_LOG(W, "read_flash addr offset size FILE");
                argc = 1;
                continue;
            }
            int isReadDHTB = 0;
            if (!strncmp(str2[1], "read_flash_dhtb", 15)) isReadDHTB = 1;
            addr = str_to_size(str2[2]);
            offset = str_to_size(str2[3]);
            size = str_to_size(str2[4]);
            fn = str2[5];
            if ((addr | size | offset | (addr + offset + size)) >> 32)
            {
                DEG_LOG(E, "32-bit limit reached");
                argc -= 5;
                argv += 5;
                continue;
            }
            //func
            dump_flash(io, (uint32_t)addr, (uint32_t)offset, (uint32_t)size, fn, blk_size ? blk_size : 1024,
                       isReadDHTB);
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "bl"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount < 2)
            {
                DEG_LOG(W, "bl {0,1}");
                argc = 1;
                continue;
            }
            int status = strtol(str2[2], nullptr, 0);
            if (status < 0 || status > 1)
            {
                DEG_LOG(W, "bl {0,1}");
                argc = 1;
                continue;
            }
            DEG_LOG(W, "This operation may break your device, FULL backup is important!");
            if (!check_confirm("I understand the risk and assume all responsibilities for 'bl' command."))
            {
                argc = 1;
                continue;
            }
            set_bootloader_status(io, status);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "erase_flash"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            uint64_t addr, size;
            if (argcount <= 3)
            {
                DEG_LOG(W, "erase_flash addr size");
                argc = 1;
                continue;
            }
            if (!skip_confirm)
                if (!check_confirm("erase flash"))
                {
                    argc -= 3;
                    argv += 3;
                    continue;
                }
            addr = str_to_size(str2[2]);
            size = str_to_size(str2[3]);
            if ((addr | size | (addr + size)) >> 32)
                ERR_EXIT("Error: 32-bit limit reached\n");
            uint32_t* data = (uint32_t*)io->temp_buf;
            WRITE32_BE(data, addr);
            WRITE32_BE(data + 1, size);
            encode_msg_nocpy(io, BSL_CMD_ERASE_FLASH, 4 * 2);
            if (!send_and_check(io)) DEG_LOG(I, "Erase flash successfully: 0x%08x\n", (int)addr);
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "show_cmd"))
        {
            print_all_bsl_commands();
            argc--;
            argv++;
        }
        else if (!strcmp(str2[1], "find_cmd"))
        {
            if (argcount <= 2)
            {
                DEG_LOG(W, "find_cmd [TYPE]");
                argc = 1;
                continue;
            }
            const char* name = get_bsl_enum_name(strtoul(str2[2], nullptr, 0));
            DEG_LOG(I, "%s", name);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "read_mem"))
        {
            if (isToolMode)
            {
                if (argcount <= 4)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 4;
                    argv += 4;
                }
                continue;
            }
            const char* fn;
            uint64_t addr, size;
            if (argcount <= 4)
            {
                DEG_LOG(W, "read_mem addr size FILE");
                argc = 1;
                continue;
            }

            addr = str_to_size(str2[2]);
            size = str_to_size(str2[3]);
            fn = str2[4];
            if ((addr | size | (addr + size)) >> 32)
            {
                DEG_LOG(E, "32-bit limit reached");
                argc -= 4;
                argv += 4;
                continue;
            }
            dump_mem(io, addr, size, fn, blk_size ? blk_size : 1024);
            argc -= 4;
            argv += 4;
        }
        else if (!strcmp(str2[1], "part_size") || !strcmp(str2[1], "ps"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* name;
            if (argcount <= 2)
            {
                DEG_LOG(W, "part_size|ps [partition name]");
                argc = 1;
                continue;
            }

            name = str2[2];
            if (g_app_state.flash.selected_ab < 0) select_ab(io);
            int v = io->verbose;
            io->verbose = -1;
            DEG_LOG(I, "%s: ", name);
            DEG_LOG(I, "%lld Bytes", (long long)check_partition(io, name, 1));
            io->verbose = v;
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "check_part") || !strcmp(str2[1], "cp"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* name;
            if (argcount <= 2)
            {
                DEG_LOG(W, "check_part|cp [partition name]");
                argc = 1;
                continue;
            }

            name = str2[2];
            if (g_app_state.flash.selected_ab < 0) select_ab(io);
            long long r = (long long)check_partition(io, name, 0);
            if (r == 1)
            {
                DEG_LOG(I, "%s: Exist.", name);
            }
            else if (r == 0)
            {
                DEG_LOG(I, "%s: NotExist.", name);
            }
            else DEG_LOG(E, "Failed to check.");
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "sendcmd"))
        {
            if (isToolMode)
            {
                int argchange = (argcount > 3) ? 3 : 2;
                if (argcount <= argchange)
                {
                    argc = 1;
                }
                else
                {
                    argc -= argchange;
                    argv += argchange;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "sendcmd [TYPE] <FILE>");
                argc = 1;
                continue;
            }
            size_t length = 0;
            EnhancedFile fi;
            if (argcount > 3)
            {
                fi = my_oxfopen_enhanced(str2[3], "rb");
                fi.seek(0, SEEK_END);
                length = fi.tell();
                if (length)
                {
                    fi.seek(0, SEEK_SET);
                    size_t temp_fread_res = fi.read(io->temp_buf, 1, length);
                    (void)temp_fread_res;
                }
            }
            encode_msg_nocpy(io, strtoul(str2[2], nullptr, 0), length);
            int verb = io->verbose;
            io->verbose = 2;
            int ret;
            send_msg(io);
            ret = recv_msg(io);
            if (!ret) ERR_EXIT("timeout reached\n");
            DEG_LOG(I, "Sent cmd 0x%x with %zu bytes data", strtoul(str2[2], nullptr, 0), length);
            ret = recv_type(io);
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(I, "Response 0x%04x(%s) with %u bytes data", ret, name, READ16_BE(io->raw_buf + 2));
            io->verbose = verb;
            argc -= (argcount > 3) ? 3 : 2;
            argv += (argcount > 3) ? 3 : 2;
        }
        else if (!strcmp(str2[1], "read_spec"))
        {
            if (isToolMode)
            {
                if (argcount <= 5)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 5;
                    argv += 5;
                }
                continue;
            }
            const char *name, *fn;
            uint64_t offset, size;
            uint64_t realsize = 0;
            if (argcount <= 5)
            {
                DEG_LOG(
                    W, "read_spec part_name offset size FILE\n(read ubi on nand) read_spec system 0 ubi40m system.bin");
                argc = 1;
                continue;
            }

            offset = str_to_size_ubi(str2[3], nand_info);
            size = str_to_size_ubi(str2[4], nand_info);
            fn = str2[5];

            name = str2[2];
            get_partition_info(io, name, 0);
            if (!gPartInfo.size)
            {
                DEG_LOG(W, "Partition not exist");
                argc -= 5;
                argv += 5;
                continue;
            }

            if (0xffffffff == size) size = check_partition(io, gPartInfo.name, 1);
            if (offset + size < offset)
            {
                DEG_LOG(E, "64-bit limit reached");
                argc -= 5;
                argv += 5;
                continue;
            }
            dump_partition(io, gPartInfo.name, offset, size, fn, blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "r") || !strcmp(str2[1], "read_part"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* name = str2[2];
            int loop_count = 0, in_loop = 0;
            const char* list[] = {"vbmeta", "splloader", "uboot", "sml", "trustos", "teecfg", "boot", "recovery"};
            if (argcount <= 2)
            {
                DEG_LOG(W, "r|read_part all/all_lite/partition_name/part_id");
                argc = 1;
                continue;
            }
            warn_if_savepath_unset("read_part");
            if (!strcmp(name, "preset_modem"))
            {
                start_signal();
                if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
                if (!io->part_count)
                {
                    DEG_LOG(W, "Partition table not available");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                if (g_app_state.flash.selected_ab > 0)
                {
                    DEG_LOG(OP, "Saving slot info");
                    dump_partition(io, "misc", 0, 1048576, "misc.bin", blk_size);
                }
                for (i = 0; i < io->part_count; i++)
                    if (isCancel) break;
                if (0 == strncmp("l_", (*(io->ptable + i)).name, 2) || 0 == strncmp("nr_", (*(io->ptable + i)).name, 3))
                {
                    char dfile[40];
                    snprintf(dfile, sizeof(dfile), "%s.bin", (*(io->ptable + i)).name);
                    dump_partition(io, (*(io->ptable + i)).name, 0, (*(io->ptable + i)).size, dfile,
                                   blk_size ? blk_size : DEFAULT_BLK_SIZE);
                }
                argc -= 2;
                argv += 2;
                continue;
            }
            else if (!strcmp(name, "all"))
            {
                start_signal();

                if (!isCMethod)
                {
                    if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
                    if (!io->part_count)
                    {
                        DEG_LOG(W, "Partition table not available\n");
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                    dump_partition(io, "splloader", 0, g_spl_size, "splloader.bin",
                                   blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    for (i = 0; i < io->part_count; i++)
                    {
                        if (isCancel)
                        {
                            break;
                        }
                        char dfile[40];
                        if (!strncmp((*(io->ptable + i)).name, "blackbox", 8)) continue;
                        else if (!strncmp((*(io->ptable + i)).name, "cache", 5)) continue;
                        else if (!strncmp((*(io->ptable + i)).name, "userdata", 8)) continue;
                        snprintf(dfile, sizeof(dfile), "%s.bin", (*(io->ptable + i)).name);
                        dump_partition(io, (*(io->ptable + i)).name, 0, (*(io->ptable + i)).size, dfile,
                                       blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    }
                }
                else
                {
                    if (!io->part_count_c)
                    {
                        DEG_LOG(W, "Partition table not available\n");
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                    dump_partition(io, "splloader", 0, g_spl_size, "splloader.bin",
                                   blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    for (i = 0; i < io->part_count_c; i++)
                    {
                        if (isCancel) break;
                        char dfile[40];
                        if (!strncmp((*(io->Cptable + i)).name, "blackbox", 8)) continue;
                        else if (!strncmp((*(io->Cptable + i)).name, "cache", 5)) continue;
                        else if (!strncmp((*(io->Cptable + i)).name, "userdata", 8)) continue;
                        snprintf(dfile, sizeof(dfile), "%s.bin", (*(io->Cptable + i)).name);
                        dump_partition(io, (*(io->Cptable + i)).name, 0, (*(io->Cptable + i)).size, dfile,
                                       blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    }
                }
                argc -= 2;
                argv += 2;
                continue;
            }
            else if (!strcmp(name, "all_lite"))
            {
                start_signal();

                if (!isCMethod)
                {
                    if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
                    if (!io->part_count)
                    {
                        DEG_LOG(E, "Partition table not available\n");
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                    dump_partition(io, "splloader", 0, g_spl_size, "splloader.bin",
                                   blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    for (i = 0; i < io->part_count; i++)
                    {
                        if (isCancel) break;
                        char dfile[40];
                        size_t namelen = strlen((*(io->ptable + i)).name);
                        if (!strncmp((*(io->ptable + i)).name, "blackbox", 8)) continue;
                        else if (!strncmp((*(io->ptable + i)).name, "cache", 5)) continue;
                        else if (!strncmp((*(io->ptable + i)).name, "userdata", 8)) continue;
                        if (g_app_state.flash.selected_ab == 1 && namelen > 2 && 0 == strcmp(
                            (*(io->ptable + i)).name + namelen - 2, "_b"))
                            continue;
                        else if (g_app_state.flash.selected_ab == 2 && namelen > 2 && 0 == strcmp(
                            (*(io->ptable + i)).name + namelen - 2, "_a"))
                            continue;
                        snprintf(dfile, sizeof(dfile), "%s.bin", (*(io->ptable + i)).name);
                        dump_partition(io, (*(io->ptable + i)).name, 0, (*(io->ptable + i)).size, dfile,
                                       blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    }
                }
                else
                {
                    if (!io->part_count_c)
                    {
                        DEG_LOG(E, "Partition table not available\n");
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                    dump_partition(io, "splloader", 0, g_spl_size, "splloader.bin",
                                   blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    for (i = 0; i < io->part_count_c; i++)
                    {
                        if (isCancel) break;
                        char dfile[40];
                        size_t namelen = strlen((*(io->Cptable + i)).name);
                        if (!strncmp((*(io->Cptable + i)).name, "blackbox", 8)) continue;
                        else if (!strncmp((*(io->Cptable + i)).name, "cache", 5)) continue;
                        else if (!strncmp((*(io->Cptable + i)).name, "userdata", 8)) continue;
                        if (g_app_state.flash.selected_ab == 1 && namelen > 2 && 0 == strcmp(
                            (*(io->Cptable + i)).name + namelen - 2, "_b"))
                            continue;
                        else if (g_app_state.flash.selected_ab == 2 && namelen > 2 && 0 == strcmp(
                            (*(io->Cptable + i)).name + namelen - 2, "_a"))
                            continue;
                        snprintf(dfile, sizeof(dfile), "%s.bin", (*(io->Cptable + i)).name);
                        dump_partition(io, (*(io->Cptable + i)).name, 0, (*(io->Cptable + i)).size, dfile,
                                       blk_size ? blk_size : DEFAULT_BLK_SIZE);
                    }
                }
                argc -= 2;
                argv += 2;
                continue;
            }
            else
            {
                if (!strcmp(name, "preset_resign"))
                {
                    loop_count = 7;
                    name = list[loop_count];
                    in_loop = 1;
                }
            rloop:
                get_partition_info(io, name, 1);
                if (!gPartInfo.size)
                {
                    if (loop_count)
                    {
                        name = list[--loop_count];
                        goto rloop;
                    }
                    DEG_LOG(E, "Partition not exist\n");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
            }
            char dfile[40];
            if (isdigit(str2[2][0])) snprintf(dfile, sizeof(dfile), "%s.img", gPartInfo.name);
            else if (in_loop) snprintf(dfile, sizeof(dfile), "%s.img", list[loop_count]);
            else snprintf(dfile, sizeof(dfile), "%s.img", name);
            dump_partition(io, gPartInfo.name, 0, gPartInfo.size, dfile, blk_size ? blk_size : DEFAULT_BLK_SIZE);
            if (loop_count--)
            {
                name = list[loop_count];
                goto rloop;
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "read_parts"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* fn;
            if (argcount <= 2)
            {
                DEG_LOG(W, "read_parts partition_table_file");
                argc = 1;
                continue;
            }
            warn_if_savepath_unset("read_parts");
            fn = str2[2];
            EnhancedFile fi = oxfopen_enhanced(fn, "r");
            if (!fi)
            {
                DEG_LOG(E, "File does not exist.");
                argc -= 2;
                argv += 2;
                continue;
            }
            fi.close();
            dump_partitions(io, fn, nand_info, blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "pac"))
        {
            if (argcount <= 2)
            {
                DEG_LOG(W, "pac FILE [EXTRACT PATH(Optional)]");
                argc = 1;
                continue;
            }
            const char* fn = str2[2];
            std::error_code path_ec;
            const bool is_folder = std::filesystem::is_directory(utf8_to_path(fn), path_ec);
            int pac_arg_consumed = 2;

            bool i_is = false;
            if (is_folder)
            {
                if (argcount > 3)
                {
                    DEG_LOG(W, "EXTRACT PATH is ignored when FILE is an unpacked PAC folder.");
                    pac_arg_consumed = 3;
                }
                g_app_state.flash.pac_folder = fn;
                i_is = pac_load_folder(fn);
            }
            else
            {
                if (argcount <= 3)
                {
                    DEG_LOG(W, "pac FILE [EXTRACT PATH(Optional)]");
                    DEG_LOG(W, "An extract path is required when FILE is a PAC file.");
                    argc = 1;
                    continue;
                }
                const char* path = str2[3];
                pac_arg_consumed = 3;
                g_app_state.flash.pac_folder = path;
                EnhancedFile fi = oxfopen_enhanced(fn, "r");
                if (!fi)
                {
                    DEG_LOG(E, "File does not exist.");
                    argc = 1;
                    continue;
                }
                fi.close();
                i_is = pac_extract(fn, path);
            }
            if (isToolMode && i_is)
            {
                // tool mode：不连设备，打印离线计划，便于对比两个 PAC 的差异。
                pac_print_offline_plan();
            }
            pac_part_select_t* select_table = nullptr;
            if (!isToolMode && i_is)
            {
                if (!g_app_state.flash.isPacRdaTable && io->part_count_pac > 0)
                {
                    select_table = NEWN pac_part_select_t[128];
                    if (!select_table)
                    {
                        ERR_EXIT("Memory allocation failed for partition selection table.");
                    }
                    for (int k = 0; k < io->part_count_pac; k++)
                    {
                        snprintf(select_table[k].name, sizeof(select_table[k].name), "%s",
                                 (*(io->pacptable + k)).name);
                        select_table[k].Selected = true;
                    }
                    signal(SIGINT, SIG_DFL);
                    start_signal();
                    showCanceled = false;
                    while (true)
                    {
                        for (int k = 0; k < io->part_count_pac; k++)
                        {
                            DEG_LOG(I, "%s, toggle=%s", select_table[k].name,
                                    select_table[k].Selected ? "yes" : "no");
                        }
                        DEG_LOG(
                            I,
                            "Select partitions to flash, type the partition name to toggle selection, type CTRL+C and enter to finish:");
                        printf("[SELECT]: ");
                        std::string name;
                        std::getline(std::cin, name);
                        if (isCancel)
                        {
                            showCanceled = true;
                            break;
                        }
                        bool found = false;
                        for (int k = 0; k < io->part_count_pac; k++)
                        {
                            if (name == select_table[k].name)
                            {
                                select_table[k].Selected = !select_table[k].Selected;
                                found = true;
                                break;
                            }
                        }
                        if (!found)
                        {
                            DEG_LOG(W, "Partition not found in PAC firmware.");
                        }
                    }
                    g_app_state.flash.selected_pacptable.clear();
                    for (int l = 0; l < io->part_count_pac; l++)
                    {
                        if (select_table[l].Selected)
                        {
                            DEG_LOG(I, "Selected partition: %s", select_table[l].name);
                            g_app_state.flash.selected_pacptable.emplace_back(select_table[l].name);
                        }
                    }
                    delete[] select_table;
                    if (check_confirm("flash pac")) pac_flash(g_app_state.flash.pac_folder.c_str());
                }
                else if (g_app_state.flash.isPacRdaTable)
                {
                    DEG_LOG(I, "RDA Table detected.");

                    // RD 的 RDA 逻辑：按 XML <Scheme/File> 顺序执行条目（不再按 PAC
                    // 文件表顺序），并按 Type/Flag 分派：
                    //   Flag=1 数据条目 → 按地址 Download（无 Block id）或 DownloadByID（有 id）
                    //   EraseFlash      → 按地址/分区擦除
                    //   Flag=0 操作     → PhaseCheck/ISE 交给生成器（需要 Block id）
                    PacFile& unpac = g_app_state.pacFile;
                    if (!pac_validate_required_files())
                    {
                        argc = 1;
                        continue;
                    }
                    const std::vector<pac_plan::Item> rdaPlan =
                        pac_plan::build(unpac, g_app_state.pacXml, 0);
                    struct RdaPacEntry
                    {
                        int index = 0;   // rdaPlan 下标
                        int kind = 0;    // pac_plan::Kind
                        std::string label;
                        std::string id;
                        std::string name;
                        uint32_t addr = 0;
                        uint32_t size = 0;
                        bool selected = true;
                    };
                    std::vector<RdaPacEntry> rdaEntries;
                    for (size_t pi = 0; pi < rdaPlan.size(); ++pi)
                    {
                        const pac_plan::Item& it = rdaPlan[pi];
                        if (it.kind == pac_plan::Kind::Skip) continue;

                        const sprd_file_t* f = (it.pac_index >= 0) ? &unpac.files[it.pac_index] : nullptr;
                        uint32_t addr = 0;
                        if (!it.info.blocks.empty() && !it.info.blocks.front().base.empty())
                        {
                            addr = static_cast<uint32_t>(
                                strtoul(it.info.blocks.front().base.c_str(), nullptr, 0));
                        }
                        if (addr == 0 && f) addr = f->addr[0];
                        const uint32_t size = f ? f->size : 0;

                        if (it.kind == pac_plan::Kind::Flash && size == 0)
                        {
                            DEG_LOG(W, "Skipping empty PAC entry: %s",
                                    it.pac_id.empty() ? it.pac_name.c_str() : it.pac_id.c_str());
                            continue;
                        }
                        if (it.kind == pac_plan::Kind::Flash && addr == 0)
                        {
                            // RDA Table PAC 依赖物理地址；地址未知时写入 0 非常危险。
                            DEG_LOG(W, "Skipping RDA PAC entry without physical address: %s",
                                    it.pac_id.empty() ? it.pac_name.c_str() : it.pac_id.c_str());
                            continue;
                        }

                        RdaPacEntry e;
                        e.index = static_cast<int>(pi);
                        e.kind = static_cast<int>(it.kind);
                        e.id = it.pac_id;
                        e.name = it.pac_name;
                        e.addr = addr;
                        e.size = size;
                        e.label = it.pac_id.empty() ? it.pac_name : it.pac_id;
                        for (const auto& prev : rdaEntries)
                        {
                            if (prev.label == e.label)
                            {
                                e.label += "#" + std::to_string(e.index);
                                break;
                            }
                        }
                        rdaEntries.push_back(e);
                    }
                    if (rdaEntries.empty())
                    {
                        DEG_LOG(E, "No flashable entries found in RDA PAC.");
                        argc = 1;
                        continue;
                    }
                    signal(SIGINT, SIG_DFL);
                    start_signal();
                    showCanceled = false;
                    while (true)
                    {
                        for (const auto& e : rdaEntries)
                        {
                            DEG_LOG(I, "[%d] %s, addr=0x%08x, size=0x%x, file=%s, toggle=%s",
                                    e.index, e.label.c_str(), e.addr, e.size, e.name.c_str(),
                                    e.selected ? "yes" : "no");
                        }
                        DEG_LOG(
                            I,
                            "Select entries to flash, type the entry name/index to toggle selection, type CTRL+C and enter to finish:");
                        printf("[SELECT]: ");
                        std::string input;
                        std::getline(std::cin, input);
                        if (isCancel)
                        {
                            showCanceled = true;
                            break;
                        }
                        size_t first = input.find_first_not_of(" \t\r\n");
                        size_t last = input.find_last_not_of(" \t\r\n");
                        if (first == std::string::npos) continue;
                        input = input.substr(first, last - first + 1);
                        bool found = false;
                        for (auto& e : rdaEntries)
                        {
                            if (input == e.label || input == e.id || input == e.name ||
                                input == std::to_string(e.index))
                            {
                                e.selected = !e.selected;
                                found = true;
                                break;
                            }
                        }
                        if (!found)
                        {
                            DEG_LOG(W, "Entry not found in RDA PAC.");
                        }
                    }
                    auto isRdaSelected = [&rdaEntries](int fileIndex)
                    {
                        for (const auto& e : rdaEntries)
                        {
                            if (e.index == fileIndex) return e.selected;
                        }
                        return false;
                    };
                    if (check_confirm("flash pac"))
                    {
                        std::string fdl1_path;
                        uint32_t fdl1_base_addr = 0;
                        std::string fdl2_path;
                        uint32_t fdl2_base_addr = 0;
                        for (int i = 0; i < unpac.fileCount; i++)
                        {
                            const sprd_file_t& file = unpac.files[i];
                            if (file.id[0])
                            {
                                if (!my_strnicmp(unpac.u16_to_u8(file.id, MAX_U16_SN).c_str(), "FDL", 3))
                                {
                                    std::string name = unpac.u16_to_u8(file.name, MAX_U16_SN);
                                    if (name.empty()) fdl1_path = "";
#ifndef _WIN32
                                    else fdl1_path = g_app_state.flash.pac_folder + "/" + name;
#else
                                    else fdl1_path = g_app_state.flash.pac_folder + "\\" + name;
#endif
                                    auto fdl1info = g_app_state.pacXml.getFileInfoByOperation("FDL");
                                    if (!fdl1info.blocks.empty())
                                    {
                                        fdl1_base_addr = strtoul(fdl1info.blocks.front().base.c_str(), nullptr, 16);
                                        DEG_LOG(I, "XML: FDL1_BASE_ADDR=%u", fdl1_base_addr);
                                    }
                                    else
                                    {
                                        fdl1_base_addr = file.addr[0];
                                    }
                                    break;
                                }
                            }
                        }
                        for (int i = 0; i < unpac.fileCount; i++)
                        {
                            const sprd_file_t& file = unpac.files[i];
                            if (file.id[0])
                            {
                                if (!my_strnicmp(unpac.u16_to_u8(file.id, MAX_U16_SN).c_str(), "FDL2", 4))
                                {
                                    std::string name = unpac.u16_to_u8(file.name, MAX_U16_SN);
                                    if (name.empty()) fdl2_path = "";
#ifndef _WIN32
                                    else fdl2_path = g_app_state.flash.pac_folder + "/" + name;
#else
                                    else fdl2_path = g_app_state.flash.pac_folder + "\\" + name;
#endif
                                    auto fdl2info = g_app_state.pacXml.getFileInfoByOperation("FDL2");
                                    if (!fdl2info.blocks.empty())
                                    {
                                        fdl2_base_addr = strtoul(fdl2info.blocks.front().base.c_str(), nullptr, 16);
                                        DEG_LOG(I, "XML: FDL2_BASE_ADDR=%u", fdl2_base_addr);
                                    }
                                    else
                                    {
                                        fdl2_base_addr = file.addr[0];
                                    }
                                    break;
                                }
                            }
                        }
                        DEG_LOG(I, "FDL1_PATH=%s", fdl1_path.c_str());
                        DEG_LOG(I, "FDL1_BASE_ADDR=%u", fdl1_base_addr);
                        DEG_LOG(I, "FDL2_PATH=%s", fdl2_path.c_str());
                        DEG_LOG(I, "FDL2_BASE_ADDR=%u", fdl2_base_addr);
                        if (g_app_state.device.device_stage == BROM)
                        {
                            if (fdl1_base_addr == 0 || fdl1_path.empty())
                            {
                                DEG_LOG(E, "Can not read FDL1 info from PAC");
                                argc = 1;
                                continue;
                            }
                            EnhancedFile fi = oxfopen_enhanced(fdl1_path.c_str(), "r");
                            if (!fi)
                            {
                                DEG_LOG(W, "File does not exist.\n");
                                argc = 1;
                                continue;
                            }
                            fi.close();
                            send_file(io, fdl1_path.c_str(), fdl1_base_addr, 0, 528, 0, 0);
                            encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
                            if (send_and_check(io)) ERR_EXIT("FDL exec failed\n");

                            DEG_LOG(OP, "Execute FDL1");

                            if (fdl1_base_addr == 0x5500 || fdl1_base_addr == 0x65000800)
                            {
                                highspeed = 1;
                                if (!baudrate) baudrate = 921600;
                            }

                            /* FDL1 (chk = sum) */
                            io->flags &= ~FLAGS_CRC16;

                            encode_msg(io, BSL_CMD_CHECK_BAUD, nullptr, 1);
                            for (int i = 0; ; i++)
                            {
                                send_msg(io);
                                recv_msg(io);
                                if (recv_type(io) == BSL_REP_VER) break;
                                DEG_LOG(W, "Failed to check baud, retry...");
                                if (i == 4)
                                {
                                    ERR_EXIT(
                                        "Can not execute FDL, please reboot your phone by pressing POWER and VOL_UP for 7-10 seconds.\n");
                                }
                                usleep(500000);
                            }
                            DEG_LOG(I, "Check baud FDL1 done.");

                            DEG_LOG(I, "Device REP_Version: ");
                            print_string(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));


                            encode_msg_nocpy(io, BSL_CMD_CONNECT, 0);
                            if (send_and_check(io)) ERR_EXIT("FDL connect failed\n");
                            DEG_LOG(I, "FDL1 connected.");
#if !USE_LIBUSB
                            if (baudrate)
                            {
                                uint8_t* data = io->temp_buf;
                                WRITE32_BE(data, baudrate);
                                encode_msg_nocpy(io, BSL_CMD_CHANGE_BAUD, 4);
                                if (!send_and_check(io))
                                {
                                    DEG_LOG(OP, "Change baud FDL1 to %d", baudrate);
                                    call_SetProperty(io->handle, 0, 100, (LPCVOID) & baudrate);
                                }
                            }
#endif

                            encode_msg_nocpy(io, BSL_CMD_KEEP_CHARGE, 0);
                            if (!send_and_check(io)) DEG_LOG(OP, "Keep charge FDL1.");

                            fdl1_loaded = 1;
                            g_app_state.device.device_stage = FDL1;
                        }
                        if (g_app_state.device.device_stage == FDL1)
                        {
                            if (fdl2_base_addr == 0 || fdl2_path.empty())
                            {
                                DEG_LOG(E, "Can not read FDL2 info from PAC");
                                argc = 1;
                                continue;
                            }
                            EnhancedFile fi = oxfopen_enhanced(fdl2_path.c_str(), "r");
                            if (!fi)
                            {
                                DEG_LOG(W, "File does not exist.\n");
                                argc = 1;
                                continue;
                            }
                            fi.close();
                            // FDL2
                            send_file(io, fdl2_path.c_str(), fdl2_base_addr, 0, 528, 0, 0);
                            memset(&Da_Info, 0, sizeof(Da_Info));
                            encode_msg_nocpy(io, BSL_CMD_EXEC_DATA, 0);
                            send_msg(io);
                            // Feature phones respond immediately,
                            // but it may take a second for a smartphone to respond.
                            int ret = recv_msg_timeout(io, 15000);
                            if (!ret)
                            {
                                ERR_EXIT("timeout reached\n");
                            }
                            ret = recv_type(io);
                            // Is it always bullshit?
                            if (ret == BSL_REP_INCOMPATIBLE_PARTITION)
                                get_Da_Info(io);
                            else if (ret != BSL_REP_ACK)
                            {
                                const char* name = get_bsl_enum_name(ret);
                                ERR_EXIT("unexpected response (%s : 0x%04x)\n", name, ret);
                            }
                            DEG_LOG(OP, "Execute FDL2");
                            //remove 0d detection for nand device
                            //This is not supported on certain devices.
                            /*
                            encode_msg_nocpy(io, BSL_CMD_READ_FLASH_INFO, 0);
                            send_msg(io);
                            ret = recv_msg(io);
                            if (ret) {
                                ret = recv_type(io);
                                if (ret != BSL_REP_READ_FLASH_INFO) DEG_LOG(E,"unexpected response (0x%04x)\n", ret);
                                else Da_Info.dwStorageType = 0x101;
                                // need more samples to cover BSL_REP_READ_MCP_TYPE packet to nand_id/nand_info
                                // for nand_id 0x15, packet is 00 9b 00 0c 00 00 00 00 00 02 00 00 00 00 08 00
                            }
                            */
                            if (Da_Info.bDisableHDLC)
                            {
                                encode_msg_nocpy(io, BSL_CMD_DISABLE_TRANSCODE, 0);
                                if (!send_and_check(io))
                                {
                                    io->flags &= ~FLAGS_TRANSCODE;
                                    DEG_LOG(OP, "Try to disable transcode 0x7D.");
                                }
                            }
                            int o = io->verbose;
                            io->verbose = -1;
                            g_spl_size = check_partition(io, "splloader", 1);
                            io->verbose = o;
                            if (Da_Info.dwStorageType == 0x101) DEG_LOG(I, "Device storage is nand.");
                            if (nand_id == DEFAULT_NAND_ID)
                            {
                                nand_info[0] = (uint8_t)pow(2, nand_id & 3); //page size
                                nand_info[1] = 32 / (uint8_t)pow(2, (nand_id >> 2) & 3); //spare area size
                                nand_info[2] = 64 * (uint8_t)pow(2, (nand_id >> 4) & 3); //block size
                            }
                            fdl2_executed = 1;
                            g_app_state.device.device_stage = FDL2;
                        }
                        // 生成型操作的询问（与分区模式 CLI 一致，默认关闭）。
                        {
                            const std::vector<FileInfo> xml_files = pac_plan::xml_exec_order(unpac, g_app_state.pacXml);
                            bool has_phasecheck = false;
                            bool has_ise = false;
                            for (const FileInfo& f : xml_files)
                            {
                                if (!my_stricmp(f.id.c_str(), "PhaseCheck") ||
                                    (!f.idAlias.empty() && !my_stricmp(f.idAlias.c_str(), "PhaseCheck")))
                                    has_phasecheck = true;
                                if (!my_stricmp(f.id.c_str(), "ISE") || !my_stricmp(f.idAlias.c_str(), "ISE") ||
                                    !my_stricmp(f.id.c_str(), "ISE_DATA") || !my_stricmp(f.idAlias.c_str(), "ISE_DATA"))
                                    has_ise = true;
                            }
                            g_app_state.flash.isPacWritePhaseCheck = false;
                            if (has_phasecheck)
                            {
                                std::cout << "Do you want to write PhaseCheck production info? (y/N): " << std::endl;
                                std::string v;
                                std::getline(std::cin, v);
                                g_app_state.flash.isPacWritePhaseCheck = (v == "y" || v == "Y");
                            }
                            const std::string prd = pac_plan::product_name(unpac, g_app_state.pacXml);
                            g_app_state.flash.isPacWriteApr = false;
                            if (!prd.empty() && g_app_state.pacXml.getProductApr(prd) != 0)
                            {
                                std::cout << "Do you want to write APR info (PAC build time)? (y/N): " << std::endl;
                                std::string v;
                                std::getline(std::cin, v);
                                g_app_state.flash.isPacWriteApr = (v == "y" || v == "Y");
                            }
                            g_app_state.flash.isPacWriteIse = false;
                            if (has_ise)
                            {
                                std::cout << "Do you want to generate ISE from your PhaseCheck.ini? (y/N): " << std::endl;
                                std::string v;
                                std::getline(std::cin, v);
                                g_app_state.flash.isPacWriteIse = (v == "y" || v == "Y");
                            }
                        }

                        pac_skip_empty_operations();
                        DEG_LOG(I, "Device is in FDL2 stage now, flash pac");
                        bool rda_has_flash = false;
                        for (size_t pi = 0; pi < rdaPlan.size(); ++pi)
                        {
                            const pac_plan::Item& it = rdaPlan[pi];
                            if (it.kind == pac_plan::Kind::Skip) continue;
                            if (!isRdaSelected(static_cast<int>(pi)))
                            {
                                DEG_LOG(I, "PAC entry #%d not selected for flashing, skipping.", static_cast<int>(pi));
                                continue;
                            }

                            const sprd_file_t* f = (it.pac_index >= 0) ? &unpac.files[it.pac_index] : nullptr;
                            uint32_t base = 0;
                            if (!it.info.blocks.empty() && !it.info.blocks.front().base.empty())
                            {
                                base = static_cast<uint32_t>(
                                    strtoul(it.info.blocks.front().base.c_str(), nullptr, 0));
                            }
                            if (base == 0 && f) base = f->addr[0];
                            const std::string& partition = it.partition;
                            const unsigned step = blk_size ? blk_size : DEFAULT_BLK_SIZE;
                            // 与 RD 一致：按 Type（BMFileType.ini）决定 ByID 还是按地址。
                            const pac_plan::PacOpMode op_mode = pac_plan::pac_op_mode_of(it.info.type);
                            const bool by_id = (op_mode == pac_plan::PacOpMode::ById) ||
                                               (op_mode == pac_plan::PacOpMode::Unknown && !partition.empty());

                            if (it.kind == pac_plan::Kind::Erase)
                            {
                                if (by_id)
                                {
                                    // RD: EraseFlashByID
                                    DEG_LOG(OP, "RDA: erase partition %s", partition.c_str());
                                    erase_partition(io, partition.c_str(), isCMethod);
                                    continue;
                                }
                                // RD: EraseFlash（按地址，大小取 XML <Block><Size>）
                                uint32_t esize = 0;
                                if (!it.info.blocks.empty() && !it.info.blocks.front().size.empty())
                                {
                                    esize = static_cast<uint32_t>(
                                        strtoul(it.info.blocks.front().size.c_str(), nullptr, 0));
                                }
                                if (esize == 0 && f) esize = f->size;
                                if (esize != 0xFFFFFFFF && (esize & 1)) esize++;  // RD: 奇数长度 +1
                                if (base == 0)
                                {
                                    DEG_LOG(W, "RDA: erase entry %s skipped (no address)", it.pac_id.c_str());
                                    continue;
                                }
                                uint32_t* data = (uint32_t*)io->temp_buf;
                                WRITE32_BE(data, base);
                                WRITE32_BE(data + 1, esize);
                                encode_msg_nocpy(io, BSL_CMD_ERASE_FLASH, 4 * 2);
                                if (!send_and_check(io))
                                    DEG_LOG(OP, "Erase flash at 0x%08x, size 0x%x", base, esize);
                                else
                                    DEG_LOG(E, "Erase flash failed at 0x%08x", base);
                                continue;
                            }

                            if (it.kind == pac_plan::Kind::Unsupported)
                            {
                                if (!by_id)
                                {
                                    // 地址模式：RD 对 PhaseCheck/ISE 也是生成内容后按 <Base> 地址 Download。
                                    if (base != 0)
                                    {
                                        if (!my_stricmp(it.pac_id.c_str(), "PhaseCheck"))
                                        {
                                            if (!g_app_state.flash.isPacWritePhaseCheck)
                                            {
                                                DEG_LOG(I, "PhaseCheck not selected on the PAC page, skipped");
                                                continue;
                                            }
                                            std::string sn;
                                            pac_generate::PhaseCheckFormat fmt =
                                                pac_generate::PhaseCheckFormat::Sp09;
                                            uint64_t old_size = 0;
                                            TempFile old = dump_flash_to_temp(
                                                io, base, 0,
                                                static_cast<uint32_t>(pac_generate::kProductionInfoSize),
                                                step, 0, &old_size);
                                            if (!old.empty() && old_size > 0)
                                            {
                                                size_t n = 0;
                                                uint8_t* d = loadfile(old.c_str(), &n, 0);
                                                if (d)
                                                {
                                                    std::vector<uint8_t> data(d, d + n);
                                                    delete[] d;
                                                    data.resize(pac_generate::kProductionInfoSize, 0xFF);
                                                    fmt = pac_generate::detect_phasecheck_format(data);
                                                    sn = pac_generate::find_phasecheck_sn(data);
                                                }
                                            }
                                            std::vector<uint8_t> buf =
                                                pac_generate::build_phasecheck_buffer(sn, std::string(), fmt);
                                            send_buf(io, base, end_data, step, buf.data(),
                                                     static_cast<unsigned>(buf.size()));
                                            DEG_LOG(OP, "PhaseCheck: wrote %zu bytes to 0x%08x",
                                                    buf.size(), base);
                                            continue;
                                        }
                                        if (!my_stricmp(it.pac_id.c_str(), "ISE") ||
                                            !my_stricmp(it.pac_id.c_str(), "ISE_DATA"))
                                        {
                                            if (!g_app_state.flash.isPacWriteIse)
                                            {
                                                DEG_LOG(I, "%s: ISE generation disabled (shell only)",
                                                        it.pac_id.c_str());
                                                continue;
                                            }
                                            if (!pac_generate::ise_ini_usable(
                                                    g_app_state.flash.phasecheckIniPath))
                                            {
                                                DEG_LOG(W, "%s: no usable ISE ini selected, skipped",
                                                        it.pac_id.c_str());
                                                continue;
                                            }
                                            std::vector<uint8_t> payload;
                                            std::string err;
                                            if (!pac_generate::build_ise_payload(
                                                    g_app_state.flash.phasecheckIniPath, it.pac_id,
                                                    payload, err))
                                            {
                                                DEG_LOG(W, "%s: cannot generate (%s), skipped",
                                                        it.pac_id.c_str(), err.c_str());
                                                continue;
                                            }
                                            send_buf(io, base, end_data, step, payload.data(),
                                                     static_cast<unsigned>(payload.size()));
                                            DEG_LOG(OP, "Generate %s: %zu bytes -> 0x%08x",
                                                    it.pac_id.c_str(), payload.size(), base);
                                            continue;
                                        }
                                    }
                                    DEG_LOG(W, "RDA: generated op %s has no partition id/address, skipped",
                                            it.pac_id.c_str());
                                    continue;
                                }
                                if (partition.empty())
                                {
                                    DEG_LOG(W, "RDA: by-ID op %s has no Block id in XML, skipped",
                                            it.pac_id.c_str());
                                    continue;
                                }
                                pac_generate::run_operation(io, it.pac_id, it.info.type, partition, step,
                                                            isCMethod,
                                                            g_app_state.flash.isPacWritePhaseCheck,
                                                            g_app_state.flash.isPacWriteIse,
                                                            g_app_state.flash.phasecheckIniPath);
                                continue;
                            }

                            // Kind::Flash
                            if (!f) continue;
                            std::string name = unpac.u16_to_u8(f->name, MAX_U16_SN);
                            if (name.empty()) continue;
#ifndef _WIN32
                            std::string file_path = g_app_state.flash.pac_folder + "/" + name;
#else
                            std::string file_path = g_app_state.flash.pac_folder + "\\" + name;
#endif
                            const bool nv_entry = !my_strnicmp(it.info.type.c_str(), "NV", 2) ||
                                                  !my_stricmp(it.pac_id.c_str(), "NV");
                            rda_has_flash = true;

                            if (by_id)
                            {
                                // Type 为 *2/NV_COMM 等：RD 的 DownloadByID 路径（需要 Block id）
                                if (nv_entry && g_app_state.flash.isPacMergingNV)
                                {
                                    if (!get_nvlist_xml(io, g_app_state.flash.pac_xmlPath.c_str()))
                                    {
                                        DEG_LOG(W, "NV merge: XML disables NV backup, writing %s unmerged",
                                                partition.c_str());
                                    }
                                    else
                                    {
                                        get_partition_info(io, partition.c_str(), 1);
                                        uint64_t old_size = 0;
                                        TempFile old = dump_partition_to_temp(
                                            io, partition.c_str(), 0,
                                            static_cast<uint64_t>(gPartInfo.size), step, &old_size);
                                        size_t a_size = 0;
                                        size_t b_size = 0;
                                        size_t c_size = 0;
                                        uint8_t* a = (old.empty() || old_size == 0)
                                                         ? nullptr
                                                         : loadfile(old.c_str(), &a_size, 0);
                                        uint8_t* b = loadfile(file_path.c_str(), &b_size, 0);
                                        bool merged = false;
                                        if (a && b)
                                        {
                                            uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                                            if (c)
                                            {
                                                merged = merge_nv_rd(io, a, a_size, b, b_size, c,
                                                                     a_size + b_size + MERGE_NV_SLACK, &c_size);
                                                if (merged)
                                                {
                                                    load_merged_nv(io, partition.c_str(), c, c_size, step);
                                                }
                                                free(c);
                                            }
                                        }
                                        if (a) delete[] a;
                                        if (b) delete[] b;
                                        if (!merged)
                                        {
                                            DEG_LOG(E, "NV merge failed for %s, aborting", partition.c_str());
                                            ERR_EXIT("NV merge failed for %s", partition.c_str());
                                        }
                                        continue;
                                    }
                                }
                                if (partition.empty())
                                {
                                    DEG_LOG(W, "RDA: by-ID entry %s has no Block id in XML, skipped",
                                            it.pac_id.c_str());
                                    continue;
                                }
                                load_partition_unify(io, partition.c_str(), file_path.c_str(), step, isCMethod);
                                continue;
                            }

                            // 无 Block id：RD 的 Download（地址）路径
                            if (nv_entry && g_app_state.flash.isPacMergingNV)
                            {
                                bool mergenv = false;
                                std::string res;
                                std::cout << "Do you want to Merge NV partition(Y/n)?" << std::endl;
                                std::getline(std::cin, res);
                                mergenv = (res == "Y" || res == "y");
                                if (mergenv)
                                {
                                    uint64_t size = 0;
                                    TempFile NVpath = dump_flash_to_temp(io, base, 0, 0, step, 0, &size);
                                    if (NVpath.empty() || !size)
                                    {
                                        DEG_LOG(E,
                                                "Failed to read old NV from 0x%08x (PAC capacity 0x%x), skipping NV write.",
                                                base, f->size);
                                        continue;
                                    }
                                    if (!get_nvlist_xml(io, g_app_state.flash.pac_xmlPath.c_str()))
                                    {
                                        DEG_LOG(W, "NV merge: XML disables NV backup, writing NV unmerged");
                                    }
                                    else
                                    {
                                        size_t a_size = 0;
                                        size_t b_size = 0;
                                        size_t c_size = 0;
                                        uint8_t* a = loadfile(NVpath.c_str(), &a_size, 0);
                                        uint8_t* b = loadfile(file_path.c_str(), &b_size, 0);
                                        if (!a || !b)
                                        {
                                            DEG_LOG(W, "Failed to load NV image for merge, skipping NV write.");
                                            if (a) delete[] a;
                                            if (b) delete[] b;
                                            continue;
                                        }
                                        uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                                        if (!c || !merge_nv_rd(io, a, a_size, b, b_size, c,
                                                               a_size + b_size + MERGE_NV_SLACK, &c_size))
                                        {
                                            if (c) free(c);
                                            delete[] a;
                                            delete[] b;
                                            DEG_LOG(E, "RD-style NV merge failed, aborting");
                                            ERR_EXIT("RD-style NV merge failed");
                                        }
                                        send_buf(io, base, end_data, step, c, (unsigned)c_size);
                                        DEG_LOG(OP, "Sent 0x%x to 0x%x.", (unsigned)c_size, base);
                                        delete[] a;
                                        delete[] b;
                                        free(c);
                                        continue;
                                    }
                                }
                            }

                            size_t b_size = 0;
                            uint8_t* b = loadfile(file_path.c_str(), &b_size, 0);
                            if (!b)
                            {
                                DEG_LOG(E, "File %s does not exist.", file_path.c_str());
                                continue;
                            }
                            send_buf(io, base, end_data, step, b, (unsigned)b_size);
                            DEG_LOG(OP, "Sent 0x%x to 0x%x.", (unsigned)b_size, base);
                            delete[] b;
                        }

                        // RD: APR 在刷写结束后发送（需要至少一个 Flash 操作）。
                        if (g_app_state.flash.isPacWriteApr && rda_has_flash)
                        {
                            const std::string prd_apr = pac_plan::product_name(unpac, g_app_state.pacXml);
                            if (!prd_apr.empty() && g_app_state.pacXml.getProductApr(prd_apr) != 0)
                            {
                                if (g_app_state.flash.pacFilePath.empty())
                                {
                                    DEG_LOG(W, "APR: PAC file path unknown, skipped");
                                }
                                else if (!pac_generate::write_apr_info(io, g_app_state.flash.pacFilePath))
                                {
                                    DEG_LOG(W, "APR: writing PAC build time failed, continuing");
                                }
                            }
                        }
                    }
                }
                else
                {
                    DEG_LOG(E, "Partition table not available and not RDA.");
                    argc = 1;
                    continue;
                }
            }
            argc -= pac_arg_consumed;
            argv += pac_arg_consumed;
        }
        else if (!strcmp(str2[1], "part_table"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (!isCMethod)
            {
                if (argcount <= 2)
                {
                    DEG_LOG(W, "part_table FILE");
                    argc = 1;
                    continue;
                }
                if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
                if (!io->part_count)
                {
                    DEG_LOG(E, "Partition table not available");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                else
                {
                    DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);

                    // 创建文档与根节点
                    xmlDocPtr doc = xmlNewDoc(BAD_CAST"1.0");
                    if (!doc)
                    {
                        ERR_EXIT("Failed to create XML doc\n");
                    }

                    xmlNodePtr root = xmlNewNode(nullptr, BAD_CAST"Partitions");
                    if (!root)
                    {
                        xmlFreeDoc(doc);
                        ERR_EXIT("Failed to create root node\n");
                    }
                    xmlDocSetRootElement(doc, root);

                    // 添加所有分区节点
                    for (i = 0; i < io->part_count; i++)
                    {
                        DBG_LOG("%3d %36s %7lldMB\n", i + 1, io->ptable[i].name,
                                static_cast<long long>(io->ptable[i].size >> 20));

                        xmlNodePtr partitionNode =
                            xmlNewChild(root, nullptr, BAD_CAST"Partition", nullptr);
                        if (!partitionNode)
                        {
                            xmlFreeDoc(doc);
                            ERR_EXIT("Failed to create Partition node\n");
                        }

                        // id 属性
                        xmlNewProp(partitionNode, BAD_CAST"id",
                                   BAD_CAST io->ptable[i].name);

                        // size 属性
                        char sizeStr[32];
                        if (i + 1 == io->part_count)
                        {
                            std::snprintf(sizeStr, sizeof(sizeStr), "%s", "0xffffffff");
                        }
                        else
                        {
                            std::snprintf(sizeStr, sizeof(sizeStr), "%lld",
                                          static_cast<long long>(io->ptable[i].size >> 20));
                        }
                        xmlNewProp(partitionNode, BAD_CAST"size", BAD_CAST sizeStr);
                    }

                    // 保存到文件（UTF-8，带缩进）
                    int written = xmlSaveFormatFileEnc(str2[2], doc, "UTF-8", 1);
                    xmlFreeDoc(doc);

                    if (written < 0)
                    {
                        ERR_EXIT("Failed to save XML file\n");
                    }

                    DEG_LOG(I, "Partition table saved to %s", str2[2]);
                }
            }
            else
            {
                if (argcount <= 2)
                {
                    DEG_LOG(W, "part_table FILE");
                    argc = 1;
                    continue;
                }
                int c = io->part_count_c;
                if (!c)
                {
                    DEG_LOG(E, "Partition table not available");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                else
                {
                    DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);
                    // 保存原始 verbose 设置
                    int o = io->verbose;
                    io->verbose = -1;
                    // 创建文档与根节点
                    xmlDocPtr doc = xmlNewDoc(BAD_CAST"1.0");
                    if (!doc)
                    {
                        ERR_EXIT("Failed to create XML doc\n");
                    }

                    xmlNodePtr root = xmlNewNode(nullptr, BAD_CAST"Partitions");
                    if (!root)
                    {
                        xmlFreeDoc(doc);
                        ERR_EXIT("Failed to create root node\n");
                    }
                    xmlDocSetRootElement(doc, root);

                    // 添加所有分区节点
                    for (i = 0; i < io->part_count; i++)
                    {
                        DBG_LOG("%3d %36s %7lldMB\n", i + 1, io->ptable[i].name,
                                static_cast<long long>(io->ptable[i].size >> 20));

                        xmlNodePtr partitionNode =
                            xmlNewChild(root, nullptr, BAD_CAST"Partition", nullptr);
                        if (!partitionNode)
                        {
                            xmlFreeDoc(doc);
                            ERR_EXIT("Failed to create Partition node\n");
                        }

                        // id 属性
                        xmlNewProp(partitionNode, BAD_CAST"id",
                                   BAD_CAST io->ptable[i].name);

                        // size 属性
                        char sizeStr[32];
                        if (i + 1 == io->part_count)
                        {
                            std::snprintf(sizeStr, sizeof(sizeStr), "%s", "0xffffffff");
                        }
                        else
                        {
                            std::snprintf(sizeStr, sizeof(sizeStr), "%lld",
                                          static_cast<long long>(io->ptable[i].size >> 20));
                        }
                        xmlNewProp(partitionNode, BAD_CAST"size", BAD_CAST sizeStr);
                    }

                    // 保存到文件（UTF-8，带缩进）
                    int written = xmlSaveFormatFileEnc(str2[2], doc, "UTF-8", 1);
                    xmlFreeDoc(doc);

                    if (written < 0)
                    {
                        ERR_EXIT("Failed to save XML file\n");
                    }

                    // 恢复 verbose 设置
                    io->verbose = o;

                    DEG_LOG(I, "Partition table saved to %s", str2[2]);
                }
            }

            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "get_pgpt"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "get_pgpt FILE");
                argc = 1;
                continue;
            }
            if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
            if (!io->part_count)
            {
                DEG_LOG(E, "No original partition list found.");
                argc = 1;
                continue;
            }
            if (!g_app_state.flash.is_pgpt)
            {
                DEG_LOG(E, "Device is not support pgpt");
                argc = 1;
                continue;
            }
            uint64_t size = dump_partition(io, "user_partition", 0, 32 * 1024, str2[2], 4096);
            if (size != 32 * 1024) DEG_LOG(W, "Read size is not 32 * 1024");
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "get_sprdpart"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "get_sprdpart FILE");
                argc = 1;
                continue;
            }
            if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
            if (!io->part_count)
            {
                DEG_LOG(E, "No original partition list found.");
                argc = 1;
                continue;
            }
            if (g_app_state.flash.is_pgpt)
            {
                DEG_LOG(E, "Device is using pgpt, use 'get_pgpt' instead.");
                argc = 1;
                continue;
            }
            encode_msg_nocpy(io, BSL_CMD_READ_PARTITION, 0);
            send_msg(io);
            ret = recv_msg(io);
            if (!ret) ERR_EXIT("timeout reached\n");
            ret = recv_type(io);
            if (ret != BSL_REP_READ_PARTITION)
            {
                const char* name = get_bsl_enum_name(ret);
                DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
                argc = 1;
                continue;
            }
            uint64_t size = READ16_BE(io->raw_buf + 2);
            if (size % 0x4c)
            {
                DEG_LOG(I, "Not divisible by struct size (0x%04lx)", size);
                argc = 1;
                continue;
            }
            EnhancedFile fpkt = my_oxfopen_enhanced(str2[2], "wb");
            if (!fpkt) ERR_EXIT("fopen failed\n");
            fpkt.write(io->raw_buf + 4, 1, size);
            fpkt.close();
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "repartition"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* fn;
            if (argcount <= 2)
            {
                DEG_LOG(W, "repartition FILE");
                argc = 1;
                continue;
            }
            fn = str2[2];
            EnhancedFile fi = oxfopen_enhanced(fn, "r");
            if (!fi)
            {
                DEG_LOG(E, "File does not exist.");
                argc -= 2;
                argv += 2;
                continue;
            }
            fi.close();
            if (skip_confirm) repartition(io, str2[2]);
            else if (check_confirm("repartition")) repartition(io, str2[2]);
            if (isCMethod && io->Cptable && io->part_count)
            {
                delete[] io->Cptable;
                io->Cptable = nullptr;
                io->part_count_c = 0;
                isCMethod = 0;
                DEG_LOG(I, "Compatibility-method mode disabled.");
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "erase_part") || !strcmp(str2[1], "e"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* name = str2[2];
            if (argcount <= 2)
            {
                DEG_LOG(W, "erase_part part_name/part_id\n");
                argc = 1;
                continue;
            }
            if (!strcmp(name, "all"))
            {
                if (!check_confirm("erase all"))
                {
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                strcpy(gPartInfo.name, "all");
            }
            else
            {
                if (!skip_confirm)
                    if (!check_confirm("erase partition"))
                    {
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                get_partition_info(io, name, 0);
            }
            if (!gPartInfo.size)
            {
                DBG_LOG("part not exist\n");
                argc -= 2;
                argv += 2;
                continue;
            }
            erase_partition(io, gPartInfo.name, isCMethod);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "erase_all"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            if (!check_confirm("erase all"))
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            erase_partition(io, "all", isCMethod);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "e_readmem"))
        {
            if (isToolMode)
            {
                if (argcount <= 4) argc = 1;
                else
                {
                    argc -= 4;
                    argv += 4;
                }
                continue;
            }
            if (argcount <= 4)
            {
                DEG_LOG(W, "e_readmem addr length FILE\n");
                argc = 1;
                continue;
            }
            do_e_readmem(io, (uint32_t)strtoull(str2[2], NULL, 0), (uint32_t)strtoull(str2[3], NULL, 0),
                         str2[4], blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 4;
            argv += 4;
        }
        else if (!strcmp(str2[1], "e_bl"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "e_bl [BACKUP MISCDATA PATH]");
                argc = 1;
                continue;
            }
            DEG_LOG(
                W,
                "e_bl writes the encrypted \"VerifiedBoot-UNLOCK\" blob to miscdata@0x2000, may break the device, FULL backup is important, use with caution!");
            if (!check_confirm("I understand the risk and assume all responsibilities for 'e_bl' command."))
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            get_partition_info(io, "miscdata", 1);
            auto s = dump_partition(io, gPartInfo.name, 0, gPartInfo.size, str2[2],
                                    blk_size ? blk_size : DEFAULT_BLK_SIZE);
            if (!s)
            {
                DEG_LOG(E, "backup miscdata failed.");
                argc = 1;
                continue;
            }
            do_e_bl(io, 4096, isCMethod);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "e_rpmb_pagecount"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            do_e_rpmb_pagecount(io);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "e_rpmb_counter"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            do_e_rpmb_counter(io);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "e_rpmb_read"))
        {
            if (isToolMode)
            {
                if (argcount <= 4) argc = 1;
                else
                {
                    argc -= 4;
                    argv += 4;
                }
                continue;
            }
            if (argcount <= 4)
            {
                DEG_LOG(W, "e_rpmb_read page_start page_count FILE\n");
                argc = 1;
                continue;
            }
            do_e_rpmb_read(io, (uint32_t)strtoul(str2[2], NULL, 0), (uint32_t)strtoul(str2[3], NULL, 0),
                           str2[4], blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 4;
            argv += 4;
        }
        else if (!strcmp(str2[1], "e_rpmb_read_auto"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            warn_if_savepath_unset("e_rpmb_read_auto");
            do_e_rpmb_read_auto(io, blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "e_rpmb_write"))
        {
            if (isToolMode)
            {
                if (argcount <= 3) argc = 1;
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (argcount <= 3)
            {
                DEG_LOG(W, "e_rpmb_write page_start FILE\n");
                argc = 1;
                continue;
            }
            DEG_LOG(W, "e_rpmb_write overwrites RPMB pages, use with caution!");
            if (!skip_confirm && !check_confirm("write RPMB"))
            {
                argc -= 3;
                argv += 3;
                continue;
            }
            do_e_rpmb_write(io, (uint32_t)strtoul(str2[2], NULL, 0), str2[3],
                            blk_size ? blk_size : DEFAULT_BLK_SIZE);
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "e_efuse_read"))
        {
            if (isToolMode)
            {
                if (argcount <= 2) argc = 1;
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "e_efuse_read block_id\n");
                argc = 1;
                continue;
            }
            do_e_efuse_read(io, (uint32_t)strtoul(str2[2], NULL, 0));
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "e_pwn"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            if (!skip_confirm && !check_confirm("pwn trustos"))
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            if (selected_ab < 0) select_ab(io);
            do_e_pwn(io, selected_ab);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "e_checkpwn"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            if (selected_ab < 0) select_ab(io);
            do_e_checkpwn(io, selected_ab);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "g_w_force"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            int mode = atoi(str2[2]);
            if (mode < 0 || mode > 1)
            {
                DEG_LOG(W, "g_w_force {0,1}");
            }
            else
            {
                if (mode == 1 && Da_Info.dwStorageType == 0x101)
                {
                    DEG_LOG(E, "g_w_force is not allowed on NAND(UBI) devices");
                }
                else
                {
                    g_app_state.flash.g_w_force = mode;
                    DEG_LOG(I, "g_w_force is %d", g_app_state.flash.g_w_force);
                }
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "part_guid"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            GptIdentity id;
            if (gpt_capture_identity(io, id))
            {
                char s[40];
                gpt_format_guid(id.disk_guid, s, sizeof(s));
                DEG_LOG(I, "Disk GUID: %s", s);
                // 分区表来自 XML 时，设备里的分区 GUID 已与当前表不对应，只输出磁盘 GUID
                if (g_app_state.flash.ptable_from_xml)
                {
                    DEG_LOG(I, "(partition table loaded from XML; partition UUIDs omitted)");
                }
                else
                {
                    for (size_t i = 0; i < id.partitions.size(); ++i)
                    {
                        const GptPartitionIdentity& p = id.partitions[i];
                        char t[40], u[40];
                        gpt_format_guid(p.type_guid, t, sizeof(t));
                        gpt_format_guid(p.unique_guid, u, sizeof(u));
                        DEG_LOG(I, "[%zu] %s type=%s unique=%s lba=0x%llx-0x%llx",
                                i, p.name, t, u,
                                (unsigned long long)p.start_lba,
                                (unsigned long long)p.end_lba);
                    }
                }
            }
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "cptable"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;
                continue;
            }
            if (!io->part_count_c && !io->part_count)
            {
                io->Cptable = partition_list_d(io);
                if (io->Cptable) isCMethod = 1;
            }
            else
            {
                DEG_LOG(I, "Partition table already loaded");
            }
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "read_nand"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            encode_msg_nocpy(io, BSL_CMD_READ_FLASH_INFO, 0);
            send_msg(io);
            ret = recv_msg(io);
            if (ret)
            {
                ret = recv_type(io);
                const char* name = get_bsl_enum_name(ret);
                if (ret != BSL_REP_READ_FLASH_INFO) DEG_LOG(E, "unexpected response (%s : 0x%04x)\n", name, ret);
                else Da_Info.dwStorageType = 0x101;
                // need more samples to cover BSL_REP_READ_MCP_TYPE packet to nand_id/nand_info
                // for nand_id 0x15, packet is 00 9b 00 0c 00 00 00 00 00 02 00 00 00 00 08 00
            }
            if (Da_Info.dwStorageType == 0x101) DEG_LOG(I, "Device storage is nand");
            else DEG_LOG(I, "Device storage is not nand");
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "w") || !strcmp(str2[1], "write_part"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            const char* fn;
            EnhancedFile fi;
            const char* name = str2[2];
            if (argcount <= 3)
            {
                DEG_LOG(W, "w/write_part part_name/part_id FILE\n");
                argc = 1;
                continue;
            }
            fn = str2[3];
            fi = oxfopen_enhanced(fn, "r");
            if (!fi)
            {
                DEG_LOG(E, "File does not exist.\n");
                argc -= 3;
                argv += 3;
                continue;
            }
            fi.close();
            if (!skip_confirm)
                if (!check_confirm("write partition"))
                {
                    argc -= 3;
                    argv += 3;
                    continue;
                }
            get_partition_info(io, name, 0);
            if (!gPartInfo.size)
            {
                DEG_LOG(E, "Partition does not exist\n");
                argc -= 3;
                argv += 3;
                continue;
            }

            load_partition_unify(io, gPartInfo.name, fn, blk_size ? blk_size : DEFAULT_BLK_SIZE, isCMethod);
            argc -= 3;
            argv += 3;
        }
        else if (!strncmp(str2[1], "write_parts", 11))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "write_parts/write_parts_a/write_parts_b save_location\n");
                argc = 1;
                continue;
            }
            int force_ab = 0;
            if (!strcmp(str2[1], "write_parts_a")) force_ab = 1;
            else if (!strcmp(str2[1], "write_parts_b")) force_ab = 2;
            if (skip_confirm || check_confirm("write partitions"))
                load_partitions(
                    io, str2[2], blk_size ? blk_size : DEFAULT_BLK_SIZE, force_ab, isCMethod);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "w_force"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            const char* fn;
            const char* name = str2[2];
            if (argcount <= 3)
            {
                DEG_LOG(W, "w_force part_name/part_id FILE");
                argc = 1;
                continue;
            }
            if (Da_Info.dwStorageType == 0x101)
            {
                DEG_LOG(E, "w_force is not allowed on NAND(UBI) devices");
                argc -= 3;
                argv += 3;
                continue;
            }
            if (g_app_state.flash.g_w_force == 0)
            {
                DEG_LOG(E, "w_force is disabled for stability, use 'g_w_force 1' to enable it first");
                argc = 1;
                continue;
            }
            if (!isCMethod)
            {
                if (!io->part_count)
                {
                    DEG_LOG(E, "Partition table not available");
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                fn = str2[3];
                EnhancedFile fi = oxfopen_enhanced(fn, "r");
                if (!fi)
                {
                    DEG_LOG(E, "File does not exist.");
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                fi.close();
                get_partition_info(io, name, 0);
                if (!gPartInfo.size)
                {
                    DEG_LOG(E, "Partition does not exist");
                    argc -= 3;
                    argv += 3;
                    continue;
                }

                if (!strncmp(gPartInfo.name, "splloader", 9))
                {
                    DEG_LOG(E, "Partition 'splloader' can not be force-written!");
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                else if (isdigit(str2[2][0]))
                    load_partition_force(io, atoi(str2[2]) - 1, fn,
                                         blk_size ? blk_size : DEFAULT_BLK_SIZE, 0);
                else
                {
                    for (i = 0; i < io->part_count; i++)
                    {
                        if (!strcmp(gPartInfo.name, (*(io->ptable + i)).name))
                        {
                            load_partition_force(io, i, fn, blk_size ? blk_size : DEFAULT_BLK_SIZE, 0);
                            break;
                        }
                    }
                }
            }
            else if (io->part_count_c)
            {
                DEG_LOG(W, "compatibility-method mode detected,for security, recommended not to force write!");
                if (check_confirm("Force write partition") == 0)
                {
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                fn = str2[3];
                EnhancedFile fi = oxfopen_enhanced(fn, "r");
                if (!fi)
                {
                    DEG_LOG(E, "File does not exist.");
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                fi.close();
                get_partition_info(io, name, 0);
                if (!gPartInfo.size)
                {
                    DEG_LOG(E, "Partition does not exist");
                    argc -= 3;
                    argv += 3;
                    continue;
                }

                if (!strncmp(gPartInfo.name, "splloader", 9))
                {
                    DEG_LOG(E, "Partition 'splloader' can not be force-written!");
                    argc -= 3;
                    argv += 3;
                    continue;
                }
                else if (isdigit(str2[2][0]))
                    load_partition_force(io, atoi(str2[2]) - 1, fn,
                                         blk_size ? blk_size : DEFAULT_BLK_SIZE, 1);
                else
                {
                    for (i = 0; i < io->part_count_c; i++)
                        if (!strcmp(gPartInfo.name, (*(io->Cptable + i)).name))
                        {
                            load_partition_force(io, i, fn, blk_size ? blk_size : DEFAULT_BLK_SIZE, 1);
                            break;
                        }
                }
            }
            else
            {
                DEG_LOG(E, "Partition table not available");
            }
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "wof") || !strcmp(str2[1], "wov"))
        {
            if (isToolMode)
            {
                if (argcount <= 4)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 4;
                    argv += 4;
                }
                continue;
            }
            uint64_t offset;
            size_t length;
            uint8_t* src;
            const char* name = str2[2];
            if (argcount <= 4)
            {
                DEG_LOG(W, "wof part_name offset FILE\nwov part_name offset VALUE(max is 0xFFFFFFFF)");
                argc = 1;
                continue;
            }
            if (strstr(name, "fixnv") || strstr(name, "runtimenv") || strstr(name, "userdata"))
            {
                DEG_LOG(E, "Partitions 'fixnv_x', 'runtimenv', 'userdata' can not be written offsetly");
                argc -= 4;
                argv += 4;
                continue;
            }

            offset = str_to_size(str2[3]);
            if (!strcmp(str2[1], "wov"))
            {
                src = NEWN uint8_t[4];
                if (!src)
                {
                    DEG_LOG(E, "malloc failed");
                    argc -= 4;
                    argv += 4;
                    continue;
                }
                length = 4;
                *(uint32_t*)src = strtoul(str2[4], nullptr, 0);
            }
            else
            {
                const char* fn = str2[4];
                src = loadfile(fn, &length, 0);
                if (!src)
                {
                    DEG_LOG(E, "Open %s failed", fn);
                    argc -= 4;
                    argv += 4;
                    continue;
                }
            }
            w_mem_to_part_offset(io, name, (size_t)offset, src, length, blk_size ? blk_size : DEFAULT_BLK_SIZE,
                                 isCMethod);
            delete[](src);
            argc -= 4;
            argv += 4;
        }
        else if (!strcmp(str2[1], "mergenv-xml"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (argcount <= 3)
            {
                DEG_LOG(W, "mergenv-xml xml new_nv\n");
                argc = 1;
                continue;
            }
            get_partition_info(io, "nr_fixnv1", 1);
            if (!gPartInfo.size) get_partition_info(io, "l_fixnv1", 1);
            if (!gPartInfo.size)
            {
                DEG_LOG(E, "part not exist\n");
                argc -= 3;
                argv += 3;
                continue;
            }
            uint64_t size = 0;
            TempFile temp_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                        blk_size ? blk_size : DEFAULT_BLK_SIZE, &size);
            if (temp_path.empty() || !size)
            {
                DEG_LOG(E, "dump_partition_to_temp failed");
                argc = 1;
                continue;
            }
            if (get_nvlist_xml(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(temp_path.c_str(), &a_size, 0);
                uint8_t* b = loadfile(str2[3], &b_size, 0);
                if (a && b)
                {
                    uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                    merge_nv(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size);
                    load_merged_nv(io, gPartInfo.name, c, c_size, 4096);
                    free(c);
                }
                delete[](a);
                delete[](b);
            }
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "mergenv-xml-ex"))
        {
            if (argcount <= 5)
            {
                DEG_LOG(W, "mergenv-xml-ex xml old_nv new_nv FILE\n");
                argc = 1;
                continue;
            }
            if (get_nvlist_xml(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(str2[3], &a_size, 0);
                uint8_t* b = loadfile(str2[4], &b_size, 0);
                uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                merge_nv(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size);
                EnhancedFile fi = oxfopen_enhanced(str2[5], "wb");
                if (!fi) ERR_EXIT("fopen failed\n");
                if (fi.seek(0, SEEK_SET) != 0) ERR_EXIT("fseek failed\n");
                if (fi.write(c, 1, c_size) != c_size) ERR_EXIT("fwrite failed\n");
                fi.close();
                delete[](a);
                delete[](b);
                free(c);
            }
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "mergenv-cfg"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (argcount <= 3)
            {
                DEG_LOG(W, "mergenv-cfg cfg new_nv\n");
                argc = 1;
                continue;
            }
            get_partition_info(io, "nr_fixnv1", 1);
            if (!gPartInfo.size) get_partition_info(io, "l_fixnv1", 1);
            if (!gPartInfo.size)
            {
                DEG_LOG(E, "part not exist\n");
                argc -= 3;
                argv += 3;
                continue;
            }
            uint64_t size = 0;
            TempFile temp_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                        blk_size ? blk_size : DEFAULT_BLK_SIZE, &size);
            if (temp_path.empty() || !size)
            {
                DEG_LOG(E, "dump_partition_to_temp failed");
                argc = 1;
                continue;
            }
            if (get_nvlist_cfg(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(temp_path.c_str(), &a_size, 0);
                uint8_t* b = loadfile(str2[3], &b_size, 0);
                if (a && b)
                {
                    uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                    merge_nv(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size);
                    load_merged_nv(io, gPartInfo.name, c, c_size, 4096);
                    free(c);
                }
                delete[](a);
                delete[](b);
            }
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "mergenv-cfg-ex"))
        {
            if (argcount <= 5)
            {
                DEG_LOG(W, "mergenv-cfg-ex cfg old_nv new_nv FILE\n");
                argc = 1;
                continue;
            }
            if (get_nvlist_cfg(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(str2[3], &a_size, 0);
                uint8_t* b = loadfile(str2[4], &b_size, 0);
                uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                merge_nv(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size);
                EnhancedFile fi = oxfopen_enhanced(str2[5], "wb");
                if (!fi) ERR_EXIT("fopen failed\n");
                if (fi.seek(0, SEEK_SET) != 0) ERR_EXIT("fseek failed\n");
                if (fi.write(c, 1, c_size) != c_size) ERR_EXIT("fwrite failed\n");
                fi.close();
                delete[](a);
                delete[](b);
                free(c);
            }
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "mergenv-xml-rd"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (argcount <= 3)
            {
                DEG_LOG(W, "mergenv-xml xml new_nv\n");
                argc = 1;
                continue;
            }
            get_partition_info(io, "nr_fixnv1", 1);
            if (!gPartInfo.size) get_partition_info(io, "l_fixnv1", 1);
            if (!gPartInfo.size)
            {
                DEG_LOG(E, "part not exist\n");
                argc -= 3;
                argv += 3;
                continue;
            }
            uint64_t size = 0;
            TempFile temp_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                        blk_size ? blk_size : DEFAULT_BLK_SIZE, &size);
            if (temp_path.empty() || !size)
            {
                DEG_LOG(E, "dump_partition_to_temp failed");
                argc = 1;
                continue;
            }
            if (get_nvlist_xml(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(temp_path.c_str(), &a_size, 0);
                uint8_t* b = loadfile(str2[3], &b_size, 0);
                if (a && b)
                {
                    uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                    if (!merge_nv_rd(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size))
                    {
                        DEG_LOG(E, "RD-style NV merge failed, aborting");
                        ERR_EXIT("RD-style NV merge failed");
                    }
                    load_merged_nv(io, gPartInfo.name, c, c_size, 4096);
                    free(c);
                }
                delete[](a);
                delete[](b);
            }
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "mergenv-xml-ex-rd"))
        {
            if (argcount <= 5)
            {
                DEG_LOG(W, "mergenv-xml-ex xml old_nv new_nv FILE\n");
                argc = 1;
                continue;
            }
            if (get_nvlist_xml(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(str2[3], &a_size, 0);
                uint8_t* b = loadfile(str2[4], &b_size, 0);
                uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                if (!merge_nv_rd(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size))
                {
                    DEG_LOG(E, "RD-style NV merge failed, aborting");
                    ERR_EXIT("RD-style NV merge failed");
                }
                EnhancedFile fi = oxfopen_enhanced(str2[5], "wb");
                if (!fi) ERR_EXIT("fopen failed\n");
                if (fi.seek(0, SEEK_SET) != 0) ERR_EXIT("fseek failed\n");
                if (fi.write(c, 1, c_size) != c_size) ERR_EXIT("fwrite failed\n");
                fi.close();
                delete[](a);
                delete[](b);
                free(c);
            }
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "mergenv-cfg-rd"))
        {
            if (isToolMode)
            {
                if (argcount <= 3)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 3;
                    argv += 3;
                }
                continue;
            }
            if (argcount <= 3)
            {
                DEG_LOG(W, "mergenv-cfg cfg new_nv\n");
                argc = 1;
                continue;
            }
            get_partition_info(io, "nr_fixnv1", 1);
            if (!gPartInfo.size) get_partition_info(io, "l_fixnv1", 1);
            if (!gPartInfo.size)
            {
                DEG_LOG(E, "part not exist\n");
                argc -= 3;
                argv += 3;
                continue;
            }
            uint64_t size = 0;
            TempFile temp_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                        blk_size ? blk_size : DEFAULT_BLK_SIZE, &size);
            if (temp_path.empty() || !size)
            {
                DEG_LOG(E, "dump_partition_to_temp failed");
                argc = 1;
                continue;
            }
            if (get_nvlist_cfg(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(temp_path.c_str(), &a_size, 0);
                uint8_t* b = loadfile(str2[3], &b_size, 0);
                if (a && b)
                {
                    uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                    if (!merge_nv_rd(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size))
                    {
                        DEG_LOG(E, "RD-style NV merge failed, aborting");
                        ERR_EXIT("RD-style NV merge failed");
                    }
                    load_merged_nv(io, gPartInfo.name, c, c_size, 4096);
                    free(c);
                }
                delete[](a);
                delete[](b);
            }
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "mergenv-cfg-ex-rd"))
        {
            if (argcount <= 5)
            {
                DEG_LOG(W, "mergenv-cfg-ex cfg old_nv new_nv FILE\n");
                argc = 1;
                continue;
            }
            if (get_nvlist_cfg(io, str2[2]))
            {
                size_t a_size = 0, b_size = 0, c_size = 0;
                uint8_t* a = loadfile(str2[3], &a_size, 0);
                uint8_t* b = loadfile(str2[4], &b_size, 0);
                uint8_t* c = (uint8_t*)malloc(a_size + b_size + MERGE_NV_SLACK);
                if (!merge_nv_rd(io, a, a_size, b, b_size, c, a_size + b_size + MERGE_NV_SLACK, &c_size))
                {
                    DEG_LOG(E, "RD-style NV merge failed, aborting");
                    ERR_EXIT("RD-style NV merge failed");
                }
                EnhancedFile fi = oxfopen_enhanced(str2[5], "wb");
                if (!fi) ERR_EXIT("fopen failed\n");
                if (fi.seek(0, SEEK_SET) != 0) ERR_EXIT("fseek failed\n");
                if (fi.write(c, 1, c_size) != c_size) ERR_EXIT("fwrite failed\n");
                fi.close();
                delete[](a);
                delete[](b);
                free(c);
            }
            argc -= 5;
            argv += 5;
        }
        else if (!strcmp(str2[1], "blk_size") || !strcmp(str2[1], "bs"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(E, "blk_size byte\n\tmax is 65535");
                argc = 1;
                continue;
            }
            blk_size = strtol(str2[2], nullptr, 0);
            blk_size = blk_size < 0 ? 0 : blk_size > 0xf800 ? 0xf800 : ((blk_size + 0x7FF) & ~0x7FF);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "fblk_size") || !strcmp(str2[1], "fbs"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(E, "fblk_size [value]\n\tvalue unit: MB");
                argc = 1;
                continue;
            }
            fblk_size = strtoull(str2[2], nullptr, 0) * 1024 * 1024; // Not safe with `<<`
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "gen_tos"))
        {
            if (argcount <= 3)
            {
                DEG_LOG(E, "gen_tos [TRUSTOS IMAGE] [SAVE PATH]");
                argc = 1;
                continue;
            }
            TosPatcher patcher;
            int o = patcher.AvbFxxker(nullptr, str2[2], str2[3], true, false);
            if (!o)
            {
                DEG_LOG(I, "Patched image saved to %s.", str2[3]);
            }
            else DEG_LOG(E, "Failed.");
            argc -= 3;
            argv += 3;
        }
        else if (!strcmp(str2[1], "bsp_patch"))
        {
            if (argcount <= 4)
            {
                DEG_LOG(E, "bsp_patch [ORIG IMAGE SIGNED] [MODIFIED IMAGE] [SAVE PATH]");
                argc = 1;
                continue;
            }
            TosPatcher patcher;
            int o = patcher.AvbFxxker(str2[2], str2[3], str2[4], false, true);
            if (!o)
            {
                DEG_LOG(I, "Patched image saved to %s.", str2[4]);
            }
            else DEG_LOG(E, "Failed.");
            argc -= 4;
            argv += 4;
        }
        else if (!strcmp(str2[1], "dis_avb_tos"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "dis_avb_tos [BACKUP FILE]");
                argc = 1;
                continue;
            }
            DEG_LOG(
                W,
                "This operation may brick your device, and not all devices support this, if your device is broken, flash backup trustos image, if still not work, flash back all partitions");
            DEG_LOG(W, "Please make a FULL backup for your device before execute this command.");
            if (check_confirm("I understand the risk and assume all responsibilities for 'dis_avb_tos' command."))
            {
                TosPatcher patcher;
                get_partition_info(io, "trustos", 1);
                if (!gPartInfo.size)
                {
                    DEG_LOG(E, "Trustos not found!");
                    argc = 1;
                    continue;
                }
                // 备份到用户指定的文件
                dump_partition(io, gPartInfo.name, 0, gPartInfo.size, str2[2],
                               blk_size ? blk_size : DEFAULT_BLK_SIZE);
                if (isCancel)
                {
                    argc = 1;
                    continue;
                }

                uint64_t t_size = 0, s_size = 0;
                TempFile t_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                         blk_size ? blk_size : DEFAULT_BLK_SIZE, &t_size);
                if (t_path.empty() || !t_size)
                {
                    DEG_LOG(E, "dump trustos to temp failed.");
                    argc = 1;
                    continue;
                }
                get_partition_info(io, "sml", 1);
                if (!gPartInfo.size)
                {
                    DEG_LOG(E, "No sml partition found!");
                    argc = 1;
                    continue;
                }
                TempFile s_path = dump_partition_to_temp(io, gPartInfo.name, 0, gPartInfo.size,
                                                         blk_size ? blk_size : DEFAULT_BLK_SIZE, &s_size);
                if (s_path.empty() || !s_size)
                {
                    DEG_LOG(E, "dump sml to temp failed.");
                    argc = 1;
                    continue;
                }
                TempFile save_path(make_temp_file_path("tos_noavb"));
                if (save_path.empty())
                {
                    DEG_LOG(E, "create temp output failed.");
                    argc = 1;
                    continue;
                }
                int o = patcher.AvbFxxker(s_path.c_str(), t_path.c_str(), save_path.c_str(), true, true);
                if (!o)
                {
                    get_partition_info(io, "trustos", 1);
                    load_partition_unify(io, gPartInfo.name, save_path.c_str(),
                                         blk_size ? blk_size : DEFAULT_BLK_SIZE, isCMethod);
                    DEG_LOG(I, "Done, backup trustos image %s", str2[2]);
                }
                else
                {
                    DEG_LOG(E, "Failed.");
                }
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "verity"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "verity {0,1}");
                argc = 1;
                continue;
            }
            if (atoi(str2[2])) dm_enable(io, blk_size ? blk_size : DEFAULT_BLK_SIZE, isCMethod);
            else
            {
                DEG_LOG(W, "This operation may brick your device, if you want to restore, use `verity 1` command");
                if (check_confirm("I understand the risk and assume all responsibilities for 'verity 0' command") == 0)
                {
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                if (!io->part_count)
                {
                    DEG_LOG(W, "Disable dm-verity needs a valid partition table or a write-verification-disabled FDL2");
                    if (!skip_confirm)
                        if (!check_confirm("disable dm-verity"))
                        {
                            argc -= 2;
                            argv += 2;
                            continue;
                        }
                }
                dm_disable(io, blk_size ? blk_size : DEFAULT_BLK_SIZE, isCMethod);
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "set_active"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "set_active {a,b}");
                argc = 1;
                continue;
            }
            if (selected_ab < 0) select_ab(io);
            set_active(io, str2[2], isCMethod);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "add_part"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "add_part part_name");
                argc = 1;
                continue;
            }
            if (isCMethod)
            {
                const char* name = str2[2];
                int n = io->part_count_c + 1;
                if (check_partition(io, name, 0))
                {
                    long long size = check_partition(io, name, 1);
                    if (!size)
                    {
                        DEG_LOG(E, "Can not get partition size");
                        argc -= 2;
                        argv += 2;
                        continue;
                    }
                    else
                    {
                        add_partition(io, name, size);
                    }
                }
                else
                {
                    DEG_LOG(E, "Partition does not exist");
                }
            }
            else
            {
                DEG_LOG(E, "`add_part` command only supported in compatibility-method mode.");
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "scan_partition"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "scan_partition [PARTITION_XML_FILE]");
                argc = 1;
                continue;
            }
            uint8_t* buf = io->temp_buf;
            scan_xml_partitions(io, str2[2], buf, 0xffff);
            // 表来自 XML：分区 GUID 已不对应设备实际表项
            g_app_state.flash.ptable_from_xml = true;
            for (int i = 0; i < io->part_count; i++)
            {
                if (strcmp(io->ptable[i].name, "userdata") == 0)
                {
                    io->ptable[i].size = check_partition(io, "userdata", 1);
                    break;
                }
            }
            if (isCMethod)
            {
                delete[] io->Cptable;
                io->Cptable = nullptr;
                io->part_count_c = 0;
                isCMethod = 0;
                DEG_LOG(I, "Compatibility-method mode disabled.");
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "p") || !strcmp(str2[1], "print"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            if (io->part_count)
            {
                DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);
                for (i = 0; i < io->part_count; i++)
                {
                    DBG_LOG("%3d %36s %7lldMB\n", i + 1, (*(io->ptable + i)).name, ((*(io->ptable + i)).size >> 20));
                }
            }
            else if (io->part_count_c)
            {
                DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);
                for (i = 0; i < io->part_count_c; i++)
                {
                    DBG_LOG("%3d %36s %7lldMB\n", i + 1, (*(io->Cptable + i)).name, ((*(io->Cptable + i)).size >> 20));
                }
            }

            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "pactime"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            read_pactime(io);
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "status"))
        {
            if (fdl2_executed > 0)
            {
                if (g_app_state.device.device_mode == SPRD3)
                {
                    DEG_LOG(I, "Device status: FDL2/SPRD3");
                }
                else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: FDL2/SPRD4(AutoD)");
                else DEG_LOG(I, "Device status: FDL2/Unknown");
            }
            else if (fdl1_loaded > 0)
            {
                if (g_app_state.device.device_mode == SPRD3)
                {
                    DEG_LOG(I, "Device status: FDL1/SPRD3");
                }
                else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: FDL1/SPRD4(AutoD)");
                else DEG_LOG(I, "Device status: FDL1/Unknown");
            }
            else if (g_app_state.device.device_stage == BROM)
            {
                if (g_app_state.device.device_mode == SPRD3)
                {
                    DEG_LOG(I, "Device status: BROM/SPRD3");
                }
                else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: BROM/SPRD4(AutoD)");
                else DEG_LOG(I, "Device status: BROM/Unknown");
            }
            else
            {
                if (g_app_state.device.device_mode == SPRD3) DEG_LOG(I, "Device status: Unknown/SPRD3");
                else if (g_app_state.device.device_mode == SPRD4) DEG_LOG(I, "Device status: Unknown/SPRD4(AutoD)");
                else DEG_LOG(I, "Device status: Unknown/Unknown");
            }
            DEG_LOG(I, "CMethod: %d", isCMethod);
            DEG_LOG(I, "rawdata: %u", (unsigned)Da_Info.bSupportRawData);
            DEG_LOG(I, "storage: ");
            if (Da_Info.dwStorageType == 0x101) DEG_LOG(I, "Nand");
            else if (Da_Info.dwStorageType == 0x102) DEG_LOG(I, "Emmc");
            else if (Da_Info.dwStorageType == 0x103) DEG_LOG(I, "Ufs");
            else DEG_LOG(I, "Unknown");
            DEG_LOG(I, "Slot: ");
            if (g_app_state.flash.selected_ab == 1) DEG_LOG(I, "A");
            else if (g_app_state.flash.selected_ab == 2) DEG_LOG(I, "B");
            else DEG_LOG(I, "Not VAB");
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "firstmode"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "firstmode mode_id");
                argc = 1;
                continue;
            }
            uint8_t* modebuf = NEWN uint8_t[4];
            if (!modebuf) ERR_EXIT("malloc failed\n");
            uint32_t mode = strtol(str2[2], nullptr, 0) + 0x53464D00;
            memcpy(modebuf, &mode, 4);
            w_mem_to_part_offset(io, "miscdata", 0x2420, modebuf, 4, 0x1000, isCMethod);
            delete[](modebuf);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "skip_confirm"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "skip_confirm {0,1}");
                argc = 1;
                continue;
            }
            skip_confirm = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "rawdata"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "rawdata {0,1,2}");
                argc = 1;
                continue;
            }
            Da_Info.bSupportRawData = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "slot"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "slot {0,1,2}");
                argc = 1;
                continue;
            }
            g_app_state.flash.selected_ab = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "chip_uid"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            encode_msg_nocpy(io, BSL_CMD_READ_CHIP_UID, 0);
            send_msg(io);
            ret = recv_msg(io);
            if (!ret) ERR_EXIT("timeout reached\n");
            if ((ret = recv_type(io)) != BSL_REP_READ_CHIP_UID)
            {
                const char* name = get_bsl_enum_name(ret);
                DEG_LOG(E, "unexpected response (%s : 0x%04x)\n", name, ret);
                argc -= 1;
                argv += 1;
                continue;
            }
            DBG_LOG("Response: chip_uid:");
            print_string(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
            argc -= 1;
            argv += 1;
        }
        else if (!strcmp(str2[1], "transcode"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            const char* se = str2[2];
            if (strcmp(se, "1") == 0)
            {
                unsigned a, f;
                if (argcount <= 2)
                {
                    DEG_LOG(W, "transcode {0,1}");
                    argc = 1;
                    continue;
                }
                a = atoi(str2[2]);
                if (a >> 1)
                {
                    DEG_LOG(E, "transcode {0,1}");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                f = (io->flags & ~FLAGS_TRANSCODE);
                io->flags = f | (a ? FLAGS_TRANSCODE : 0);
            }
            else if (strcmp(se, "0") == 0)
            {
                unsigned a;
                if (argcount <= 2)
                {
                    DEG_LOG(E, "transcode {0,1}");
                    argc = 1;
                    continue;
                }
                a = atoi(str2[2]);
                if (a >> 1)
                {
                    DEG_LOG(E, "transcode {0,1}");
                    argc -= 2;
                    argv += 2;
                    continue;
                }
                encode_msg_nocpy(io, BSL_CMD_DISABLE_TRANSCODE, 0);
                if (!send_and_check(io)) io->flags &= ~FLAGS_TRANSCODE;
            }
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "keep_charge"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "keep_charge {0,1}");
                argc = 1;
                continue;
            }
            keep_charge = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "timeout"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "timeout [time]\n\ttime unit: ms");
                argc = 1;
                continue;
            }
            io->timeout = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strncmp(str2[1], "pwnexec", 7))
        {
            int with_file = strcmp(str2[1], "pwnexec");
            int consumed = 2;
            const char* platform = nullptr;
            const char* fn = nullptr;

            if (isToolMode)
            {
                argc = 1;
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "pwnexec [9360|9632]\npwnexecd [9360|9632] FILE");
                argc = 1;
                continue;
            }
            platform = str2[2];
            if (with_file)
            {
                if (argcount <= 3)
                {
                    DEG_LOG(W, "pwnexecd [9360|9632] FILE");
                    argc = 1;
                    continue;
                }
                fn = str2[3];
                consumed = 3;
            }
            if (fdl2_executed > 0)
            {
                DEG_LOG(W, "FDL2 is already executed, skipped.");
                argc -= consumed;
                argv += consumed;
                continue;
            }
            if (fdl1_loaded <= 0)
            {
                DEG_LOG(W, "pwnexec needs FDL1 loaded first.");
                argc -= consumed;
                argv += consumed;
                continue;
            }
            if (jack_fdl1(io, fn, platform))
            {
                pwnexec_ack = 1;
                DEG_LOG(OP, "pwnexec: executing FDL1");
                argc -= consumed;
                argv += consumed;
                exec_fdl1_to_fdl2(io);
            }
            else
            {
                argc -= consumed;
                argv += consumed;
            }
        }
        else if (!strcmp(str2[1], "send_end_data"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(E, "send_end_data {0,1}");
                argc = 1;
                continue;
            }
            end_data = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "reset"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            if (!fdl1_loaded)
            {
                DEG_LOG(W, "FDL does not executed.");
                argc -= 1;
                argv += 1;
                continue;
            }
            encode_msg_nocpy(io, BSL_CMD_NORMAL_RESET, 0);
            if (!send_and_check(io)) break;
        }
        else if (!strcmp(str2[1], "reboot-recovery"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            if (!fdl1_loaded)
            {
                DEG_LOG(W, "FDL does not executed.");
                argc -= 1;
                argv += 1;
                continue;
            }
            char* miscbuf = NEWN char[0x800];
            if (!miscbuf) ERR_EXIT("malloc failed\n");
            memset(miscbuf, 0, 0x800);
            strcpy(miscbuf, "boot-recovery");
            w_mem_to_part_offset(io, "misc", 0, (uint8_t*)miscbuf, 0x800, 0x1000, isCMethod);
            delete[](miscbuf);
            encode_msg_nocpy(io, BSL_CMD_NORMAL_RESET, 0);
            if (!send_and_check(io)) break;
        }
        else if (!strcmp(str2[1], "reboot-fastboot"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            if (!fdl1_loaded)
            {
                DEG_LOG(W, "FDL does not executed.");
                argc -= 1;
                argv += 1;
                continue;
            }
            char* miscbuf = NEWN char[0x800];
            if (!miscbuf) ERR_EXIT("malloc failed\n");
            memset(miscbuf, 0, 0x800);
            strcpy(miscbuf, "boot-recovery");
            strcpy(miscbuf + 0x40, "recovery\n--fastboot\n");
            w_mem_to_part_offset(io, "misc", 0, (uint8_t*)miscbuf, 0x800, 0x1000, isCMethod);
            delete[](miscbuf);
            encode_msg_nocpy(io, BSL_CMD_NORMAL_RESET, 0);
            if (!send_and_check(io)) break;
        }
        else if (!strcmp(str2[1], "poweroff"))
        {
            if (isToolMode)
            {
                argc -= 1;
                argv += 1;

                continue;
            }
            if (!fdl1_loaded)
            {
                DEG_LOG(W, "FDL does not executed.");
                argc -= 1;
                argv += 1;
                continue;
            }
            encode_msg_nocpy(io, BSL_CMD_POWER_OFF, 0);
            if (!send_and_check(io)) break;
        }
        else if (!strcmp(str2[1], "verbose"))
        {
            if (isToolMode)
            {
                if (argcount <= 2)
                {
                    argc = 1;
                }
                else
                {
                    argc -= 2;
                    argv += 2;
                }
                continue;
            }
            if (argcount <= 2)
            {
                DEG_LOG(W, "verbose {0,1,2}");
                argc = 1;
                continue;
            }
            io->verbose = atoi(str2[2]);
            argc -= 2;
            argv += 2;
        }
        else if (!strcmp(str2[1], "exit"))
        {
            if (isToolMode)
            {
                break;
            }
            else
            {
                DEG_LOG(E, "Non-tool mode does not support `exit` command, use `poweroff`, `reset`, etc. instead.");
                argc -= 1;
                argv += 1;
                continue;
            }
        }
        else if (!strcmp(str2[1], "help"))
        {
            print_help();
            argc = 1;
        }
        else if (strlen(str2[1]))
        {
            DEG_LOG(E, "Unknown command: %s, use `help` to see available commands.", str2[1]);
            argc = 1;
        }
        // str2 现在指向 tokens / str2_ptrs（本轮的局部 vector），随作用域自动释放
        if (!isToolMode && is_device_unattached_and_log(io))
        {
            break;
        }
    }
    spdio_free(io);
    return 0;
}
#endif
