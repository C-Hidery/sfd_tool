/*
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SFDTool Copyright (C) 2026 Ryan Crepa
 */
#include "common.h"
#include "ui/layout/bottom_bar.h"
#include "pages/page_pac_flash.h"
#include <functional>

#include "i18n.h"
#if defined(__linux__) || defined(__APPLE__)
#include <sys/stat.h>
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <strings.h>
#endif
#include <algorithm>
#include <cmath>
#include <vector>
#include <string>
#include <cctype>
#include "core/logging.h"
#include "core/app_state.h"
#include "core/aes128.h"
#include <cstring>
#include <cctype>

int my_strnicmp(const char* s1, const char* s2, size_t len)
{
#ifdef _WIN32
    return _strnicmp(s1, s2, len);
#else
    return strncasecmp(s1, s2, len);
#endif
}

int my_stricmp(const char* s1, const char* s2)
{
#ifdef _WIN32
    return _stricmp(s1, s2);
#else
    return strcasecmp(s1, s2);
#endif
}

// 跨平台的不区分大小写子串查找
char* my_stristr(const char* haystack, const char* needle)
{
    if (!*needle) return (char*)haystack;

    size_t haystack_len = strlen(haystack);
    size_t needle_len = strlen(needle);

    if (haystack_len < needle_len) return NULL;

    const char* end = haystack + haystack_len - needle_len;

    for (const char* p = haystack; p <= end; ++p)
    {
        if (my_strnicmp(p, needle, needle_len) == 0)
        {
            return (char*)p;
        }
    }
    return NULL;
}

int isCancel = 0;
bool isHelperInit = false;
GtkWidgetHelper helper;
bool Err_Showed = false;
AppState g_app_state; // 全局应用状态实例
static std::string g_progress_desc;
int fdl1_loaded = 0;
int fdl2_executed = 0;
int blk_size = 0;
// common.cpp 添加以下定义（确保只定义一次）
const char* o_exception = nullptr;
int init_stage = -1;
int no_fdl_mode = 0;
int isKickMode = 0;
int conn_wait = 30 * REOPEN_FREQ;
int stage = -1;
int waitFDL1 = -1;
int keep_charge = 1;
int end_data = 0;
int highspeed = 0;
unsigned exec_addr = 0;
uint32_t baudrate = 0;
int nand_id = DEFAULT_NAND_ID;
int nand_info[3] = {0};
int ret;
int bootmode = -1;
int at = 0;
int autoFDL1Suc = 0;
char mode_str[256] = {0};
std::string fdl1_path_json;
std::string fdl2_path_json;
uint32_t fdl1_addr_json = 0;
uint32_t fdl2_addr_json = 0;
int async = 1;

// FDL1 image cached by the CLI (when sent to 0x65008000), used by `pwnexec`.
uint8_t* g_fdl1_img = nullptr;
size_t g_fdl1_img_size = 0;

#if USE_LIBUSB
libusb_device** ports = nullptr;
#else
DWORD* ports = nullptr;
#endif
uint64_t g_spl_size;
int g_default_blk_size = 0;
uint64_t fblk_size = 0;
int& m_bOpened = g_app_state.device.m_bOpened;
#ifndef _WIN32
void check_root_permission(GtkWidgetHelper& helper)
{
    if (geteuid() != 0)
    {
        // not root
        showWarningDialogSyncInThread(
            GTK_WINDOW(helper.getWidget("main_window")), _(_(_("Warning"))), _(
                "You are running this tool without root permission!\nIt may cause device connecting issue without device rule(80-spd.rules)."));
    }
}
#endif
#ifdef _MSC_VER
void usleep(unsigned int us)
{
    Sleep(us / 1000);
}
#endif
#if defined(__APPLE__)
bool g_is_macos_bundle = false;
#endif

DA_INFO_T Da_Info;
partition_t gPartInfo;
bool isUseCptable = false;


int check_confirm(const char* name)
{
    if (isHelperInit) return 1;
    char c;
    DEG_LOG(OP, "Answer \"y\" to confirm the \"%s\" command: ", name);
    fflush(stdout);
    if (scanf(" %c", &c) != 1) return 0;
    while (getchar() != '\n');
    if (tolower(c) == 'y') return 1;
    return 0;
}

uint8_t* loadfile(const char* fn, size_t* num, size_t extra)
{
    size_t n = 0, j = 0;
    uint8_t* buf = nullptr;
    EnhancedFile fi = oxfopen_enhanced(fn, "rb");
    if (fi)
    {
        if (fi.seek(0, SEEK_END) == 0)
        {
            long n_long = fi.tell();
            if (n_long > 0)
            {
                n = static_cast<size_t>(n_long);
                if (n <= SIZE_MAX - extra)
                {
                    fi.rewind();
                    buf = NEWN uint8_t[n + extra];
                    if (buf)
                    {
                        j = fi.read(buf, 1, n);
                    }
                }
            }
        }
    }
    if (num) *num = j;
    return buf;
}

void send_buf(spdio_t* io,
              uint32_t start_addr, int end_data,
              unsigned step, uint8_t* mem, unsigned size)
{
    uint32_t i, n;
    uint32_t* data = (uint32_t*)io->temp_buf;
    WRITE32_BE(data, start_addr);
    WRITE32_BE(data + 1, size);

    encode_msg_nocpy(io, BSL_CMD_START_DATA, 4 * 2);
    if (send_and_check(io)) return;
    for (i = 0; i < size; i += n)
    {
        n = size - i;
        // n = spd_transcode_max(mem + i, size - i, 2048 - 2 - 6);
        if (n > step) n = step;
        encode_msg(io, BSL_CMD_MIDST_DATA, mem + i, n);
        send_msg(io);
        int ret = recv_msg(io);
        if (ret)
        {
            if ((ret = recv_type(io)) != BSL_REP_ACK)
                {
                    const char* type = get_bsl_enum_name(ret);
                    DEG_LOG(E, "unexpected response (%s : 0x%04x)\n", type, ret);
                }
        }
        else if (i + n == size) return;
        else ERR_EXIT("timeout reached\n");
    }
    if (end_data)
    {
        encode_msg_nocpy(io, BSL_CMD_END_DATA, 0);
        send_and_check(io);
    }
}

size_t send_file(spdio_t* io, const char* fn,
                 uint32_t start_addr, int end_data, unsigned step,
                 unsigned src_offs, unsigned src_size)
{
    uint8_t* mem;
    size_t size = 0;
    mem = loadfile(fn, &size, 0);
    if (!mem) ERR_EXIT("load file(\"%s\") failed\n", fn);
    if ((uint64_t)size >> 32) ERR_EXIT("file too big\n");
    if (size < src_offs) ERR_EXIT("required offset larger than file size\n");
    size -= src_offs;
    if (src_size)
    {
        if (size < src_size) DEG_LOG(W, "required size larger than file size");
        else size = src_size;
    }
    send_buf(io, start_addr, end_data, step, mem + src_offs, size);
    delete[](mem);
    DEG_LOG(OP, "Sent %s to 0x%x", fn, start_addr);
    return size;
}

int GetStage()
{
    if (fdl2_executed > 0) return FDL2;
    else if (fdl1_loaded > 0) return FDL1;
    else return BROM;
}

unsigned read_flash(spdio_t* io,
                    uint32_t addr, uint32_t start, uint32_t len,
                    uint8_t* mem, EnhancedFile* fo, unsigned step)
{
    uint32_t n, offset, nread;
    int ret;

    for (offset = start; offset < start + len;)
    {
        uint32_t data[3];
        n = start + len - offset;
        if (n > step) n = step;

        WRITE32_BE(data, addr);
        WRITE32_BE(data + 1, n);
        WRITE32_BE(data + 2, offset);

        encode_msg(io, BSL_CMD_READ_FLASH, data, 4 * 3);
        send_msg(io);
        ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = recv_type(io)) != BSL_REP_READ_FLASH)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            break;
        }
        nread = READ16_BE(io->raw_buf + 2);
        if (n < nread)
            ERR_EXIT("unexpected length\n");
        if (mem)
        {
            memcpy(mem, io->raw_buf + 4, nread);
            mem += nread;
        }
        if (fo && fo->write(io->raw_buf + 4, 1, nread) != nread)
        {
            ERR_EXIT("fwrite(dump) failed\n");
        }
        offset += nread;
        if (n != nread) break;
    }
    return offset - start;
}

unsigned dump_flash(spdio_t* io,
                    uint32_t addr, uint32_t start, uint32_t len,
                    const char* fn, unsigned step, int mode)
{
    uint32_t nread = 0;
    uint32_t log_len = len;
    EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
    if (!fo) ERR_EXIT("fopen(dump) failed, please check if program has permission to write file in current dir.\n");

    if (mode == 1)
    {
        uint8_t buf[0x34];
        len = sizeof(buf);
        nread = read_flash(io, addr, start, len, buf, &fo, step);
        if (nread != len)
            ERR_EXIT("can't read DHTB header\n");
        // "DHTB" -> "BTHD", Boot Header
        if (READ32_LE(buf) != 0x42544844 || READ32_LE(buf + 4) != 1)
            ERR_EXIT("unexpected DHTB header\n");
        len = READ32_LE(buf + 0x30);
        if (len >> 31) ERR_EXIT("unexpected DHTB size (0x%x)\n", len);
        len += 0x200;
        log_len = len;
    }
    else if (len == 0)
        len = 0x10000000;

    nread += read_flash(io, addr, start + nread, len - nread, NULL, &fo, step);
    if (mode == 1 && len == nread)
        do
        {
            // read DHTB signature
            uint8_t buf[0x60];
            uint32_t nread2, nread1;
            nread2 = read_flash(io, addr, start + nread, 0x60, buf, NULL, step);
            // can be unsigned
            if (nread2 != 0x60) break;
            if (!READ32_LE(buf + 0x10)) break; // all zeros
            if (!~READ32_LE(buf + 0x10)) break; // all ones

            if (fo.write(buf, 1, nread2) != nread2)
                ERR_EXIT("fwrite(dump) failed\n");

            nread1 = nread;
            len = nread += nread2;
            if (READ32_LE(buf + 0x10) != (int)nread1 - 0x200 || // data size
                READ32_LE(buf + 0x18) != 0x200 || // data offset
                READ32_LE(buf + 0x20) >> 12 || // sign data size (0x254, 0x234)
                READ32_LE(buf + 0x28) != (int)nread1 + 0x60)
            {
                // sign data offset
                DEG_LOG(E, "unexpected DHTB signature\n");
                break;
            }
            len += nread2 = READ32_LE(buf + 0x20);
            nread += read_flash(io, addr, start + nread, nread2, NULL, &fo, step);
        }
        while (0);
    DEG_LOG(I, "Read flash successfully: 0x%08x+0x%x, target: 0x%x, read: 0x%x\n", addr, start, log_len, nread);
    return nread;
}

TempFile dump_flash_to_temp(spdio_t* io,
                            uint32_t addr, uint32_t start, uint32_t len,
                            unsigned step, int mode,
                            uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    // 内容写入系统临时文件；返回 RAII 句柄，离开作用域即删除。
    std::string path = make_temp_file_path(mode == 1 ? "dhtb" : "flash");
    if (path.empty())
    {
        DEG_LOG(E, "dump_flash_to_temp: cannot create temp path");
        return TempFile{};
    }
    unsigned got = dump_flash(io, addr, start, len, path.c_str(), step, mode);
    if (out_size) *out_size = got;
    if (!got)
    {
        remove_file(path); // 失败时不能泄漏已创建的临时文件
        return TempFile{};
    }
    return TempFile(std::move(path));
}

unsigned dump_mem(spdio_t* io,
                  uint32_t start, uint32_t len, const char* fn, unsigned step)
{
    uint32_t n, offset, nread;
    int ret;
    EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
    if (!fo) ERR_EXIT("fopen(dump) failed, please check if program has permission to write file in current dir.\n");

    for (offset = start; offset < start + len;)
    {
        uint32_t* data = (uint32_t*)io->temp_buf;
        n = start + len - offset;
        if (n > step) n = step;

        WRITE32_BE(data, offset);
        WRITE32_BE(data + 1, n);
        WRITE32_BE(data + 2, 0); // unused

        encode_msg_nocpy(io, BSL_CMD_READ_FLASH, 12);
        send_msg(io);
        ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = recv_type(io)) != BSL_REP_READ_FLASH)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            break;
        }
        nread = READ16_BE(io->raw_buf + 2);
        if (n < nread)
            ERR_EXIT("unexpected length\n");
        if (fo.write(io->raw_buf + 4, 1, nread) != nread)
            ERR_EXIT("fwrite(dump) failed\n");
        offset += nread;
        if (n != nread) break;
    }
    DEG_LOG(I, "Read mem successfully: 0x%08x, target: 0x%x, read: 0x%x", start, len, offset - start);
    return offset;
}

int copy_to_wstr(uint16_t* d, size_t n, const char* s)
{
    size_t i;
    int a = -1;
    for (i = 0; a && i < n; i++)
    {
        a = s[i];
        WRITE16_LE(d + i, a);
    }
    return a;
}

int copy_from_wstr(char* d, size_t n, const uint16_t* s)
{
    size_t i;
    int a = -1;
    for (i = 0; a && i < n; i++)
    {
        d[i] = a = s[i];
        if (a >> 8) break;
    }
    return a;
}

void select_partition(spdio_t* io, const char* name,
                      uint64_t size, int mode64, int cmd)
{
    uint32_t t32;
    uint64_t n64;
    struct pkt
    {
        uint16_t name[36];
        uint32_t size, size_hi;
        uint64_t dummy;
    } * pkt_ptr;
    int ret;
    pkt_ptr = (struct pkt*)io->temp_buf;
    ret = copy_to_wstr(pkt_ptr->name, 36, name);
    if (ret) ERR_EXIT("name too long\n");
    n64 = size;
    WRITE32_LE(&pkt_ptr->size, n64);
    if (mode64)
    {
        t32 = n64 >> 32;
        WRITE32_LE(&pkt_ptr->size_hi, t32);
    }

    encode_msg_nocpy(io, cmd, 72 + (mode64 ? 16 : 4));
}

#if !_WIN32
unsigned long long GetTickCount64()
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1000 + now.tv_nsec / 1000000;
}
#endif

#define PROGRESS_BAR_WIDTH 40

std::string format_remaining_time(double remaining_seconds)
{
    if (!std::isfinite(remaining_seconds) || remaining_seconds < 0.0)
    {
        return "--:--";
    }

    // Round up so a running operation never shows 00:00 while work is left.
    unsigned long long total_seconds =
        (unsigned long long)std::ceil(remaining_seconds);
    unsigned long long hours = total_seconds / 3600ULL;
    unsigned long long minutes = (total_seconds / 60ULL) % 60ULL;
    unsigned long long seconds = total_seconds % 60ULL;

    char text[32];
    if (hours > 0)
    {
        snprintf(text, sizeof(text), "%llu:%02llu:%02llu", hours, minutes, seconds);
    }
    else
    {
        snprintf(text, sizeof(text), "%02llu:%02llu", minutes, seconds);
    }
    return std::string(text);
}

struct UiProgressData
{
    double percent;
    uint64_t done;
    double speed_mb_s;
    double remaining_seconds;
};

void print_progress_bar(spdio_t* io, uint64_t done, uint64_t total, unsigned long long time0)
{
    unsigned long long time = GetTickCount64();

    if (isCancel)
    {
        return;
    }

    // 计算进度百分比（0.0 ~ 1.0）
    double percent = total ? (done / (double)total) : 0.0;
    if (percent < 0.0) percent = 0.0;
    if (percent > 1.0) percent = 1.0;

    // 终端文本进度条：每次调用都刷新一行，视觉上连续前进
    int completed = (int)(PROGRESS_BAR_WIDTH * percent);
    if (completed < 0) completed = 0;
    if (completed > PROGRESS_BAR_WIDTH) completed = PROGRESS_BAR_WIDTH;
    int remaining = PROGRESS_BAR_WIDTH - completed;

    // 只有整数格变化（或满 1 秒，便于剩余时间走动）时才刷新，减少终端重绘
    // 与 GUI invoke 次数；进度结束时始终刷新一次，保证 100% 状态可见。
    static int last_completed = -1;
    static uint64_t last_total = 0;
    static unsigned long long last_refresh = 0;
    if (completed == last_completed && total == last_total && percent < 1.0 &&
        time - last_refresh < 1000)
        return;
    last_completed = completed;
    last_total = total;
    last_refresh = time;

    fprintf(stderr, "Progress: |");
    for (int i = 0; i < completed; i++)
    {
        fprintf(stderr, "#");
    }
    for (int i = 0; i < remaining; i++)
    {
        fprintf(stderr, "-");
    }

    double speed_mb_s = (time > time0)
                            ? (double)1000 * done / (double)(time - time0) / 1024.0 / 1024.0
                            : 0.0;

    // 剩余时间：用已用时间和已完成比例估算；刚开始（done == 0）时未知。
    double elapsed_s = (time > time0) ? (double)(time - time0) / 1000.0 : 0.0;
    double remaining_s = -1.0;
    if (done >= total && total > 0)
    {
        remaining_s = 0.0;
    }
    else if (done > 0 && elapsed_s > 0.0)
    {
        remaining_s = elapsed_s * (double)(total - done) / (double)done;
    }
    std::string remaining_text = format_remaining_time(remaining_s);

    fprintf(stderr, "|%6.1f%% Speed:%6.2fMb/s Remaining:%8s\r",
            percent * 100.0, speed_mb_s, remaining_text.c_str());
    if (io->nor_bar || percent >= 1.0) fprintf(stderr, "\n");

    // GUI 进度条和状态文本：每个数据块触发一次更新，保证视觉连续
    if (isHelperInit)
    {
        g_main_context_invoke(nullptr, [](gpointer data) -> gboolean
        {
            auto* progress_data = static_cast<UiProgressData*>(data);
            double percent_val = progress_data->percent;
            uint64_t done_value = progress_data->done;
            double speed_val = progress_data->speed_mb_s;
            double remaining_val = progress_data->remaining_seconds;

            if (isHelperInit)
            {
                // 更新进度条 + 百分比 + 剩余时间
                char percent_text[16];
                snprintf(percent_text, sizeof(percent_text), "%.1f%%", percent_val * 100.0);
                bottom_bar_set_progress(percent_val, percent_text,
                                        format_remaining_time(remaining_val));

                // 更新底部连接状态文本，展示当前进度与速度
                char status_text[160];
                double mb_done = done_value / (1024.0 * 1024.0);

                if (!g_progress_desc.empty())
                {
                    snprintf(status_text, sizeof(status_text),
                             "%s | %.1f MB | %.2f MB/s",
                             g_progress_desc.c_str(),
                             mb_done,
                             speed_val);
                }
                else
                {
                    snprintf(status_text, sizeof(status_text),
                             "read: %.1f MB | %.2f MB/s",
                             mb_done,
                             speed_val);
                }

                bottom_bar_set_io_status(status_text);
            }

            delete progress_data;
            return G_SOURCE_REMOVE;
        }, new UiProgressData{percent, done, speed_mb_s, remaining_s});
    }
}

void set_progress_desc(const char* desc)
{
    if (desc) g_progress_desc = desc;
    else g_progress_desc.clear();
}

uint64_t dump_partition(spdio_t* io,
                        const char* name, uint64_t start, uint64_t len,
                        const char* fn, unsigned step)
{
    uint32_t n, nread, t32;
    uint64_t offset, n64, saved_size = 0;
    int ret, mode64 = (start + len) >> 32;
    char name_tmp[36];
    DEG_LOG(OP, "dump_partition: name=%s start=0x%llx len=0x%llx step=%u fblk_size=%llu",
            name,
            (unsigned long long)start,
            (unsigned long long)len,
            step,
            (unsigned long long)fblk_size);
    double rtime = get_time();
    DEG_LOG(OP, "Start to read partition %s", name);
    DEG_LOG(I, "Type CTRL + C to cancel...");
    start_signal();

    set_progress_desc(name);

    if (!strncmp(name, "userdata", 8)) { if (!check_confirm("read userdata")) return 0; }
    else if (strstr(name, "nv1"))
    {
        strcpy(name_tmp, name);
        char* dot = strrchr(name_tmp, '1');
        if (dot != nullptr) *dot = '2';
        name = name_tmp;
        start = 512;
        if (len > 512)
            len -= 512;
    }
    else if (strstr(name, "downloadnv") || strstr(name, "factorynv"))
    {
        start = 0;
        if (len > 512)
            len -= 512;
    }
    if (isCancel) { return 0; }
    select_partition(io, name, start + len, mode64, BSL_CMD_READ_START);
    if (send_and_check(io))
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return 0;
    }
    if (isCancel)
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return 0;
    }
    EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
    if (!fo) ERR_EXIT("fopen(dump) failed, please check if program has permission to write file in current dir.\n");

    unsigned long long time_start = GetTickCount64();
    for (offset = start; (n64 = start + len - offset);)
    {
        uint32_t* data = (uint32_t*)io->temp_buf;
        n = (uint32_t)(n64 > step ? step : n64);
        if (isCancel) { break; }
        WRITE32_LE(data, n);
        WRITE32_LE(data + 1, offset);
        t32 = offset >> 32;
        WRITE32_LE(data + 2, t32);
        //if (isCancel) { isCancel = 0;signal(SIGINT, SIG_DFL); return; }
        encode_msg_nocpy(io, BSL_CMD_READ_MIDST, mode64 ? 12 : 8);
        send_msg(io);
        ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = recv_type(io)) != BSL_REP_READ_FLASH)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            break;
        }
        nread = READ16_BE(io->raw_buf + 2);
        if (n < nread)
            ERR_EXIT("unexpected length\n");
        if (fo.write(io->raw_buf + 4, 1, nread) != nread)
            ERR_EXIT("fwrite(dump) failed\n");
        print_progress_bar(io, offset + nread - start, len, time_start);
        offset += nread;
        if (n != nread) break;

        if (fblk_size)
        {
            saved_size += nread;
            if (saved_size >= fblk_size)
            {
                usleep(1000000);
                saved_size = 0;
            }
        }
    }
    double etime = get_time();
    double time_spent = etime - rtime;

    double mb = len / (1024.0 * 1024.0);
    double speed = time_spent > 0 ? (mb / time_spent) : 0.0;
    DEG_LOG(I, "dump_partition done: name=%s len=%.1fMB time=%.3fs speed=%.2fMB/s",
            name,
            mb,
            time_spent,
            speed);
    DEG_LOG(I, "Read partition %s(+0x%llx) successfully, target: 0x%llx, read: 0x%llx",
            name, (long long)start, (long long)len,
            (long long)(offset - start));
    DEG_LOG(I, "Cost time %.6f seconds", time_spent);

    set_progress_desc(nullptr);

    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);
    return offset - start;
}

TempFile dump_partition_to_temp(spdio_t* io,
                                const char* name,
                                uint64_t start,
                                uint64_t len,
                                unsigned step,
                                uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    // 内容写入系统临时文件；返回 RAII 句柄，离开作用域即删除。
    std::string path = make_temp_file_path(name && *name ? name : "part");
    if (path.empty())
    {
        DEG_LOG(E, "dump_partition_to_temp: cannot create temp path");
        return TempFile{};
    }
    uint64_t got = dump_partition(io, name, start, len, path.c_str(), step);
    if (out_size) *out_size = got;
    if (!got)
    {
        remove_file(path); // 失败时不能泄漏已创建的临时文件
        return TempFile{};
    }
    return TempFile(std::move(path));
}

uint64_t read_pactime(spdio_t* io)
{
    uint32_t n, offset = 0x81400, len = 8;
    int ret;
    uint32_t* data = (uint32_t*)io->temp_buf;
    unsigned long long time, unix1;

    select_partition(io, "miscdata", offset + len, 0, BSL_CMD_READ_START);
    if (send_and_check(io))
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return 0;
    }

    WRITE32_LE(data, len);
    WRITE32_LE(data + 1, offset);
    encode_msg_nocpy(io, BSL_CMD_READ_MIDST, 8);
    send_msg(io);
    ret = recv_msg(io);
    if (!ret) ERR_EXIT("timeout reached\n");
    if ((ret = recv_type(io)) != BSL_REP_READ_FLASH)
    {
        const char* name = get_bsl_enum_name(ret);
        DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return 0;
    }
    n = READ16_BE(io->raw_buf + 2);
    if (n != len) ERR_EXIT("unexpected length\n");

    time = (uint32_t)READ32_LE(io->raw_buf + 4);
    time |= (uint64_t)READ32_LE(io->raw_buf + 8) << 32;

    unix1 = time ? time / 10000000 - 11644473600 : 0;
    // $ date -d @unixtime
    DEG_LOG(I, "pactime = 0x%llx (unix = %llu)", time, unix1);

    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);
    return time;
}
#include "core/xmlutil.hpp"
namespace {
// 从已解析的 document 里提取分区表。返回找到的分区数，失败返回负值。
// 调用方负责 doc 的生命周期。
int scan_partitions_from_doc(xmlDocPtr doc, spdio_t* io,
                             uint8_t* buf, size_t buf_size)
{
    if (!doc) return -1;

    xmlNodePtr root = xmlDocGetRootElement(doc);
    if (!root)
    {
        ERR_EXIT("Failed to parse XML\n");
        return -1;
    }

    // 查找 <Partitions>（唯一）
    std::vector<xmlNodePtr> partitionsNodes;
    xmlutil::collectDescendants(root, "Partitions", partitionsNodes);

    if (partitionsNodes.empty())
    {
        ERR_EXIT("No <Partitions> element\n");
        return -1;
    }
    if (partitionsNodes.size() > 1)
    {
        ERR_EXIT("xml: more than one partition lists\n");
        return -1;
    }
    xmlNodePtr partitions = partitionsNodes[0];

    // 取所有 <Partition> 直接子节点
    auto partitionNodes = xmlutil::children(partitions, "Partition");

    // 按需分配 ptable
    if (io->ptable == nullptr)
    {
        io->ptable = NEWN partition_t[128];
        if (io->ptable == nullptr)
        {
            ERR_EXIT("malloc failed\n");
            return -1;
        }
    }

    uint8_t* buf_ptr = buf;
    size_t remaining = buf_size;
    int found = 0;

    for (xmlNodePtr partNode : partitionNodes)
    {
        std::string id = xmlutil::prop(partNode, "id");
        if (id.empty())
        {
            ERR_EXIT("Partition missing id attribute\n");
            return -1;
        }

        std::string sizeStr = xmlutil::prop(partNode, "size");
        if (sizeStr.empty())
        {
            ERR_EXIT("Partition missing size attribute\n");
            return -1;
        }
        char* endptr = nullptr;
        long long size = strtoll(sizeStr.c_str(), &endptr, 0);
        if (*endptr != '\0')
        {
            ERR_EXIT("Invalid size value\n");
            return -1;
        }

        if (remaining < 0x4c)
        {
            ERR_EXIT("xml: too many partitions\n");
            return -1;
        }
        remaining -= 0x4c;

        if (id.size() >= 36)
        {
            ERR_EXIT("Partition name too long (max 35 chars): %s\n", id.c_str());
            return -1;
        }

        // 名称区域：36 个 16 位字符（共 72 字节）
        memset(buf_ptr, 0, 36 * 2);
        for (size_t i = 0; i < id.size(); ++i)
            buf_ptr[i * 2] = static_cast<uint8_t>(id[i]);

        // 原始 size（LE，偏移 0x48）
        WRITE32_LE(buf_ptr + 0x48, static_cast<uint32_t>(size));

        // ptable
        strncpy(io->ptable[found].name, id.c_str(),
                sizeof(io->ptable[found].name) - 1);
        io->ptable[found].name[sizeof(io->ptable[found].name) - 1] = '\0';
        io->ptable[found].size = size << 20;

        DBG_LOG("[%d] %s, %d\n", found + 1,
                io->ptable[found].name, (int)size);

        buf_ptr += 0x4c;
        ++found;
    }

    io->part_count = found;
    return found;
}

} // namespace

int scan_xml_partitions(spdio_t* io, const char* fn,
                        uint8_t* buf, size_t buf_size)
{
    if (!fn) { ERR_EXIT("null filename\n"); return -1; }

    auto doc = xmlutil::loadFile(fn);
    if (!doc)
    {
        ERR_EXIT("loadfile failed\n");
        return -1;
    }

    int n = scan_partitions_from_doc(doc.get(), io, buf, buf_size);
    return n;
}

int scan_xml_partitions_from_string(spdio_t* io, const std::string& xml_text,
                                    uint8_t* buf, size_t buf_size)
{
    if (xml_text.empty())
    {
        ERR_EXIT("XML text is empty\n");
        return -1;
    }

    auto doc = xmlutil::loadString(xml_text);
    if (!doc)
    {
        ERR_EXIT("Failed to parse XML\n");
        return -1;
    }

    int n = scan_partitions_from_doc(doc.get(), io, buf, buf_size);
    return n;
}

#define SECTOR_SIZE 512
#define MAX_SECTORS 32

int& selected_ab = g_app_state.flash.selected_ab;

std::vector<int> w_force_ids;

/*
   Derive the original _a/_b name of leftover "w_force" partition from its
   id-1...id+1 neighbours. When w_force forces VAB partitions, so:
  		w_force replaced X_a -> right neighbours is X_b.
  		w_force replaced X_b -> left neighbours is X_a.
   returns 1 and fills out on success, 0 if the original name cannot be
   determined (not VAB partitions or ambiguous).
 */
int w_force_derive_name(const char* left, const char* cur, const char* right, char* out, size_t out_size)
{
    size_t left_len = left ? strlen(left) : 0;
    size_t right_len = right ? strlen(right) : 0;
    char cand[2][36] = {
        {0}, {0}
    };
    int n = 0;
    if (!cur || strcmp(cur, "w_force") != 0) return 0;
    if (right && right_len > 2 && strcmp(right + right_len - 2, "_b") == 0)
    {
        snprintf(cand[n++], sizeof(cand[0]), "%.*s_a", (int)(right_len - 2), right);
    }
    if (left && left_len > 2 && strcmp(left + left_len - 2, "_a") == 0)
    {
        snprintf(cand[n++], sizeof(cand[0]), "%.*s_b", (int)(left_len - 2), left);
    }
    if (n == 0) return 0;
    if (n == 2 && strcmp(cand[0], cand[1]) != 0) return 0; // ambiguous
    snprintf(out, out_size, "%s", cand[0]);
    return 1;
}

/*
   called inside the parse loop right after ptable[i] has been filled
   (the id+1 iteration): if the previous partition ptable[i-1] is a leftover
   "w_force", repair it in-place from its id-1...id+1 neighbours.
 */
void w_force_repair_prev(partition_t* ptable, int part_count, int i)
{
    if (!ptable) return;
    char orig[36] = {0};
    if (i <= 0 || i > part_count || memchr(ptable[i - 1].name, 0, 36) == nullptr) return;
    if (strcmp(ptable[i - 1].name, "w_force") != 0) return;
    if (w_force_derive_name(i > 1 ? ptable[i - 2].name : nullptr, ptable[i - 1].name,
                            i < part_count ? ptable[i].name : nullptr, orig, sizeof(orig)))
    {
        bool is_allowed_to_repair = false;
        if (isHelperInit)
        {
            is_allowed_to_repair = showConfirmDialogSyncInThread(
                GTK_WINDOW(helper.getWidget("main_window")), _("Confirm"),
                _("Do you want to repair the leftover w_force partition name?"));
        }
        else
        {
            std::string n;
            std::cout << "Do you want to repair the leftover w_force partition name (Y/n)?" << std::endl;
            std::cin >> n;
            is_allowed_to_repair = (n == "y" || n == "Y");
        }
        if (is_allowed_to_repair)
        {
            DEG_LOG(I, "Repairing leftover w_force partition #%u name to: %s", i - 1, orig);
            snprintf(ptable[i - 1].name, sizeof(ptable[i - 1].name), "%s", orig);
            w_force_ids.emplace_back(i - 1);
            // The in-memory table no longer says "w_force"; commit it back to
            // the device once FDL2 is up (see w_force_self_repair).
            g_app_state.flash.w_force_repart = true;
        }
    }
    else
    {
        DEG_LOG(W, "Cannot parse the original name at partition #%u.", i - 1);
    }
}

int gpt_info(partition_t* ptable, const uint8_t* mem, size_t mem_size, int* part_count_ptr)
{
    if (!ptable || !mem || !part_count_ptr || mem_size < SECTOR_SIZE) return -1;

    efi_header header;
    uint8_t buffer[SECTOR_SIZE];
    int sector_index = 0;
    int found = 0;

    // 在内存中逐扇区查找 "EFI PART" 签名
    while (sector_index < MAX_SECTORS)
    {
        size_t off = (size_t)sector_index * SECTOR_SIZE;
        if (off + SECTOR_SIZE > mem_size) break;
        memcpy(buffer, mem + off, SECTOR_SIZE);
        if (memcmp(buffer, "EFI PART", 8) == 0)
        {
            memcpy(&header, buffer, sizeof(header));
            found = 1;
            break;
        }
        sector_index++;
    }

    if (found == 0)
    {
        return -1;
    }
    else if (!Da_Info.dwStorageType)
    {
        // Do not clobber a storage type that was already detected (e.g. 0x101 NAND).
        if (sector_index == 1) Da_Info.dwStorageType = 0x102;
        else Da_Info.dwStorageType = 0x103;
    }

    int real_SECTOR_SIZE = SECTOR_SIZE * sector_index;
    if (real_SECTOR_SIZE <= 0) return -1;

    if (header.number_of_partition_entries <= 0) return -1;
    size_t entry_offset = (size_t)header.partition_entry_lba * (size_t)real_SECTOR_SIZE;
    size_t entry_size = (size_t)header.number_of_partition_entries * sizeof(efi_entry);
    if (entry_offset > mem_size || entry_size > mem_size - entry_offset)
    {
        DEG_LOG(E, "gpt_info: partition entry table out of range");
        return -1;
    }

    efi_entry* entries = NEWN efi_entry[(size_t)header.number_of_partition_entries];
    if (entries == nullptr)
    {
        return -1;
    }

    // 直接从内存中读取分区条目表
    memcpy(entries, mem + entry_offset, entry_size);

    // 计算有效分区个数（遇到起始和结束LBA均为0的条目为止）
    int n = 0;
    for (int i = 0; i < header.number_of_partition_entries; i++)
    {
        efi_entry entry = *(entries + i);
        if (entry.starting_lba == 0 && entry.ending_lba == 0)
        {
            n = i;
            break;
        }
    }

    DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);

    for (int i = 0; i < n; i++)
    {
        efi_entry entry = *(entries + i);
        copy_from_wstr((*(ptable + i)).name, 36, (uint16_t*)entry.partition_name);
        uint64_t lba_count = entry.ending_lba - entry.starting_lba + 1;
        (*(ptable + i)).size = lba_count * real_SECTOR_SIZE;

        DBG_LOG("%3d %36s %7lldMB\n", i + 1, (*(ptable + i)).name,
                ((*(ptable + i)).size >> 20));

        if (!selected_ab)
        {
            size_t namelen = strlen((*(ptable + i)).name);
            if (namelen > 2 && 0 == strcmp((*(ptable + i)).name + namelen - 2, "_a"))
            {
                selected_ab = 1;
            }
        }
        if (i > 0 && strcmp((*(ptable + i - 1)).name, "w_force") == 0)
        {
            w_force_repair_prev(ptable, n, i);
        }
    }

    delete[] entries;
    *part_count_ptr = n;
    return 0;
}

// ============================================================================
// GPT 身份读取（只读）
//
// 从 user_partition（GPT 镜像，通常 32KB）里解析：
//   - 磁盘 GUID（header @0x38）
//   - 每个分区的类型 GUID / 唯一 GUID / 名称 / LBA
// 供 `part_guid` 命令和 GUI 分区列表显示使用；不写回任何数据。
// ============================================================================

// 在一个 GPT 镜像里定位 primary GPT header。gpt_info() 用同样的方式
// 兼容 512B / 4K 逻辑扇区：header 位于第 1 个逻辑扇区。
static int gpt_locate_header(const uint8_t* mem, size_t mem_size,
                             size_t* header_off, int* sector_size)
{
    if (!mem || mem_size < 2 * SECTOR_SIZE) return -1;
    for (int i = 1; i <= MAX_SECTORS; i++)
    {
        size_t off = (size_t)i * SECTOR_SIZE;
        if (off + sizeof(efi_header) > mem_size) break;
        if (memcmp(mem + off, "EFI PART", 8) == 0)
        {
            if (header_off) *header_off = off;
            if (sector_size) *sector_size = i * SECTOR_SIZE;
            return 0;
        }
    }
    return -1;
}

void gpt_format_guid(const uint8_t g[16], char* out, size_t out_size)
{
    snprintf(out, out_size,
             "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
             g[3], g[2], g[1], g[0], g[5], g[4], g[7], g[6],
             g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
}

static uint64_t gpt_read64_le(const uint8_t* p)
{
    uint64_t v = 0;
    memcpy(&v, p, sizeof(v));
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    v = __builtin_bswap64(v);
#endif
    return v;
}

int gpt_get_disk_guid(const uint8_t* mem, size_t mem_size, uint8_t out_guid[16])
{
    size_t off = 0;
    if (!out_guid || gpt_locate_header(mem, mem_size, &off, nullptr) != 0) return -1;
    memcpy(out_guid, mem + off + offsetof(efi_header, disk_guid), 16);
    return 0;
}

// GPT 分区表项数组的定位信息
struct GptEntryLayout
{
    size_t header_off = 0;
    int sector_size = 0;
    size_t entry_off = 0;
    size_t entry_array_size = 0;
    uint32_t entry_count = 0;
    uint32_t entry_size = 0;
};

static int gpt_open_layout(const uint8_t* mem, size_t mem_size, GptEntryLayout& L)
{
    size_t off = 0;
    int sector = 0;
    if (gpt_locate_header(mem, mem_size, &off, &sector) != 0) return -1;

    const efi_header* h = reinterpret_cast<const efi_header*>(mem + off);
    if (h->header_size < sizeof(efi_header) || h->header_size > mem_size - off) return -1;
    if (h->size_of_partition_entry < sizeof(efi_entry)) return -1;

    size_t entry_off = (size_t)h->partition_entry_lba * (size_t)sector;
    size_t array_size = (size_t)h->number_of_partition_entries * (size_t)h->size_of_partition_entry;
    if (entry_off > mem_size || array_size > mem_size - entry_off) return -1;

    L.header_off = off;
    L.sector_size = sector;
    L.entry_off = entry_off;
    L.entry_array_size = array_size;
    L.entry_count = h->number_of_partition_entries;
    L.entry_size = h->size_of_partition_entry;
    return 0;
}

// 从 GPT 镜像读出每个分区的身份。返回分区个数，-1 表示镜像结构不可用。
int gpt_get_partition_identities(const uint8_t* mem, size_t mem_size,
                                 std::vector<GptPartitionIdentity>& out)
{
    out.clear();
    GptEntryLayout L;
    if (gpt_open_layout(mem, mem_size, L) != 0) return -1;

    for (uint32_t i = 0; i < L.entry_count; i++)
    {
        const uint8_t* e = mem + L.entry_off + (size_t)i * L.entry_size;
        uint64_t start = gpt_read64_le(e + 0x20);
        uint64_t end = gpt_read64_le(e + 0x28);
        if (start == 0 && end == 0) break; // 空表项

        GptPartitionIdentity id{};
        copy_from_wstr(id.name, sizeof(id.name) - 1,
                       reinterpret_cast<const uint16_t*>(e + 0x38));
        memcpy(id.type_guid, e + 0x00, 16);
        memcpy(id.unique_guid, e + 0x10, 16);
        id.start_lba = start;
        id.end_lba = end;
        out.push_back(id);
    }
    return (int)out.size();
}

// 读取 user_partition（GPT 镜像，通常 32KB）。失败时返回 nullptr。
static uint8_t* gpt_read_user_partition(spdio_t* io, uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    if (!io || !g_app_state.flash.is_pgpt) return nullptr;
    uint64_t size = 0;
    TempFile path = dump_partition_to_temp(io, "user_partition", 0, 32 * 1024,
                                           blk_size ? blk_size : DEFAULT_BLK_SIZE, &size);
    if (path.empty()) return nullptr;
    size_t fsize = 0;
    uint8_t* mem = loadfile(path.c_str(), &fsize, 0);
    if (!mem || fsize < 2 * SECTOR_SIZE)
    {
        if (mem) delete[] mem;
        return nullptr;
    }
    if (out_size) *out_size = fsize;
    return mem;
}

bool gpt_capture_identity(spdio_t* io, GptIdentity& out, bool verbose)
{
    out = GptIdentity{};
    uint64_t size = 0;
    uint8_t* mem = gpt_read_user_partition(io, &size);
    if (!mem)
    {
        if (verbose) DEG_LOG(W, "GPT: user_partition not available");
        return false;
    }

    bool ok = (gpt_get_disk_guid(mem, (size_t)size, out.disk_guid) == 0);
    if (ok)
    {
        int n = gpt_get_partition_identities(mem, (size_t)size, out.partitions);
        if (n < 0)
        {
            if (verbose) DEG_LOG(W, "GPT: partition entry array not usable");
            out.partitions.clear();
        }
        out.valid = true;
        if (verbose)
        {
            char s[40];
            gpt_format_guid(out.disk_guid, s, sizeof(s));
            DEG_LOG(I, "GPT: captured disk GUID %s and %zu partition identities",
                    s, out.partitions.size());
        }
    }
    else if (verbose)
    {
        DEG_LOG(W, "GPT: EFI header not found in user_partition");
    }
    delete[] mem;
    return ok;
}

// ---- GUI 列表显示用的缓存：从一次读到的 GPT 镜像解析身份 ----
static GptIdentity g_cached_identity;

void gpt_cache_identity_from_image(const uint8_t* mem, size_t mem_size)
{
    g_cached_identity = GptIdentity{};
    if (!mem || mem_size < 2 * SECTOR_SIZE) return;
    if (gpt_get_disk_guid(mem, mem_size, g_cached_identity.disk_guid) != 0) return;
    g_cached_identity.valid = true;
    gpt_get_partition_identities(mem, mem_size, g_cached_identity.partitions);
}

const GptIdentity* gpt_cached_identity()
{
    return g_cached_identity.valid ? &g_cached_identity : nullptr;
}

void gpt_clear_cached_identity()
{
    g_cached_identity = GptIdentity{};
}

// 重分区/改表后重新读取设备 GPT，刷新 GUI 显示用的缓存。
bool gpt_refresh_cached_identity(spdio_t* io)
{
    uint64_t size = 0;
    uint8_t* mem = gpt_read_user_partition(io, &size);
    if (!mem)
    {
        gpt_clear_cached_identity();
        return false;
    }
    gpt_cache_identity_from_image(mem, (size_t)size);
    delete[] mem;
    return true;
}

// Send a repartition packet built from an explicit table. Used by
// partition_list() because the freshly parsed table is not yet stored in
// io->ptable at that point.
static void w_force_commit_table(spdio_t* io, partition_t* table, int count);

partition_t* partition_list(spdio_t* io, int* part_count_ptr)
{
    uint64_t size;
    unsigned i, n = 0;
    int ret;
    uint8_t* p;
    partition_t* ptable = NEWN partition_t[128];
    if (ptable == nullptr) return nullptr;
    w_force_ids.clear();
    // Drop any stale repair flag from a previous attempt; repair_prev() will
    // set it again below if the user confirms.
    g_app_state.flash.w_force_repart = false;

    DEG_LOG(OP, "Reading partition table...\n");
    // 从设备读表：清掉“来自 XML”的标记，并刷新 GUID 缓存
    g_app_state.flash.ptable_from_xml = false;
    gpt_clear_cached_identity();
    if (selected_ab < 0) select_ab(io);
    int verbose = io->verbose;
    io->verbose = 0;
    uint8_t* read_mem = nullptr;
    {
        TempFile temp_path = dump_partition_to_temp(io, "user_partition", 0, 32 * 1024, 4096, &size);
        if (!temp_path.empty())
        {
            size_t fsize = 0;
            read_mem = loadfile(temp_path.c_str(), &fsize, 0);
            if (read_mem) size = fsize;
        }
    }
    io->verbose = verbose;
    if (32 * 1024 == size)
    {
        g_app_state.flash.gpt_failed = gpt_info(ptable, read_mem, (size_t)size, part_count_ptr);
        if (g_app_state.flash.gpt_failed == 0)
            gpt_cache_identity_from_image(read_mem, (size_t)size);
    }
    if (read_mem) delete[] read_mem;
    if (g_app_state.flash.gpt_failed)
    {
        g_app_state.flash.is_pgpt = false;
        encode_msg_nocpy(io, BSL_CMD_READ_PARTITION, 0);
        send_msg(io);
        ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        ret = recv_type(io);
        if (ret != BSL_REP_READ_PARTITION)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            g_app_state.flash.gpt_failed = -1;
            delete[](ptable);
            return nullptr;
        }
        size = READ16_BE(io->raw_buf + 2);
        if (size % 0x4c)
        {
            DEG_LOG(I, "Not divisible by struct size (0x%04lx)", size);
            g_app_state.flash.gpt_failed = -1;
            delete[](ptable);
            return nullptr;
        }
        n = size / 0x4c;
        int divisor = 10;
        DEG_LOG(OP, "detecting sector size");
        p = io->raw_buf + 4;
        for (i = 0; i < n; i++, p += 0x4c)
        {
            size = READ32_LE(p + 0x48);
            while (!(size >> divisor)) divisor--;
        }

        if (Da_Info.dwStorageType == 0)
        {
            if (divisor == 10) Da_Info.dwStorageType = 0x102; // emmc
            else Da_Info.dwStorageType = 0x103; // ufs
        }

        p = io->raw_buf + 4;
        DBG_LOG("  0 %36s     %lldKB\n", "splloader", (long long)g_spl_size / 1024);

        for (i = 0; i < n; i++, p += 0x4c)
        {
            ret = copy_from_wstr((*(ptable + i)).name, 36, (uint16_t*)p);
            if (ret) ERR_EXIT("bad partition name\n");
            size = READ32_LE(p + 0x48);
            (*(ptable + i)).size = (long long)size << (20 - divisor);

            DBG_LOG("%3d %36s %7lldMB\n", i + 1, (*(ptable + i)).name,
                    ((*(ptable + i)).size >> 20));

            if (!selected_ab)
            {
                size_t namelen = strlen((*(ptable + i)).name);
                if (namelen > 2 && 0 == strcmp((*(ptable + i)).name + namelen - 2, "_a"))
                {
                    selected_ab = 1;
                }
            }
            if (i > 0 && strcmp((*(ptable + i - 1)).name, "w_force") == 0)
            {
                w_force_repair_prev(ptable, n, i);
            }
        }

        *part_count_ptr = n;
        DEG_LOG(W, "Unable to get standard gpt table");
        g_app_state.flash.gpt_failed = 0;
    }
    if (*part_count_ptr)
    {
        DEG_LOG(I, "Total number of partitions: %d", *part_count_ptr);
        DEG_LOG(I, "Use `part_table` to save partition list");
        if (Da_Info.dwStorageType == 0x102)
        {
            DEG_LOG(I, "Storage is emmc");
            if (isHelperInit)
                gui_idle_call([]() mutable
                {
                    helper.setLabelText(helper.getWidget("storage_mode"), "Emmc");
                });
        }
        else if (Da_Info.dwStorageType == 0x103)
        {
            DEG_LOG(I, "Storage is ufs");
            if (isHelperInit)
                gui_idle_call([]() mutable
                {
                    helper.setLabelText(helper.getWidget("storage_mode"), "Ufs");
                });
        }
        get_partition_info(io, "w_force", 1);
        if (gPartInfo.size)
        {
            DEG_LOG(W, "w_force partition detected, please check the partitions!");
            if (!w_force_ids.empty())
            {
                DEG_LOG(I, "Program automatically repaired w_force partition(s), id: ");
                for (int& ids : w_force_ids)
                {
                    DEG_LOG(I, "%u", ids);
                }
            }
        }
        // Commit the in-memory repaired names back to the device. This must
        // happen here (with the local `ptable`) because the caller has not yet
        // assigned it to io->ptable, and it covers both CLI and GUI callers.
        if (g_app_state.flash.w_force_repart)
            w_force_commit_table(io, ptable, *part_count_ptr);
        return ptable;
    }
    else
    {
        g_app_state.flash.gpt_failed = -1;
        delete[](ptable);
        return nullptr;
    }
}

const char* get_bsl_enum_name(unsigned int value)
{
    switch (value)
    {
    case 0x00: return "BSL_CMD_CONNECT";
    case 0x01: return "BSL_CMD_START_DATA";
    case 0x02: return "BSL_CMD_MIDST_DATA";
    case 0x03: return "BSL_CMD_END_DATA";
    case 0x04: return "BSL_CMD_EXEC_DATA";
    case 0x05: return "BSL_CMD_NORMAL_RESET";
    case 0x06: return "BSL_CMD_READ_FLASH";
    case 0x07: return "BSL_CMD_READ_CHIP_TYPE";
    case 0x08: return "BSL_CMD_READ_NVITEM";
    case 0x09: return "BSL_CMD_CHANGE_BAUD";
    case 0x0A: return "BSL_CMD_ERASE_FLASH";
    case 0x0B: return "BSL_CMD_REPARTITION";
    case 0x0C: return "BSL_CMD_READ_FLASH_TYPE";
    case 0x0D: return "BSL_CMD_READ_FLASH_INFO";
    case 0x0F: return "BSL_CMD_READ_SECTOR_SIZE";
    case 0x10: return "BSL_CMD_READ_START";
    case 0x11: return "BSL_CMD_READ_MIDST";
    case 0x12: return "BSL_CMD_READ_END";
    case 0x13: return "BSL_CMD_KEEP_CHARGE";
    case 0x14: return "BSL_CMD_EXTTABLE";
    case 0x15: return "BSL_CMD_READ_FLASH_UID";
    case 0x16: return "BSL_CMD_READ_SOFTSIM_EID";
    case 0x17: return "BSL_CMD_POWER_OFF";
    case 0x19: return "BSL_CMD_CHECK_ROOT/YCC_CMD_SET_BL_A";
    case 0x1A: return "BSL_CMD_READ_CHIP_UID/YCC_CMD_SET_BL_B";
    case 0x1B: return "BSL_CMD_ENABLE_WRITE_FLASH";
    case 0x1C: return "BSL_CMD_ENABLE_SECUREBOOT";
    case 0x1D: return "BSL_CMD_IDENTIFY_START";
    case 0x1E: return "BSL_CMD_IDENTIFY_END";
    case 0x1F: return "BSL_CMD_READ_CU_REF";
    case 0x20: return "BSL_CMD_READ_REFINFO";
    case 0x21: return "BSL_CMD_DISABLE_TRANSCODE";
    case 0x22: return "BSL_CMD_WRITE_APR_INFO";
    case 0x23: return "BSL_CMD_CUST_DUMMY";
    case 0x24: return "BSL_CMD_READ_RF_TRANSCEIVER_TYPE";
    case 0x25: return "BSL_CMD_ENABLE_DEBUG_MODE";
    case 0x26: return "BSL_CMD_DDR_CHECK";
    case 0x27: return "BSL_CMD_SELF_REFRESH";
    case 0x28: return "BSL_CMD_ENABLE_RAW_DATA";
    case 0x29: return "BSL_CMD_READ_NAND_BLOCK_INFO";
    case 0x2A: return "BSL_CMD_SET_FIRST_MODE";
    case 0x2B: return "BSL_CMD_SET_RANDOM_DATA";
    case 0x2C: return "BSL_CMD_SET_TIME_STAMP";
    case 0x2D: return "BSL_CMD_READ_PARTITION";
    case 0x2E: return "BSL_CMD_READ_VCUR_DATA";
    case 0x2F: return "BSL_CMD_WRITE_VPAC_DATA";
    case 0x31: return "BSL_CMD_MIDST_RAW_START";
    case 0x32: return "BSL_CMD_FLUSH_DATA";
    case 0x33: return "BSL_CMD_MIDST_RAW_START2";
    case 0x34: return "BSL_CMD_ENABLE_UBOOT_LOG";
    case 0x35: return "BSL_CMD_DUMP_UBOOT_LOG";
    case 0x40: return "BSL_CMD_DISABLE_SELINUX";
    case 0x41: return "BSL_CMD_AUTH_BEGIN";
    case 0x42: return "BSL_CMD_AUTH_END";
    case 0x43: return "BSL_CMD_EMMC_CID";
    case 0x44: return "BSL_CMD_OPEN_WATCH_DOG";
    case 0x45: return "BSL_CMD_CLOSE_WATCH_DOG";
    case 0x46: return "BSL_CMD_POWEROFF_NOKEY";
    case 0x47: return "BSL_CMD_WRITE_EFUSE";
    case 0x48: return "BSL_CMD_READ_PARTITION_VALUE";
    case 0x49: return "BSL_CMD_WRITE_PARTITION_VALUE";
    case 0x50: return "BSL_CMD_WRITE_DOWNLOAD_TIMESTAMP";
    case 0x51: return "BSL_CMD_PARTITION_SIGNATURE";
    // EXTENDED commands (need special loaders)
    case 0x70: return "BSL_CMD_E_READ_MEM";
    case 0x71: return "BSL_CMD_E_BL";
    case 0x73: return "BSL_CMD_E_RPMB_PAGECOUNT";
    case 0x74: return "BSL_CMD_E_RPMB_COUNTER";
    case 0x75: return "BSL_CMD_E_RPMB_READ";
    case 0x76: return "BSL_CMD_E_RPMB_WRITE";
    case 0x78: return "BSL_CMD_E_EFUSE_READ";
    case 0x79: return "BSL_CMD_E_PWN";
    case 0x7A: return "BSL_CMD_E_CHECKPWN";
    case 0xCC: return "BSL_CMD_SEND_FLAG/YCC_REP_SET_BL_SUCCESS";
    case 0x7E: return "BSL_CMD_CHECK_BAUD";
    case 0x7F: return "BSL_CMD_END_PROCESS";

    // Response codes
    case 0x80: return "BSL_REP_ACK";
    case 0x81: return "BSL_REP_VER";
    case 0x82: return "BSL_REP_INVALID_CMD";
    case 0x83: return "BSL_REP_UNKNOW_CMD";
    case 0x84: return "BSL_REP_OPERATION_FAILED";
    case 0x85: return "BSL_REP_NOT_SUPPORT_BAUDRATE";
    case 0x86: return "BSL_REP_DOWN_NOT_START";
    case 0x87: return "BSL_REP_DOWN_MULTI_START";
    case 0x88: return "BSL_REP_DOWN_EARLY_END";
    case 0x89: return "BSL_REP_DOWN_DEST_ERROR";
    case 0x8A: return "BSL_REP_DOWN_SIZE_ERROR";
    case 0x8B: return "BSL_REP_VERIFY_ERROR";
    case 0x8C: return "BSL_REP_NOT_VERIFY";
    case 0x8D: return "BSL_PHONE_NOT_ENOUGH_MEMORY";
    case 0x8E: return "BSL_PHONE_WAIT_INPUT_TIMEOUT";
    case 0x8F: return "BSL_PHONE_SUCCEED";
    case 0x90: return "BSL_PHONE_VALID_BAUDRATE";
    case 0x91: return "BSL_PHONE_REPEAT_CONTINUE";
    case 0x92: return "BSL_PHONE_REPEAT_BREAK";
    case 0x93: return "BSL_REP_READ_FLASH";
    case 0x94: return "BSL_REP_READ_CHIP_TYPE";
    case 0x95: return "BSL_REP_READ_NVITEM";
    case 0x96: return "BSL_REP_INCOMPATIBLE_PARTITION";
    case 0x97: return "BSL_REP_UNKNOWN_DEVICE";
    case 0x98: return "BSL_REP_INVALID_DEVICE_SIZE";
    case 0x99: return "BSL_REP_ILLEGAL_SDRAM";
    case 0x9A: return "BSL_WRONG_SDRAM_PARAMETER";
    case 0x9B: return "BSL_REP_READ_FLASH_INFO";
    case 0x9C: return "BSL_REP_READ_SECTOR_SIZE";
    case 0x9D: return "BSL_REP_READ_FLASH_TYPE";
    case 0x9E: return "BSL_REP_READ_FLASH_UID";
    case 0x9F: return "BSL_REP_READ_SOFTSIM_EID";
    case 0xA0: return "BSL_ERROR_CHECKSUM";
    case 0xA1: return "BSL_CHECKSUM_DIFF";
    case 0xA2: return "BSL_WRITE_ERROR";
    case 0xA3: return "BSL_CHIPID_NOT_MATCH";
    case 0xA4: return "BSL_FLASH_CFG_ERROR";
    case 0xA5: return "BSL_REP_DOWN_STL_SIZE_ERROR";
    case 0xA7: return "BSL_REP_PHONE_IS_ROOTED";
    case 0xAA: return "BSL_REP_SEC_VERIFY_ERROR";
    case 0xAB: return "BSL_REP_READ_CHIP_UID";
    case 0xAC: return "BSL_REP_NOT_ENABLE_WRITE_FLASH";
    case 0xAD: return "BSL_REP_ENABLE_SECUREBOOT_ERROR";
    case 0xAE: return "BSL_REP_IDENTIFY_START";
    case 0xAF: return "BSL_REP_IDENTIFY_END";
    case 0xB0: return "BSL_REP_READ_CU_REF";
    case 0xB1: return "BSL_REP_READ_REFINFO";
    case 0xB2: return "BSL_REP_CUST_DUMMY";
    case 0xB3: return "BSL_REP_FLASH_WRITTEN_PROTECTION";
    case 0xB4: return "BSL_REP_FLASH_INITIALIZING_FAIL";
    case 0xB5: return "BSL_REP_RF_TRANSCEIVER_TYPE";
    case 0xB6: return "BSL_REP_DDR_CHECK_ERROR";
    case 0xB7: return "BSL_REP_SELF_REFRESH_ERROR";
    case 0xB8: return "BSL_REP_READ_NAND_BLOCK_INFO";
    case 0xB9: return "BSL_REP_RANDOM_DATA_ERROR";
    case 0xBA: return "BSL_REP_READ_PARTITION";
    case 0xBB: return "BSL_REP_DUMP_UBOOT_LOG";
    case 0xBC: return "BSL_REP_READ_VCUR_DATA";
    case 0xBD: return "BSL_REP_AUTH_M1_DATA";
    case 0xBE: return "BSL_REP_READ_PARTITION_VALUE";
    case 0xBF: return "BSL_REP_UNSUPPORT_PARTITION";
    case 0xC0: return "BSL_REP_EMMC_CID_DATA";
    case 0xD0: return "BSL_REP_MAGIC_ERROR";
    case 0xD1: return "BSL_REP_REPARTITION_ERROR";
    case 0xD2: return "BSL_REP_READ_FLASH_ERROR";
    case 0xD3: return "BSL_REP_MALLOC_ERROR";
    case 0xE0: return "BSL_REP_E_READ_MEM";
    case 0xE1: return "BSL_REP_E_BL";
    case 0xE3: return "BSL_REP_E_RPMB_PAGECOUNT";
    case 0xE4: return "BSL_REP_E_RPMB_COUNTER";
    case 0xE5: return "BSL_REP_E_RPMB_READ";
    case 0xE8: return "BSL_REP_E_EFUSE_READ";
    case 0xFE: return "BSL_REP_UNSUPPORTED_COMMAND";
    case 0xFF: return "BSL_REP_LOG";
    default: return "UNKNOWN_COMMAND";
    }
}

void print_all_bsl_commands()
{
    printf("=== BSL Commands and Responses ===\n\n");

    printf("Command Codes:\n");
    printf("0x00: BSL_CMD_CONNECT\n");
    printf("0x01: BSL_CMD_START_DATA\n");
    printf("0x02: BSL_CMD_MIDST_DATA\n");
    printf("0x03: BSL_CMD_END_DATA\n");
    printf("0x04: BSL_CMD_EXEC_DATA\n");
    printf("0x05: BSL_CMD_NORMAL_RESET\n");
    printf("0x06: BSL_CMD_READ_FLASH\n");
    printf("0x07: BSL_CMD_READ_CHIP_TYPE\n");
    printf("0x08: BSL_CMD_READ_NVITEM\n");
    printf("0x09: BSL_CMD_CHANGE_BAUD\n");
    printf("0x0A: BSL_CMD_ERASE_FLASH\n");
    printf("0x0B: BSL_CMD_REPARTITION\n");
    printf("0x0C: BSL_CMD_READ_FLASH_TYPE\n");
    printf("0x0D: BSL_CMD_READ_FLASH_INFO\n");
    printf("0x0F: BSL_CMD_READ_SECTOR_SIZE\n");
    printf("0x10: BSL_CMD_READ_START\n");
    printf("0x11: BSL_CMD_READ_MIDST\n");
    printf("0x12: BSL_CMD_READ_END\n");
    printf("0x13: BSL_CMD_KEEP_CHARGE\n");
    printf("0x14: BSL_CMD_EXTTABLE\n");
    printf("0x15: BSL_CMD_READ_FLASH_UID\n");
    printf("0x16: BSL_CMD_READ_SOFTSIM_EID\n");
    printf("0x17: BSL_CMD_POWER_OFF\n");
    printf("0x19: BSL_CMD_CHECK_ROOT / YCC_CMD_SET_BL_A\n");
    printf("0x1A: BSL_CMD_READ_CHIP_UID / YCC_CMD_SET_BL_B\n");
    printf("0x1B: BSL_CMD_ENABLE_WRITE_FLASH\n");
    printf("0x1C: BSL_CMD_ENABLE_SECUREBOOT\n");
    printf("0x1D: BSL_CMD_IDENTIFY_START\n");
    printf("0x1E: BSL_CMD_IDENTIFY_END\n");
    printf("0x1F: BSL_CMD_READ_CU_REF\n");
    printf("0x20: BSL_CMD_READ_REFINFO\n");
    printf("0x21: BSL_CMD_DISABLE_TRANSCODE\n");
    printf("0x22: BSL_CMD_WRITE_APR_INFO\n");
    printf("0x23: BSL_CMD_CUST_DUMMY\n");
    printf("0x24: BSL_CMD_READ_RF_TRANSCEIVER_TYPE\n");
    printf("0x25: BSL_CMD_ENABLE_DEBUG_MODE\n");
    printf("0x26: BSL_CMD_DDR_CHECK\n");
    printf("0x27: BSL_CMD_SELF_REFRESH\n");
    printf("0x28: BSL_CMD_ENABLE_RAW_DATA\n");
    printf("0x29: BSL_CMD_READ_NAND_BLOCK_INFO\n");
    printf("0x2A: BSL_CMD_SET_FIRST_MODE\n");
    printf("0x2B: BSL_CMD_SET_RANDOM_DATA\n");
    printf("0x2C: BSL_CMD_SET_TIME_STAMP\n");
    printf("0x2D: BSL_CMD_READ_PARTITION\n");
    printf("0x2E: BSL_CMD_READ_VCUR_DATA\n");
    printf("0x2F: BSL_CMD_WRITE_VPAC_DATA\n");
    printf("0x31: BSL_CMD_MIDST_RAW_START\n");
    printf("0x32: BSL_CMD_FLUSH_DATA\n");
    printf("0x33: BSL_CMD_MIDST_RAW_START2\n");
    printf("0x34: BSL_CMD_ENABLE_UBOOT_LOG\n");
    printf("0x35: BSL_CMD_DUMP_UBOOT_LOG\n");
    printf("0x40: BSL_CMD_DISABLE_SELINUX\n");
    printf("0x41: BSL_CMD_AUTH_BEGIN\n");
    printf("0x42: BSL_CMD_AUTH_END\n");
    printf("0x43: BSL_CMD_EMMC_CID\n");
    printf("0x44: BSL_CMD_OPEN_WATCH_DOG\n");
    printf("0x45: BSL_CMD_CLOSE_WATCH_DOG\n");
    printf("0x46: BSL_CMD_POWEROFF_NOKEY\n");
    printf("0x47: BSL_CMD_WRITE_EFUSE\n");
    printf("0x48: BSL_CMD_READ_PARTITION_VALUE\n");
    printf("0x49: BSL_CMD_WRITE_PARTITION_VALUE\n");
    printf("0x50: BSL_CMD_WRITE_DOWNLOAD_TIMESTAMP\n");
    printf("0x51: BSL_CMD_PARTITION_SIGNATURE\n");
    printf("0x70: BSL_CMD_E_READ_MEM\n");
    printf("0x71: BSL_CMD_E_BL\n");
    printf("0x73: BSL_CMD_E_RPMB_PAGECOUNT\n");
    printf("0x74: BSL_CMD_E_RPMB_COUNTER\n");
    printf("0x75: BSL_CMD_E_RPMB_READ\n");
    printf("0x76: BSL_CMD_E_RPMB_WRITE\n");
    printf("0x78: BSL_CMD_E_EFUSE_READ\n");
    printf("0x79: BSL_CMD_E_PWN\n");
    printf("0x7A: BSL_CMD_E_CHECKPWN\n");
    printf("0xCC: BSL_CMD_SEND_FLAG / YCC_REP_SET_BL_SUCCESS\n");
    printf("0x7E: BSL_CMD_CHECK_BAUD\n");
    printf("0x7F: BSL_CMD_END_PROCESS\n");

    printf("\nResponse Codes:\n");
    printf("0x80: BSL_REP_ACK\n");
    printf("0x81: BSL_REP_VER\n");
    printf("0x82: BSL_REP_INVALID_CMD\n");
    printf("0x83: BSL_REP_UNKNOW_CMD\n");
    printf("0x84: BSL_REP_OPERATION_FAILED\n");
    printf("0x85: BSL_REP_NOT_SUPPORT_BAUDRATE\n");
    printf("0x86: BSL_REP_DOWN_NOT_START\n");
    printf("0x87: BSL_REP_DOWN_MULTI_START\n");
    printf("0x88: BSL_REP_DOWN_EARLY_END\n");
    printf("0x89: BSL_REP_DOWN_DEST_ERROR\n");
    printf("0x8A: BSL_REP_DOWN_SIZE_ERROR\n");
    printf("0x8B: BSL_REP_VERIFY_ERROR\n");
    printf("0x8C: BSL_REP_NOT_VERIFY\n");
    printf("0x8D: BSL_PHONE_NOT_ENOUGH_MEMORY\n");
    printf("0x8E: BSL_PHONE_WAIT_INPUT_TIMEOUT\n");
    printf("0x8F: BSL_PHONE_SUCCEED\n");
    printf("0x90: BSL_PHONE_VALID_BAUDRATE\n");
    printf("0x91: BSL_PHONE_REPEAT_CONTINUE\n");
    printf("0x92: BSL_PHONE_REPEAT_BREAK\n");
    printf("0x93: BSL_REP_READ_FLASH\n");
    printf("0x94: BSL_REP_READ_CHIP_TYPE\n");
    printf("0x95: BSL_REP_READ_NVITEM\n");
    printf("0x96: BSL_REP_INCOMPATIBLE_PARTITION\n");
    printf("0x97: BSL_REP_UNKNOWN_DEVICE\n");
    printf("0x98: BSL_REP_INVALID_DEVICE_SIZE\n");
    printf("0x99: BSL_REP_ILLEGAL_SDRAM\n");
    printf("0x9A: BSL_WRONG_SDRAM_PARAMETER\n");
    printf("0x9B: BSL_REP_READ_FLASH_INFO\n");
    printf("0x9C: BSL_REP_READ_SECTOR_SIZE\n");
    printf("0x9D: BSL_REP_READ_FLASH_TYPE\n");
    printf("0x9E: BSL_REP_READ_FLASH_UID\n");
    printf("0x9F: BSL_REP_READ_SOFTSIM_EID\n");
    printf("0xA0: BSL_ERROR_CHECKSUM\n");
    printf("0xA1: BSL_CHECKSUM_DIFF\n");
    printf("0xA2: BSL_WRITE_ERROR\n");
    printf("0xA3: BSL_CHIPID_NOT_MATCH\n");
    printf("0xA4: BSL_FLASH_CFG_ERROR\n");
    printf("0xA5: BSL_REP_DOWN_STL_SIZE_ERROR\n");
    printf("0xA7: BSL_REP_PHONE_IS_ROOTED\n");
    printf("0xAA: BSL_REP_SEC_VERIFY_ERROR\n");
    printf("0xAB: BSL_REP_READ_CHIP_UID\n");
    printf("0xAC: BSL_REP_NOT_ENABLE_WRITE_FLASH\n");
    printf("0xAD: BSL_REP_ENABLE_SECUREBOOT_ERROR\n");
    printf("0xAE: BSL_REP_IDENTIFY_START\n");
    printf("0xAF: BSL_REP_IDENTIFY_END\n");
    printf("0xB0: BSL_REP_READ_CU_REF\n");
    printf("0xB1: BSL_REP_READ_REFINFO\n");
    printf("0xB2: BSL_REP_CUST_DUMMY\n");
    printf("0xB3: BSL_REP_FLASH_WRITTEN_PROTECTION\n");
    printf("0xB4: BSL_REP_FLASH_INITIALIZING_FAIL\n");
    printf("0xB5: BSL_REP_RF_TRANSCEIVER_TYPE\n");
    printf("0xB6: BSL_REP_DDR_CHECK_ERROR\n");
    printf("0xB7: BSL_REP_SELF_REFRESH_ERROR\n");
    printf("0xB8: BSL_REP_READ_NAND_BLOCK_INFO\n");
    printf("0xB9: BSL_REP_RANDOM_DATA_ERROR\n");
    printf("0xBA: BSL_REP_READ_PARTITION\n");
    printf("0xBB: BSL_REP_DUMP_UBOOT_LOG\n");
    printf("0xBC: BSL_REP_READ_VCUR_DATA\n");
    printf("0xBD: BSL_REP_AUTH_M1_DATA\n");
    printf("0xBE: BSL_REP_READ_PARTITION_VALUE\n");
    printf("0xBF: BSL_REP_UNSUPPORT_PARTITION\n");
    printf("0xC0: BSL_REP_EMMC_CID_DATA\n");
    printf("0xD0: BSL_REP_MAGIC_ERROR\n");
    printf("0xD1: BSL_REP_REPARTITION_ERROR\n");
    printf("0xD2: BSL_REP_READ_FLASH_ERROR\n");
    printf("0xD3: BSL_REP_MALLOC_ERROR\n");
    printf("0xE0: BSL_REP_E_READ_MEM\n");
    printf("0xE1: BSL_REP_E_BL\n");
    printf("0xE3: BSL_REP_E_RPMB_PAGECOUNT\n");
    printf("0xE4: BSL_REP_E_RPMB_COUNTER\n");
    printf("0xE5: BSL_REP_E_RPMB_READ\n");
    printf("0xE8: BSL_REP_E_EFUSE_READ\n");
    printf("0xFE: BSL_REP_UNSUPPORTED_COMMAND\n");
    printf("0xFF: BSL_REP_LOG\n");
}

partition_t* partition_list_d(spdio_t* io)
{
    long long size;
    unsigned i, n = 0;
    FILE* fo = nullptr;
    partition_t* ptable = NEWN partition_t[128];
    if (ptable == nullptr) return nullptr;
    DEG_LOG(OP, "Reading partition table through compatibility method.");
    if (selected_ab < 0) select_ab(io);
    int verbose = io->verbose;
    io->verbose = -1;
    DBG_LOG("  0 %36s  %lldKB\n", "splloader", (long long)g_spl_size >> 10);
    for (i = 0; i < CommonPartitionsCount && n < 128; ++i)
    {
        const char* part = CommonPartitions[i];
        long long result = check_partition(io, part, 0);
        //exist

        if (result)
        {
            size = check_partition(io, part, 1);


            if (strcmp(part, "splloader") != 0)
            {
                strncpy(ptable[n].name, part, sizeof(ptable[n].name) - 1);
                ptable[n].name[sizeof(ptable[n].name) - 1] = '\0';
                ptable[n].size = size;
                n++;
            }
            if (strcmp(part, "splloader") != 0)
            {
                size = size >> 20;
                DBG_LOG("  %d %36s  %lldMB\n", n, part, size);
            }
        }
    }
    io->verbose = verbose;
    for (unsigned j = 0; j < n; j++)
    {
        if (!strcmp(ptable[j].name, "user_partition"))
        {
            DEG_LOG(I, "Normal partition list found on device, try to parse...");
            io->ptable = partition_list(io, &io->part_count);
            if (io->part_count)
            {
                DEG_LOG(I, "Parsed successfully, Compatibility-method mode disabled.");
                if (ptable) delete[] ptable;
                return nullptr;
            }
            else
            {
                DEG_LOG(I, "Parse failed, fall back to Compatibility-method mode.");
            }
        }
    }
    get_partition_info(io, "w_force", 1);
    if (gPartInfo.size)
    {
        DEG_LOG(W, "w_force partition detected in Compatibility-method mode, please check the partitions!");
        if (isHelperInit)
        {
            showWarningDialogSyncInThread(
                GTK_WINDOW(helper.getWidget("main_window")), _("Warning"),
                _("w_force partition detected in Compatibility-method mode, please check the partitions!"));
        }
    }
    DEG_LOG(I, "Compatibility-method mode will not save partition table xml automatically.");
    DEG_LOG(I, "You can get partition xml by `part_table` command manually.");
    DEG_LOG(I, "Total number of partitions: %d", n);
    DEG_LOG(W, "Compatibility-method may NOT list the partitions on device completely, please use with caution!");
    if (io->ptable) delete[] io->ptable;
    io->ptable = nullptr;
    io->part_count = 0;
    io->part_count_c = n;
    return ptable;
}

void add_partition(spdio_t* io, const char* name, long long size)
{
    partition_t* ptable = NEWN partition_t[128];
    if (ptable == nullptr) return;
    int k = io->part_count_c;
    if (k < 0 || k >= 128)
    {
        delete[] ptable;
        DEG_LOG(E, "partition table is full (max 128)");
        return;
    }
    if (io->part_count_c > 0 && !io->Cptable)
    {
        delete[] ptable;
        return;
    }
    for (int i = 0; i < io->part_count_c; i++)
    {
        strncpy(ptable[i].name, io->Cptable[i].name, sizeof(ptable[i].name) - 1);
        ptable[i].name[sizeof(ptable[i].name) - 1] = '\0'; // ȷ���ַ�����ֹ
        ptable[i].size = io->Cptable[i].size;
    }
    for (int i = 0; i < io->part_count_c; i++)
    {
        if (strcmp(io->Cptable[i].name, name) == 0)
        {
            DEG_LOG(W, "Partition %s already exists", name);
            delete[] ptable;
            return;
        }
    }
    strncpy(ptable[k].name, name, sizeof(ptable[k].name) - 1);
    ptable[k].name[sizeof(ptable[k].name) - 1] = '\0'; // ȷ���ַ�����ֹ
    ptable[k].size = size;
    if (io->Cptable)
    {
        delete[] io->Cptable;
    }
    io->Cptable = ptable;
    io->part_count_c++;
    DEG_LOG(I, "Partition %s added.", name);
    DEG_LOG(I, "You can get partition xml manually by `part_table` command.");
    DEG_LOG(I, "By default, the partition is added to the last position of the partition table.");
    DEG_LOG(I, "You may need to re-flash the firmware after repartitioning using this partition table.");
}

void repartition(spdio_t* io, const char* fn)
{
    uint8_t* buf = io->temp_buf;
    int n = scan_xml_partitions(io, fn, buf, 0xffff);
    if (n <= 0)
    {
        DEG_LOG(E, "repartition: no partition parsed from %s", fn ? fn : "(null)");
        return;
    }
    // print_mem(stderr, io->temp_buf, n * 0x4c);
    encode_msg_nocpy(io, BSL_CMD_REPARTITION, n * 0x4c);
    if (!send_and_check(io))
    {
        g_app_state.flash.gpt_failed = 0;
        // 设备已按这份表重建 GPT，内存表与设备重新一致
        g_app_state.flash.ptable_from_xml = false;
        // 重新读取设备 GPT，刷新 GUI 的 UUID 列 / 磁盘 GUID 显示
        gpt_refresh_cached_identity(io);
    }
    else
    {
        // Partition table write failed; drop force mode so it is not retried blindly.
        g_app_state.flash.g_w_force = 0;
    }
    if (check_partition(io, "userdata", 0))
    {
        for (int i = 0; i < io->part_count; i++)
        {
            if (strcmp(io->ptable[i].name, "userdata") == 0)
            {
                io->ptable[i].size = check_partition(io, "userdata", 1);
                break;
            }
        }
    }
}

void erase_partition(spdio_t* io, const char* name, int CMethod)
{
    double rtime = get_time();
    int timeout0 = io->timeout;
    char name0[36];
    if (!strcmp(name, "userdata"))
    {
        char* miscbuf = NEWN char[0x800];
        if (!miscbuf) ERR_EXIT("memory alloc failed\n");
        memset(miscbuf, 0, 0x800);
        strcpy(miscbuf, "boot-recovery");
        strcpy(miscbuf + 0x40, "recovery\n--wipe_data\n");
        w_mem_to_part_offset(io, "misc", 0, (uint8_t*)miscbuf, 0x800, 0x1000, CMethod);
        delete[](miscbuf);
        select_partition(io, "persist", 0, 0, BSL_CMD_ERASE_FLASH);
        strcpy(name0, "persist");
    }
    else if (!strcmp(name, "all"))
    {
        io->timeout = 100000;
        select_partition(io, "erase_all", 0xffffffff, 0, BSL_CMD_ERASE_FLASH);
        strcpy(name0, "erase_all");
    }
    else
    {
        select_partition(io, name, 0, 0, BSL_CMD_ERASE_FLASH);
        strcpy(name0, name);
    }
    if (!send_and_check(io))
    {
        double etime = get_time();
        double time_spent = etime - rtime;

        DEG_LOG(I, "Erase partition %s successfully", name0);
        DEG_LOG(I, "Cost time %.6f seconds", time_spent);
    }
    io->timeout = timeout0;
}
/**
 * 判断分区名后缀：
 *  - 以 "_a" 结尾 -> 返回 0
 *  - 以 "_b" 结尾 -> 返回 -1
 *  - 其他情况     -> 返回 1
 */
int checkPartitionSuffix(std::string_view name) {
    if (name.size() >= 2) {
        const std::string_view tail = name.substr(name.size() - 2);
        if (tail == "_a") return 0;
        if (tail == "_b") return -1;
    }
    return 1;
}

void load_partition(spdio_t* io, const char* name,
                    const char* fn, unsigned step, int CMethod)
{
    if (!check_partition(io, name, 0)) return;
    uint64_t offset, len, n64;
    unsigned mode64, n, step0 = step;
    int ret;
    EnhancedFile fi;
    double rtime = get_time();
    if (strstr(name, "runtimenv"))
    {
        erase_partition(io, name, CMethod);
        return;
    }
    if (strstr(name, "calinv") || strstr(name, "factorynv"))
    {
        DEG_LOG(W, "Partition %s is skipped (calinv/factorynv).", name);
        return;
    }
    DEG_LOG(OP, "Start to write partition %s", name);
    DEG_LOG(I, "Type CTRL + C to cancel...");
    start_signal();
    fi = oxfopen_enhanced(fn, "rb");
    if (!fi) ERR_EXIT("fopen(load) failed, please check if program has permission to read file in current dir.\n");

    uint8_t header[4], is_simg = 0;
    if (fi.read(header, 1, 4) != 4)
        ERR_EXIT("fread(load) failed\n");
    if (0xED26FF3A == *(uint32_t*)header) is_simg = 1;
    fi.seeko(0, SEEK_END);
    len = fi.tello();
    fi.seek(0, SEEK_SET);
    DEG_LOG(I, "File Size : 0x%llx", (long long)len);

    if (io->ptable)
    {
        for (int i = 0; i < io->part_count; i++)
        {
            if (strcmp(io->ptable[i].name, name) != 0) continue;
            long long psize = io->ptable[i].size;
            DEG_LOG(I, "Partition %s size: 0x%llx", name, (unsigned long long)psize);
            if (psize > 0 && (unsigned long long)psize < len)
            {
                DEG_LOG(W, "Image size 0x%llx exceeds partition size 0x%llx, the device may reject the tail.",
                        (unsigned long long)len, (unsigned long long)psize);
            }
            break;
        }
    }

    mode64 = len >> 32;
    select_partition(io, name, len, mode64, BSL_CMD_START_DATA);
    if (send_and_check(io)) { return; }
    if (isCancel) { return; }
    unsigned long long time_start = GetTickCount64();
    if (Da_Info.bSupportRawData)
    {
        if (!Da_Info.dwFlushSize)
        {
            DEG_LOG(W, "Raw data mode reported without a flush size, falling back to framed transfer.");
            Da_Info.bSupportRawData = 0;
            goto fallback_load;
        }
        if (Da_Info.bSupportRawData > 1)
        {
            encode_msg_nocpy(io, BSL_CMD_MIDST_RAW_START2, 0);
            if (send_and_check(io))
            {
                DEG_LOG(W, "Raw data mode (level 2) failed to start, falling back to framed transfer.");
                Da_Info.bSupportRawData = 0;
                goto fallback_load;
            }
        }
        unsigned flush_kb = Da_Info.dwFlushSize;
        // Never silently change the advertised block size: some FDL2 raw engines
        // desync when the host streams a different flush size than they report.
        if (flush_kb > 8192)
        {
            DEG_LOG(W, "Raw data flush size %u KB is unreasonable, falling back to framed transfer.", flush_kb);
            Da_Info.bSupportRawData = 0;
            goto fallback_load;
        }
        step = flush_kb << 10;
        // The default 3s BSL timeout is too tight for multi-MB raw bulk
        // transfers when the device stalls on flash (eMMC GC).
        int raw_timeout = io->timeout < 30000 ? 30000 : io->timeout;
        DEG_LOG(OP, "Raw data mode: level %u, %u KB per block, raw timeout %d ms",
                (unsigned)Da_Info.bSupportRawData, flush_kb, raw_timeout);
        uint8_t* rawbuf = NEWN uint8_t[step + 1];
        if (!rawbuf) ERR_EXIT("malloc failed\n");

        for (offset = 0; (n64 = len - offset); offset += n)
        {
            if (isCancel)
            {
                delete[](rawbuf);
                return;
            }
            n = (unsigned)(n64 > step ? step : n64);
            if (Da_Info.bSupportRawData == 1)
            {
                uint32_t* data = (uint32_t*)io->temp_buf;
                uint32_t t32 = offset >> 32;
                WRITE32_LE(data, offset);
                WRITE32_LE(data + 1, t32);
                WRITE32_LE(data + 2, n);
                encode_msg_nocpy(io, BSL_CMD_MIDST_RAW_START, 12);
                if (send_and_check(io))
                {
                    DEG_LOG(E, "raw data start rejected at offset 0x%llx", (unsigned long long)offset);
                    if (offset) break;
                    else
                    {
                        delete[](rawbuf);
                        step = step0;
                        Da_Info.bSupportRawData = 0;
                        goto fallback_load;
                    }
                }
            }
            if (fi.read(rawbuf, 1, n) != n) ERR_EXIT("fread(load) failed\n");
            int sent = usb_transport_send(spdio_get_transport(io), rawbuf, n, raw_timeout);
            if (io->verbose >= 1) DEG_LOG(OP, "send raw (%d)", n);
            if (sent != (int)n)
            {
                DEG_LOG(E, "raw data send failed (%d / %d)", sent, n);
                delete[](rawbuf);
                ERR_EXIT("raw data send failed at offset 0x%llx\n", (unsigned long long)offset);
            }
            if (is_simg) ret = recv_msg_timeout(io, 100000);
            else ret = recv_msg_timeout(io, 15000);
            if (!ret)
            {
                if (n == n64) ERR_EXIT("signature verification of \"%s\" failed or timeout reached\n", name);
                else ERR_EXIT("timeout reached\n");
            }
            if ((ret = recv_type(io)) != BSL_REP_ACK)
            {
                const char* rname = get_bsl_enum_name(ret);
                DEG_LOG(E, "raw data rejected at offset 0x%llx (%s : 0x%04x)", (unsigned long long)offset, rname, ret);
                break;
            }
            print_progress_bar(io, offset + n, len, time_start);
        }
        delete[](rawbuf);
        if (offset < len)
            ERR_EXIT("raw data write incomplete at offset 0x%llx\n", (unsigned long long)offset);
    }
    else
    {
fallback_load:
    for (offset = 0; (n64 = len - offset); offset += n)
    {
        if (isCancel) { return; }
        n = (unsigned)(n64 > step ? step : n64);
        if (fi.read(io->temp_buf, 1, n) != n)
            ERR_EXIT("fread(load) failed\n");
        encode_msg_nocpy(io, BSL_CMD_MIDST_DATA, n);
        send_msg(io);
        if (is_simg) ret = recv_msg_timeout(io, 100000);
        else ret = recv_msg_timeout(io, 15000);
        if (!ret)
        {
            if (n == n64) ERR_EXIT("Signature verification of \"%s\" failed or timeout reached\n", name);
            else ERR_EXIT("timeout reached\n");
        }
        if ((ret = recv_type(io)) != BSL_REP_ACK)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            break;
        }
        print_progress_bar(io, offset + n, len, time_start);
    }
    } // end of framed fallback
    encode_msg_nocpy(io, BSL_CMD_END_DATA, 0);
    if (!send_and_check(io))
    {
        double etime = get_time();
        double time_spent = etime - rtime;

        DEG_LOG(I, "Write partition %s successfully, target: 0x%llx, written: 0x%llx",
                name, (long long)len, (long long)offset);
        DEG_LOG(I, "Cost time %.6f seconds", time_spent);
    }
}

void load_partition_force(spdio_t* io, const int id, const char* fn, unsigned step, int CMethod)
{
    int i, j;
    char a;
    uint8_t* buf = io->temp_buf;
    double rtime = get_time();
    char name[] = "w_force";
    const char* part_name = CMethod ? (*(io->Cptable + id)).name : (*(io->ptable + id)).name;
    if (!check_partition(io, part_name, 0)) return;
    if (strstr(part_name, "calinv") || strstr(part_name, "factorynv"))
    {
        DEG_LOG(W, "Partition %s is skipped for force write due to potential risks.", part_name);
        return;
    } //skip calinv and factorynv
    if (g_app_state.flash.g_w_force == 1 && g_app_state.flash.selected_ab > 0)
    {
        size_t namelen = strlen(part_name);
        bool has_ab = (namelen > 2 && (strcmp(part_name + namelen - 2, "_a") == 0 || strcmp(
            part_name + namelen - 2, "_b") == 0));
        if (!has_ab)
        {
            load_partition(io, part_name, fn, step, CMethod);
            DEG_LOG(W, "Partition %s is skipped for force write as it's not an A/B partition.", part_name);
            return;
        }
    }
    else
    {
        const char* force_writelist[] = {"system", "super", "userdata"};
        int force_writelist_count = sizeof(force_writelist) / sizeof(force_writelist[0]);
        for (int i = 0; i < force_writelist_count; i++)
        {
            if (strcmp(part_name, force_writelist[i]) == 0)
            {
                load_partition(io, part_name, fn, step, CMethod);
                DEG_LOG(W, "Partition %s is skipped for force write as it's not in the force write list.", part_name);
                return;
            }
        }
    }
    if (!CMethod)
    {
        for (i = 0; i < io->part_count; i++)
        {
            memset(buf, 0, 36 * 2);
            if (i == id)
                for (j = 0; (a = name[j]); j++)
                    buf[j * 2] = a;
            else
                for (j = 0; (a = (*(io->ptable + i)).name[j]); j++)
                    buf[j * 2] = a;
            if (!j) ERR_EXIT("Empty partition name\n");
            if (i + 1 == io->part_count)
                WRITE32_LE(buf + 0x48, ~0);
            else
                WRITE32_LE(buf + 0x48, (*(io->ptable + i)).size >> 20);
            buf += 0x4c;
        }
        encode_msg_nocpy(io, BSL_CMD_REPARTITION, io->part_count * 0x4c);
        if (send_and_check(io))
        {
            g_app_state.flash.g_w_force = 0;
            return; //repart failed
        }
        load_partition(io, name, fn, step, CMethod);
        buf = io->temp_buf;
        for (i = 0; i < io->part_count; i++)
        {
            memset(buf, 0, 36 * 2);
            for (j = 0; (a = (*(io->ptable + i)).name[j]); j++)
                buf[j * 2] = a;
            if (!j) ERR_EXIT("Empty partition name\n");
            if (i + 1 == io->part_count)
                WRITE32_LE(buf + 0x48, ~0);
            else
                WRITE32_LE(buf + 0x48, (*(io->ptable + i)).size >> 20);
            buf += 0x4c;
        }
        encode_msg_nocpy(io, BSL_CMD_REPARTITION, io->part_count * 0x4c);
        if (!send_and_check(io))
        {
            double etime = get_time();
            double time_spent = etime - rtime;

            DEG_LOG(I, "Force write %s successfully", part_name);
            DEG_LOG(I, "Cost time %.6f seconds", time_spent);
        }
    }
    else
    {
        for (i = 0; i < io->part_count_c; i++)
        {
            memset(buf, 0, 36 * 2);
            if (i == id)
                for (j = 0; (a = name[j]); j++)
                    buf[j * 2] = a;
            else
                for (j = 0; (a = (*(io->Cptable + i)).name[j]); j++)
                    buf[j * 2] = a;
            if (!j) ERR_EXIT("Empty partition name\n");
            if (i + 1 == io->part_count_c)
                WRITE32_LE(buf + 0x48, ~0);
            else
                WRITE32_LE(buf + 0x48, (*(io->Cptable + i)).size >> 20);
            buf += 0x4c;
        }
        encode_msg_nocpy(io, BSL_CMD_REPARTITION, io->part_count_c * 0x4c);
        if (send_and_check(io))
        {
            g_app_state.flash.g_w_force = 0;
            return; //repart failed
        }
        load_partition(io, name, fn, step, CMethod);
        buf = io->temp_buf;
        for (i = 0; i < io->part_count_c; i++)
        {
            memset(buf, 0, 36 * 2);
            for (j = 0; (a = (*(io->Cptable + i)).name[j]); j++)
                buf[j * 2] = a;
            if (!j) ERR_EXIT("Empty partition name\n");
            if (i + 1 == io->part_count_c)
                WRITE32_LE(buf + 0x48, ~0);
            else
                WRITE32_LE(buf + 0x48, (*(io->Cptable + i)).size >> 20);
            buf += 0x4c;
        }
        encode_msg_nocpy(io, BSL_CMD_REPARTITION, io->part_count_c * 0x4c);
        if (!send_and_check(io))
        {
            double etime = get_time();
            double time_spent = etime - rtime;

            DEG_LOG(I, "Force write %s successfully", part_name);
            DEG_LOG(I, "Cost time %.6f seconds", time_spent);
        }
    }
}

unsigned short const crc16_table[256] = {
    0x0000, 0xC0C1, 0xC181, 0x0140, 0xC301, 0x03C0, 0x0280, 0xC241,
    0xC601, 0x06C0, 0x0780, 0xC741, 0x0500, 0xC5C1, 0xC481, 0x0440,
    0xCC01, 0x0CC0, 0x0D80, 0xCD41, 0x0F00, 0xCFC1, 0xCE81, 0x0E40,
    0x0A00, 0xCAC1, 0xCB81, 0x0B40, 0xC901, 0x09C0, 0x0880, 0xC841,
    0xD801, 0x18C0, 0x1980, 0xD941, 0x1B00, 0xDBC1, 0xDA81, 0x1A40,
    0x1E00, 0xDEC1, 0xDF81, 0x1F40, 0xDD01, 0x1DC0, 0x1C80, 0xDC41,
    0x1400, 0xD4C1, 0xD581, 0x1540, 0xD701, 0x17C0, 0x1680, 0xD641,
    0xD201, 0x12C0, 0x1380, 0xD341, 0x1100, 0xD1C1, 0xD081, 0x1040,
    0xF001, 0x30C0, 0x3180, 0xF141, 0x3300, 0xF3C1, 0xF281, 0x3240,
    0x3600, 0xF6C1, 0xF781, 0x3740, 0xF501, 0x35C0, 0x3480, 0xF441,
    0x3C00, 0xFCC1, 0xFD81, 0x3D40, 0xFF01, 0x3FC0, 0x3E80, 0xFE41,
    0xFA01, 0x3AC0, 0x3B80, 0xFB41, 0x3900, 0xF9C1, 0xF881, 0x3840,
    0x2800, 0xE8C1, 0xE981, 0x2940, 0xEB01, 0x2BC0, 0x2A80, 0xEA41,
    0xEE01, 0x2EC0, 0x2F80, 0xEF41, 0x2D00, 0xEDC1, 0xEC81, 0x2C40,
    0xE401, 0x24C0, 0x2580, 0xE541, 0x2700, 0xE7C1, 0xE681, 0x2640,
    0x2200, 0xE2C1, 0xE381, 0x2340, 0xE101, 0x21C0, 0x2080, 0xE041,
    0xA001, 0x60C0, 0x6180, 0xA141, 0x6300, 0xA3C1, 0xA281, 0x6240,
    0x6600, 0xA6C1, 0xA781, 0x6740, 0xA501, 0x65C0, 0x6480, 0xA441,
    0x6C00, 0xACC1, 0xAD81, 0x6D40, 0xAF01, 0x6FC0, 0x6E80, 0xAE41,
    0xAA01, 0x6AC0, 0x6B80, 0xAB41, 0x6900, 0xA9C1, 0xA881, 0x6840,
    0x7800, 0xB8C1, 0xB981, 0x7940, 0xBB01, 0x7BC0, 0x7A80, 0xBA41,
    0xBE01, 0x7EC0, 0x7F80, 0xBF41, 0x7D00, 0xBDC1, 0xBC81, 0x7C40,
    0xB401, 0x74C0, 0x7580, 0xB541, 0x7700, 0xB7C1, 0xB681, 0x7640,
    0x7200, 0xB2C1, 0xB381, 0x7340, 0xB101, 0x71C0, 0x7080, 0xB041,
    0x5000, 0x90C1, 0x9181, 0x5140, 0x9301, 0x53C0, 0x5280, 0x9241,
    0x9601, 0x56C0, 0x5780, 0x9741, 0x5500, 0x95C1, 0x9481, 0x5440,
    0x9C01, 0x5CC0, 0x5D80, 0x9D41, 0x5F00, 0x9FC1, 0x9E81, 0x5E40,
    0x5A00, 0x9AC1, 0x9B81, 0x5B40, 0x9901, 0x59C0, 0x5880, 0x9841,
    0x8801, 0x48C0, 0x4980, 0x8941, 0x4B00, 0x8BC1, 0x8A81, 0x4A40,
    0x4E00, 0x8EC1, 0x8F81, 0x4F40, 0x8D01, 0x4DC0, 0x4C80, 0x8C41,
    0x4400, 0x84C1, 0x8581, 0x4540, 0x8701, 0x47C0, 0x4680, 0x8641,
    0x8201, 0x42C0, 0x4380, 0x8341, 0x4100, 0x81C1, 0x8081, 0x4040
};

unsigned short crc16(unsigned short crc, unsigned char const* buffer, unsigned int len)
{
    while (len--)
        crc = (unsigned short)((crc >> 8) ^ (crc16_table[(crc ^ (*buffer++)) & 0xff]));
    return crc;
}

void load_nv_partition(spdio_t* io, const char* name,
                       const char* fn, unsigned step)
{
    double rtime = get_time();
    size_t offset, rsz;
    unsigned n;
    int ret;
    size_t len = 0, olen = 0;
    uint8_t* mem;
    uint16_t crc = 0;
    uint32_t cs = 0;

    mem = loadfile(fn, &olen, 0);
    if (!mem) ERR_EXIT("Load file(\"%s\") failed\n", fn);

    uint8_t* mem0 = mem;
    if (olen >= sizeof(uint32_t) && *(uint32_t*)mem == 0x4e56)
    {
        if (olen < 0x200)
        {
            DEG_LOG(E, "NV file too short for NAND header, skipped!");
            delete[](mem0);
            return;
        }
        mem += 0x200;
        olen -= 0x200;
    }
    len = sizeof(uint32_t);

    while (len + 4 < olen)
    {
        uint16_t tmp[2];
        memcpy(tmp, mem + len, sizeof(tmp));
        if (tmp[1] == 0 || len + tmp[1] > olen)
        {
            DEG_LOG(E, "Broken NV file at id %x!", tmp[0]);
            break;
        }
        len += sizeof(tmp) + tmp[1];
        len = (len + 3) & 0xFFFFFFFC;

        if (len + 2 > olen) break;
        if (*(uint16_t*)(mem + len) == 0xffff)
        {
            len += 8;
            break;
        }
    }
    // factorynv partition flashing removed since it's not safe, and the crc check is not necessary for other nv partitions
    /*
    if (strstr(name, "factorynv")){
        dump_partition(io, name, 0, 16, "nvcrc", 4096);
        uint8_t *crc_mem = loadfile("nvcrc", nullptr, 0);
        mem[0] = crc_mem[0];
        mem[1] = crc_mem[1];
        delete[](crc_mem);
    }
    else {
        crc = crc16(crc, mem + 2, len - 2);
        WRITE16_BE(mem, crc);
    }
    */
    crc = crc16(crc, mem + 2, len - 2);
    WRITE16_BE(mem, crc);
    for (offset = 0; offset < len; offset++) cs += mem[offset];
    DEG_LOG(I, "File size : 0x%zx", len);

    struct pkt
    {
        uint16_t name[36];
        uint32_t size, cs;
    } * pkt_ptr;
    pkt_ptr = (struct pkt*)io->temp_buf;
    ret = copy_to_wstr(pkt_ptr->name, 36, name);
    if (ret) ERR_EXIT("name too long\n");
    WRITE32_LE(&pkt_ptr->size, len);
    WRITE32_LE(&pkt_ptr->cs, cs);
    encode_msg_nocpy(io, BSL_CMD_START_DATA, sizeof(struct pkt));
    if (send_and_check(io))
    {
        delete[](mem0);
        return;
    }

    for (offset = 0; (rsz = len - offset); offset += n)
    {
        if (isCancel)
        {
            delete[](mem0);
            return;
        }
        n = rsz > step ? step : rsz;
        memcpy(io->temp_buf, &mem[offset], n);
        encode_msg_nocpy(io, BSL_CMD_MIDST_DATA, n);
        send_msg(io);
        ret = recv_msg_timeout(io, 15000);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = recv_type(io)) != BSL_REP_ACK)
        {
            const char* name = get_bsl_enum_name(ret);
            DEG_LOG(E, "unexpected response (%s : 0x%04x)", name, ret);
            break;
        }
    }
    delete[](mem0);
    encode_msg_nocpy(io, BSL_CMD_END_DATA, 0);
    if (!send_and_check(io))
    {
        double etime = get_time();
        double t = etime - rtime;

        DEG_LOG(I, "Write NV partition %s successfully, target: 0x%llx, written: 0x%llx\n",
                name, (long long)len, (long long)offset);
        DEG_LOG(I, "Cost time %.6f seconds", t);
    }
}

void load_merged_nv(spdio_t* io, const char* name, const uint8_t* data, size_t size, unsigned step)
{
    if (!data || !size) return;
    // 合并结果写入系统临时文件，再用文件版加载器写回；临时文件随 TempFile 删除。
    TempFile merged = write_buffer_to_temp(data, size, "nv_merge");
    if (merged.empty())
    {
        DEG_LOG(E, "load_merged_nv: write temp file failed");
        return;
    }
    load_nv_partition(io, name, merged.c_str(), step);
}
bool showCanceled = true;
void signal_handler(int sig)
{
    (void)sig;
    //Cancallation handler
    isCancel = 1;
    signal(SIGINT, SIG_DFL);
    if (showCanceled) DBG_LOG("\nCancelled.\n");
}

double get_time()
{
#if defined(_WIN32) || defined(_WIN64)
    // Windows ʵ��
    static LARGE_INTEGER frequency;
    static int initialized = 0;
    if (!initialized)
    {
        QueryPerformanceFrequency(&frequency);
        initialized = 1;
    }

    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / frequency.QuadPart;
#else
    // Unix-like ϵͳʵ��
    struct timespec ts;
#ifdef CLOCK_MONOTONIC
    clock_gettime(CLOCK_MONOTONIC, &ts);
#else
    // ���÷�����ʹ�ýϵ;��ȵ� clock()
    return (double)clock() / CLOCKS_PER_SEC;
#endif
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

void find_partition_size_new(spdio_t* io, const char* name, unsigned long long* offset_ptr)
{
    int ret;
    char* name_tmp = NEWN char[strlen(name) + 5 + 1];
    if (name_tmp == nullptr) return;
    snprintf(name_tmp, strlen(name) + 5 + 1, "%s_size", name);
    select_partition(io, name_tmp, 0x80, 0, BSL_CMD_READ_START);
    delete[](name_tmp);
    if (send_and_check(io))
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return;
    }

    //uint32_t data[2] = { 0x80,0 };
    uint32_t* data = (uint32_t*)io->temp_buf;
    WRITE32_LE(data, 0x80);
    WRITE32_LE(data + 1, 0);
    encode_msg_nocpy(io, BSL_CMD_READ_MIDST, 8);
    send_msg(io);
    ret = recv_msg(io);
    if (!ret) ERR_EXIT("timeout reached\n");
    if (recv_type(io) == BSL_REP_READ_FLASH)
    {
        ret = sscanf((char*)(io->raw_buf + 4), "size:%*[^:]: 0x%llx", offset_ptr);
        if (ret != 1) ret = sscanf((char*)(io->raw_buf + 4), "partition %*s total size: 0x%llx", offset_ptr); // new lk
        DEG_LOG(I, "Partition size of device: %s, 0x%llx\n", name, *offset_ptr);
    }
    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);
}

uint64_t check_partition(spdio_t* io, const char* name, int need_size)
{
    uint32_t t32;
    uint64_t n64;
    unsigned long long offset = 0; //uint64_t differs between platforms
    int ret, i, end = 20;
    char name_tmp[36];

    if (selected_ab > 0 && strcmp(name, "uboot") == 0) return 0;
    if (strstr(name, "fixnv"))
    {
        if (selected_ab > 0)
        {
            size_t namelen = strlen(name);
            if (strcmp(name + namelen - 2, "_a") && strcmp(name + namelen - 2, "_b")) return 0;
        }
        strcpy(name_tmp, name);
        char* dot = strrchr(name_tmp, '1');
        if (dot != nullptr) *dot = '2';
        name = name_tmp;
    }
    else if (strstr(name, "runtimenv"))
    {
        size_t namelen = strlen(name);
        if (0 == strcmp(name + namelen - 2, "_a") || 0 == strcmp(name + namelen - 2, "_b")) return 0;
        strcpy(name_tmp, name);
        char* dot = strrchr(name_tmp, '1');
        if (dot != nullptr) *dot = '2';
        name = name_tmp;
    }
    // factorynv has no vab partition, but not supported to flash.
    else if (strstr(name, "factorynv"))
    {
        if (selected_ab > 0)
        {
            size_t namelen = strlen(name);
            if ((strcmp(name + namelen - 2, "_a") == 0) || (strcmp(name + namelen - 2, "_b") == 0)) return 0;
        }
    }
    else if (strstr(name, "downloadnv"))
    {
        if (selected_ab > 0)
        {
            size_t namelen = strlen(name);
            if (strcmp(name + namelen - 2, "_a") && strcmp(name + namelen - 2, "_b")) return 0;
        }
    }
    if (selected_ab > 0)
    {
        find_partition_size_new(io, name, &offset);
        if (offset)
        {
            if (need_size) return offset;
            else return 1;
        }
    }

    select_partition(io, name, 0x8, 0, BSL_CMD_READ_START);
    if (send_and_check(io))
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        return 0;
    }

    //uint32_t data[2] = { 0x8, 0 };
    uint32_t* data = (uint32_t*)io->temp_buf;
    WRITE32_LE(data, 8);
    WRITE32_LE(data + 1, 0);
    encode_msg_nocpy(io, BSL_CMD_READ_MIDST, 8);

    send_msg(io);
    ret = recv_msg(io);
    if (!ret) ERR_EXIT("timeout reached\n");
    if (recv_type(io) == BSL_REP_READ_FLASH) ret = 1;
    else ret = 0;
    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);
    if (0 == ret || 0 == need_size) return ret;

    int incrementing = 1;
    select_partition(io, name, 0xffffffff, 0, BSL_CMD_READ_START);
    if (send_and_check(io))
    {
        //NAND flash !!!
        end = 10;
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        for (i = 21; i >= end;)
        {
            n64 = offset + (1ll << i) - (1ll << end);
            select_partition(io, name, n64, 0, BSL_CMD_READ_START);
            send_msg(io);
            ret = recv_msg(io);
            if (!ret) ERR_EXIT("timeout reached\n");
            ret = recv_type(io);
            if (incrementing)
            {
                if (ret != BSL_REP_ACK)
                {
                    offset += 1ll << (i - 1);
                    i -= 2;
                    incrementing = 0;
                }
                else i++;
            }
            else
            {
                if (ret == BSL_REP_ACK) offset += (1ll << i);
                i--;
            }
            encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
            send_and_check(io);
        }
        offset -= (1ll << end);
    }
    else
    {
        for (i = 21; i >= end;)
        {
            uint32_t* data = (uint32_t*)io->temp_buf;
            n64 = offset + (1ll << i) - (1ll << end);
            WRITE32_LE(data, 4);
            WRITE32_LE(data + 1, n64);
            t32 = n64 >> 32;
            WRITE32_LE(data + 2, t32);

            encode_msg_nocpy(io, BSL_CMD_READ_MIDST, 12);
            send_msg(io);
            ret = recv_msg(io);
            if (!ret) ERR_EXIT("timeout reached\n");
            ret = recv_type(io);
            if (incrementing)
            {
                if (ret != BSL_REP_READ_FLASH)
                {
                    offset += 1ll << (i - 1);
                    i -= 2;
                    incrementing = 0;
                }
                else i++;
            }
            else
            {
                if (ret == BSL_REP_READ_FLASH) offset += (1ll << i);
                i--;
            }
        }
    }
    // NAND detection
    if (end == 10)
    {
        Da_Info.dwStorageType = 0x101;
        DEG_LOG(I, "Storage is nand.");
        if (isHelperInit) gui_idle_call([]()
        {
            helper.setLabelText(helper.getWidget("storage_mode"), "Nand");
        });
    }
    if (io->verbose != -1) DEG_LOG(I, "Partition check: %s, size : 0x%llx", name, offset);
    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);
    return offset;
}

void get_partition_info(spdio_t* io, const char* name, int need_size)
{
    int i;
    char name_ab[36];
    int verbose = io->verbose;
    io->verbose = 0;

    if (isdigit(name[0]))
    {
        i = atoi(name);
        if (i == 0)
        {
            strcpy(gPartInfo.name, "splloader");
            gPartInfo.size = (long long)g_spl_size;
            io->verbose = verbose;
            return;
        }
        if (g_app_state.flash.gpt_failed == 1) io->ptable = partition_list(io, &io->part_count);
        if (i > io->part_count)
        {
            DEG_LOG(E, "part not exist: %s", name);
            gPartInfo.size = 0;
            io->verbose = verbose;
            return;
        }
        strcpy(gPartInfo.name, (*(io->ptable + i - 1)).name);
        gPartInfo.size = (*(io->ptable + i - 1)).size;
        io->verbose = verbose;
        return;
    }

    if (!strncmp(name, "splloader", 9))
    {
        strcpy(gPartInfo.name, name);
        gPartInfo.size = g_spl_size ? (long long)g_spl_size : check_partition(io, name, 1);
        if (!g_spl_size) g_spl_size = gPartInfo.size;
        io->verbose = verbose;
        return;
    }
    if (io->part_count && io->ptable && strcmp(name, "w_force") != 0)
    {
        if (selected_ab > 0) snprintf(name_ab, sizeof(name_ab), "%s_%c", name, 96 + selected_ab);
        for (i = 0; i < io->part_count; i++)
        {
            if (!strcmp(name, (*(io->ptable + i)).name)) break;
            if (selected_ab > 0 && !strcmp(name_ab, (*(io->ptable + i)).name))
            {
                name = name_ab;
                break;
            }
        }
        if (i < io->part_count)
        {
            strcpy(gPartInfo.name, name);
            gPartInfo.size = (*(io->ptable + i)).size;
        }
        else gPartInfo.size = 0;
        io->verbose = verbose;
        return;
    }
    else if (io->part_count_c && io->Cptable && strcmp(name, "w_force") != 0)
    {
        if (selected_ab > 0) snprintf(name_ab, sizeof(name_ab), "%s_%c", name, 96 + selected_ab);
        for (i = 0; i < io->part_count_c; i++)
        {
            if (!strcmp(name, (*(io->Cptable + i)).name)) break;
            if (selected_ab > 0 && !strcmp(name_ab, (*(io->Cptable + i)).name))
            {
                name = name_ab;
                break;
            }
        }
        if (i < io->part_count_c)
        {
            strcpy(gPartInfo.name, name);
            gPartInfo.size = (*(io->Cptable + i)).size;
        }
        else gPartInfo.size = 0;
        io->verbose = verbose;
        return;
    }

    if (selected_ab < 0) select_ab(io);
    gPartInfo.size = check_partition(io, name, need_size);
    if (!gPartInfo.size && selected_ab > 0 && strcmp(name, "w_force") != 0)
    {
        snprintf(name_ab, sizeof(name_ab), "%s_%c", name, 96 + selected_ab);
        gPartInfo.size = check_partition(io, name_ab, need_size);
        name = name_ab;
    }
    if (!gPartInfo.size)
    {
        DEG_LOG(E, "part not exist: %s", name);
        io->verbose = verbose;
        return;
    }
    strcpy(gPartInfo.name, name);
    io->verbose = verbose;
}

uint64_t str_to_size(const char* str)
{
    char* end;
    int shl = 0;
    uint64_t n;
    n = strtoull(str, &end, 0);
    if (*end)
    {
        char suffix = tolower(*end);
        if (suffix == 'k') shl = 10;
        else if (suffix == 'm') shl = 20;
        else if (suffix == 'g') shl = 30;
        else ERR_EXIT("unknown size suffix\n");
    }
    if (shl)
    {
        int64_t tmp = n;
        tmp >>= 63 - shl;
        if (tmp && ~tmp)
            ERR_EXIT("size overflow on multiply\n");
    }
    return n << shl;
}

uint64_t str_to_size_ubi(const char* str, int* nand_info)
{
    if (strncmp(str, "ubi", 3)) return str_to_size(str);
    else
    {
        char* end;
        uint64_t n;
        n = strtoull(&str[3], &end, 0);
        if (*end)
        {
            char suffix = tolower(*end);
            if (suffix == 'm')
            {
                int block = (int)(n * (1024 / nand_info[2]) + n * (1024 / nand_info[2]) / (512 / nand_info[1]) + 1);
                return 1024 * (nand_info[2] - 2 * nand_info[0]) * block;
            }
            else
            {
                DEG_LOG(W, "Only support mb as unit, will not treat kb/gb as ubi size");
                return str_to_size(&str[3]);
            }
        }
        else return n;
    }
}

void start_signal()
{
    signal(SIGINT, signal_handler);
    isCancel = 0;
}

void dump_partitions(spdio_t* io, const char* fn, int* nand_info, unsigned step)
{
    // 1. 解析 XML 文件
    auto doc = xmlutil::loadFile(fn);
    if (!doc)
    {
        ERR_EXIT("Failed to parse XML file\n");
    }

    xmlNodePtr root = xmlDocGetRootElement(doc.get());
    if (!root)
    {
        ERR_EXIT("Failed to parse XML file\n");
    }

    // 2. 查找 <Partitions>（唯一）
    std::vector<xmlNodePtr> partitionsNodes;
    xmlutil::collectDescendants(root, "Partitions", partitionsNodes);

    if (partitionsNodes.empty())
    {
        ERR_EXIT("No <Partitions> element found\n");
    }
    if (partitionsNodes.size() > 1)
    {
        ERR_EXIT("xml: more than one partition lists\n");
    }

    xmlNodePtr partitions = partitionsNodes[0];
    auto partitionNodes = xmlutil::children(partitions, "Partition");

    // 3. 动态分配分区数组（与原函数一致）
    partition_t* partitionsArr = NEWN partition_t[128];
    int found = 0;

    for (xmlNodePtr partNode : partitionNodes)
    {
        if (found >= 128) break;

        std::string id = xmlutil::prop(partNode, "id");
        if (id.empty())
        {
            delete[] partitionsArr;
            ERR_EXIT("Partition missing id attribute\n");
        }

        std::string sizeStr = xmlutil::prop(partNode, "size");
        if (sizeStr.empty())
        {
            delete[] partitionsArr;
            ERR_EXIT("Partition missing size attribute\n");
        }

        char* endptr = nullptr;
        long long size = strtoll(sizeStr.c_str(), &endptr, 0);
        if (*endptr != '\0' && !isspace(static_cast<unsigned char>(*endptr)))
        {
            delete[] partitionsArr;
            ERR_EXIT("Invalid size value\n");
        }

        strncpy(partitionsArr[found].name, id.c_str(),
                sizeof(partitionsArr[found].name) - 1);
        partitionsArr[found].name[sizeof(partitionsArr[found].name) - 1] = '\0';
        partitionsArr[found].size = size;
        found++;
    }

    // ---------- 以下逻辑与原函数完全一致 ----------
    int ubi = 0;
    if (!strncmp(fn, "ubi", 3)) ubi = 1;

    for (int i = 0; i < found; i++)
    {
        if (isCancel) { delete[] partitionsArr; return; }

        DBG_LOG("Partition %d: name=%s, size=%llim\n",
                i + 1, partitionsArr[i].name, partitionsArr[i].size);
        if (!strncmp(partitionsArr[i].name, "userdata", 8)) continue;

        get_partition_info(io, partitionsArr[i].name, 0);
        if (!gPartInfo.size) continue;

        long long finalSize = 0;
        if (!strncmp(partitionsArr[i].name, "splloader", 9))
        {
            finalSize = (long long)g_spl_size;
        }
        else if (0xffffffff == partitionsArr[i].size)
        {
            finalSize = check_partition(io, gPartInfo.name, 1);
        }
        else if (ubi)
        {
            int block = (int)(partitionsArr[i].size * (1024 / nand_info[2])
                              + partitionsArr[i].size * (1024 / nand_info[2])
                              / (512 / nand_info[1]) + 1);
            finalSize = 1024 * (nand_info[2] - 2 * nand_info[0]) * block;
        }
        else
        {
            finalSize = partitionsArr[i].size << 20;
        }
        gPartInfo.size = finalSize;

        char dfile[40];
        snprintf(dfile, sizeof(dfile), "%s.bin", partitionsArr[i].name);
        dump_partition(io, gPartInfo.name, 0, gPartInfo.size, dfile, step);
    }

    if (selected_ab > 0)
    {
        DBG_LOG("saving slot info\n");
        dump_partition(io, "misc", 0, 1048576, "misc.bin", step);
    }

    // 保存原始 dump list（磁盘上的字节原样回写）
    if (!save_path.empty())
    {
        DEG_LOG(OP, "Saving dump list");
        size_t size = 0;
        char* src = (char*)loadfile(fn, &size, 1);
        if (src)
        {
            // 与 C 版一致：把清单按原文件名复制到输出目录
            // （my_oxfopen_enhanced 会取 basename 并拼到 savepath 下）。
            EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
            if (fo)
            {
                fo.write(src, 1, size);
            }
            else
            {
                DEG_LOG(W, "Create dump list failed, skipped.");
            }
            delete[] src;
        }
        else
        {
            DEG_LOG(W, "Failed to reload original XML for saving.");
        }
    }

    delete[] partitionsArr;
}

int ab_compare_slots(const slot_metadata* a, const slot_metadata* b);

static inline bool iequals(const std::string& a, const std::string& b)
{
    return a.size() == b.size() &&
        std::equal(a.begin(), a.end(), b.begin(),
                   [](char a, char b)
                   {
                       return std::tolower(static_cast<unsigned char>(a)) ==
                           std::tolower(static_cast<unsigned char>(b));
                   });
}

std::string case_part(const std::vector<std::string>& partitions,
                      const std::string& partitionName,
                      spdio_t* io)
{
    // 1. 先找精确匹配（区分大小写）
    auto exact_it = std::find(partitions.begin(), partitions.end(), partitionName);
    if (exact_it != partitions.end())
    {
        return partitionName;
    }

    // 2. 精确匹配找不到，找不区分大小写的匹配
    auto case_insensitive_it = std::find_if(partitions.begin(), partitions.end(),
                                            [&partitionName](const std::string& s)
                                            {
                                                return iequals(s, partitionName);
                                            });

    if (case_insensitive_it != partitions.end())
    {
        DEG_LOG(W, "Warning: File name '%s' does not match case of existing partition '%s'. Using '%s'.",
                partitionName.c_str(), case_insensitive_it->c_str(), case_insensitive_it->c_str());
        return *case_insensitive_it;
    }

    // 3. 从 io->ptable 中查找
    for (int i = 0; i < io->part_count; ++i)
    {
        if (partitionName == io->ptable[i].name)
        {
            return partitionName;
        }
    }
    for (int i = 0; i < io->part_count; ++i)
    {
        if (iequals(partitionName, io->ptable[i].name))
        {
            DEG_LOG(W, "Warning: File name '%s' does not match case of existing partition '%s'. Using '%s'.",
                    partitionName.c_str(), io->ptable[i].name, io->ptable[i].name);
            return io->ptable[i].name;
        }
    }

    // 4. 从 io->Cptable 中查找
    for (int i = 0; i < io->part_count_c; ++i)
    {
        if (partitionName == io->Cptable[i].name)
        {
            return partitionName;
        }
    }
    for (int i = 0; i < io->part_count_c; ++i)
    {
        if (iequals(partitionName, io->Cptable[i].name))
        {
            DEG_LOG(W, "Warning: File name '%s' does not match case of existing partition '%s'. Using '%s'.",
                    partitionName.c_str(), io->Cptable[i].name, io->Cptable[i].name);
            return io->Cptable[i].name;
        }
    }

    return "";
}

int get_nvlist_xml(spdio_t* io, const char* fn)
{
    // 1. 解析 XML 文件
    xmlutil::DocPtr doc = xmlutil::loadFile(fn);
    if (!doc)
    {
        if (io->verbose) DEG_LOG(E, "Error: parse XML file %s failed", fn);
        return 0;
    }

    xmlNodePtr root = xmlutil::root(doc.get());
    if (!root)
    {
        if (io->verbose) DEG_LOG(E, "Error: parse XML file %s failed", fn);
        return 0;
    }

    // 2. 分配并清零 nvid_list
    if (!io->nvid_list)
    {
        io->nvid_list = NEWN int[0x10000];
    }
    if (!io->nvid_list)
    {
        DEG_LOG(E, "malloc failed");
        return 0;
    }
    if (!io->nv_continue)
    {
        io->nv_continue = NEWN uint8_t[0x10000];
    }
    if (!io->nv_continue)
    {
        DEG_LOG(E, "malloc failed");
        return 0;
    }
    memset(io->nvid_list, 0, 0x10000 * sizeof(int));
    memset(io->nv_continue, 0, 0x10000);
    if (!io->nv_names)
    {
        io->nv_names = (nv_name_entry_t*)calloc(NV_NAME_MAX_ITEMS, sizeof(nv_name_entry_t));
    }
    io->nv_name_count = 0;

    // 3. 产品级 <NVBackup backup="0">：本次不做 NV 备份/合并
    auto nvBackups = xmlutil::descendants(root, "NVBackup");
    if (!nvBackups.empty() && xmlutil::prop(nvBackups.front(), "backup") == "0")
    {
        if (io->verbose) DEG_LOG(I, "NVBackup backup=0, NV merge disabled by XML");
        return 0;
    }

    // 4. 查找所有 <NVItem>（任意嵌套）
    auto nvItems = xmlutil::descendants(root, "NVItem");
    if (nvItems.empty())
    {
        if (io->verbose) DEG_LOG(W, "can't find NVItem from input");
    }

    // 5. 遍历每个 NVItem：按 backup 属性与 BackupFlag/NVFlag 过滤
    //    - <NVItem backup="0">：该项不备份/不合并
    //    - <BackupFlag use="0">：不使用 flag，按默认“保留旧值”处理
    //    - <NVFlag name="Replace" check="1">：RD 里 bOldReplaceNew 是 UNUSED_ALWAYS，
    //      实际不生效（始终保留旧值）；这里与其保持一致，仅在 verbose 下提示
    for (xmlNodePtr nvItem : nvItems)
    {
        if (xmlutil::prop(nvItem, "backup") == "0")
        {
            if (io->verbose) DEG_LOG(I, "NVItem backup=0, skipped");
            continue;
        }

        // Replace 在 RD 的 preserve 函数中被忽略（UNUSED_ALWAYS），保持同样行为；
        // Continue=1 对应 RD 的 bContinue：设备上缺该项时容忍（不中断合并）。
        bool continue_missing = false;
        for (xmlNodePtr bf : xmlutil::children(nvItem, "BackupFlag"))
        {
            if (xmlutil::prop(bf, "use") == "0") continue;
            for (xmlNodePtr flag : xmlutil::children(bf, "NVFlag"))
            {
                const std::string name = xmlutil::prop(flag, "name");
                if (xmlutil::prop(flag, "check") != "1") continue;
                if (name == "Replace" && io->verbose)
                {
                    DEG_LOG(I, "NVItem Replace=1 ignored (RD behavior: old value wins)");
                }
                else if (name == "Continue")
                {
                    continue_missing = true;
                }
            }
        }

        xmlNodePtr idNode = xmlutil::firstChild(nvItem, "ID");
        if (!idNode) continue;

        // childText 内部已做 trim（取子元素文本并去首尾空白）
        std::string trimmed = xmlutil::childText(nvItem, "ID");
        if (trimmed.empty()) continue;

        long id = strtol(trimmed.c_str(), nullptr, 0);
        const std::string item_name = xmlutil::prop(nvItem, "name");
        if (id >= 0 && id < 0x10000)
        {
            io->nvid_list[id] = 1;
            if (continue_missing) io->nv_continue[id] = 1;
            if (io->nv_names && io->nv_name_count < NV_NAME_MAX_ITEMS)
            {
                nv_name_entry_t& e = io->nv_names[io->nv_name_count++];
                e.id = (uint16_t)id;
                std::snprintf(e.name, sizeof(e.name), "%s", item_name.c_str());
            }
            if (io->verbose) printf("saved id 0x%lX to list\n", id);
        }
        else if (!item_name.empty() && io->nv_names &&
                 io->nv_name_count < NV_NAME_MAX_ITEMS)
        {
            // ID 是 0xFFFF/0xFFFFFFFF 这类占位值（例如 IMEI）：只记名字，
            // 由合并阶段按名字处理（RD 用 m_aIMEIID 展开成多个 ID）。
            nv_name_entry_t& e = io->nv_names[io->nv_name_count++];
            e.id = 0xFFFF;
            std::snprintf(e.name, sizeof(e.name), "%s", item_name.c_str());
            if (io->verbose) printf("saved placeholder item \"%s\"\n", item_name.c_str());
        }
    }

    // 6. 强制添加固定 ID（与原函数完全一致）
    io->nvid_list[5]      = 1;
    io->nvid_list[0x179]  = 1;
    io->nvid_list[0x186]  = 1;
    io->nvid_list[0x1e4]  = 1;
    io->nvid_list[2]      = 1;
    io->nvid_list[0x516]  = 1;
    io->nvid_list[0x12d]  = 1;
    io->nvid_list[0x9c4]  = 1;

    return 1;
}

int get_nvlist_cfg(spdio_t* io, char* fn)
{
    char line[512];
    unsigned int id = 0;
    EnhancedFile cfg_fd = my_oxfopen_enhanced(fn, "rb");

    if (!cfg_fd) return 0;
    if (!io->nvid_list)
    {
        io->nvid_list = NEWN int[0x10000];
    }
    if (!io->nvid_list) ERR_EXIT("malloc failed\n");
    if (!io->nv_continue)
    {
        io->nv_continue = NEWN uint8_t[0x10000];
    }
    if (!io->nv_continue) ERR_EXIT("malloc failed\n");
    memset(io->nvid_list, 0, 0x10000 * sizeof(int));
    memset(io->nv_continue, 0, 0x10000);
    io->nv_name_count = 0;  // cfg 模式没有 <NVItem> 名字，按 ID 通用拷贝
    while (cfg_fd.gets(line, sizeof(line)))
    {
        if (line[0] == '#' || line[0] == '\0') continue;
        if (-1 == sscanf(line, "%*s %x", &id)) continue;
        if (id >= 0x10000) continue; // 防止越界写入 nvid_list
        io->nvid_list[id] = 1;
        if (io->verbose)
            DBG_LOG("saved id 0x%X to list\n", id);
    }
    io->nvid_list[5] = 1;
    io->nvid_list[0x179] = 1;
    io->nvid_list[0x186] = 1;
    io->nvid_list[0x1e4] = 1;
    io->nvid_list[2] = 1;
    io->nvid_list[0x516] = 1;
    io->nvid_list[0x12d] = 1;
    io->nvid_list[0x9c4] = 1;
    return 1;
}

void merge_nv(spdio_t* io, const uint8_t* a, size_t a_size, const uint8_t* b,
              size_t b_size, uint8_t* c, size_t c_cap, size_t* c_size)
{
    if (c_size) *c_size = 0;
    if (!c || c_cap < 4) return;
    if (!a || a_size < 4) return;

    NVEntry* nvid_list_offset = NEWN NVEntry[0x10000];
    if (!nvid_list_offset) ERR_EXIT("malloc failed\n");
    memset(nvid_list_offset, 0, 0x10000 * sizeof(NVEntry));

    // 安全写入 2 字节（避免未对齐）
    auto write16 = [](uint8_t* dst, uint16_t val)
    {
        memcpy(dst, &val, sizeof(val));
    };

    uint8_t* c_ptr = c;
    uint8_t* const c_end = c + c_cap;
    // 返回可写入 need 字节的起始地址；容量不足时返回 nullptr。
    auto reserve = [&](size_t need) -> uint8_t*
    {
        if ((size_t)(c_end - c_ptr) >= need) return c_ptr;
        return nullptr;
    };

    // 解析 a，构建偏移表
    size_t pos = 4;
    if (*(const uint32_t*)a == 0x4e56) pos += 0x200;

    while (pos + 4 <= a_size)
    {
        uint16_t type = *(const uint16_t*)(a + pos);
        uint16_t length = *(const uint16_t*)(a + pos + 2);
        pos += 4;

        if (length == 0 || pos + length > a_size)
        {
            break; // 无效条目，停止解析
        }

        nvid_list_offset[type].length = length;
        nvid_list_offset[type].offset = pos;
        pos += length;

        pos = (pos + 3) & ~(size_t)3;

        if (pos + 2 <= a_size && *(const uint16_t*)(a + pos) == 0xffff) break;
    }

    if (!b || b_size < 4)
    {
        delete[] nvid_list_offset;
        return;
    }

    // 合并输出
    pos = 4;
    if (*(const uint32_t*)b == 0x4e56) pos += 0x200;
    {
        uint8_t* dst = reserve(4);
        if (!dst)
        {
            DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
            delete[] nvid_list_offset;
            ERR_EXIT("merge_nv: output buffer too small\n");
        }
        memcpy(dst, b + pos - 4, 4);
        c_ptr = dst + 4;
    }

    while (pos + 4 <= b_size)
    {
        uint16_t type = *(const uint16_t*)(b + pos);
        uint16_t length = *(const uint16_t*)(b + pos + 2);
        pos += 4;
        if (pos + length > b_size) break;

        // 如果 a 中该 type 有效且需要覆盖（io->nvid_list[type] 为真）
        bool from_a = io->nvid_list && io->nvid_list[type] && nvid_list_offset[type].length > 0;
        size_t entry_len = from_a ? (size_t)nvid_list_offset[type].length : (size_t)length;

        uint8_t* dst = reserve(4 + entry_len);
        if (!dst)
        {
            DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
            delete[] nvid_list_offset;
            ERR_EXIT("merge_nv: output buffer too small\n");
        }
        if (from_a)
        {
            // 使用 a 中的条目覆盖 b 的条目
            write16(dst, type);
            write16(dst + 2, nvid_list_offset[type].length);
            memcpy(dst + 4, a + nvid_list_offset[type].offset,
                   nvid_list_offset[type].length);
        }
        else
        {
            // 保留 b 中的条目
            memcpy(dst, b + pos - 4, 4 + length);
        }
        c_ptr = dst + 4 + entry_len;

        nvid_list_offset[type].saved = 1;
        pos += length;

        // 复制 b 中的对齐填充（保持布局不变）
        uint32_t doffset = (uint32_t)(((pos + 3) & ~(size_t)3) - pos);
        uint8_t* pad = reserve(doffset);
        if (!pad)
        {
            DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
            delete[] nvid_list_offset;
            ERR_EXIT("merge_nv: output buffer too small\n");
        }
        if (doffset) memcpy(pad, b + pos, doffset);
        pos += doffset;
        c_ptr = pad + doffset;

        if (pos + 2 <= b_size && *(const uint16_t*)(b + pos) == 0xffff) break;
    }

    // 追加 a 中独有的条目（无论 a 解析是否出错，已解析的有效条目仍会被追加）
    for (int i = 0; i < 0x10000; i++)
    {
        if (nvid_list_offset[i].length > 0 && nvid_list_offset[i].saved == 0)
        {
            size_t entry_len = nvid_list_offset[i].length;
            uint8_t* dst = reserve(4 + entry_len);
            if (!dst)
            {
                DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
                delete[] nvid_list_offset;
                ERR_EXIT("merge_nv: output buffer too small\n");
            }
            write16(dst, (uint16_t)i);
            write16(dst + 2, nvid_list_offset[i].length);
            memcpy(dst + 4, a + nvid_list_offset[i].offset, entry_len);
            c_ptr = dst + 4 + entry_len;

            // 每个追加条目后按 4 字节对齐，保持 NV 布局合法
            size_t cur = (size_t)(c_ptr - c);
            size_t aligned = (cur + 3) & ~(size_t)3;
            if (aligned > cur)
            {
                uint8_t* pad = reserve(aligned - cur);
                if (!pad)
                {
                    DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
                    delete[] nvid_list_offset;
                    ERR_EXIT("merge_nv: output buffer too small\n");
                }
                memset(pad, 0, aligned - cur);
                c_ptr = c + aligned;
            }
        }
    }

    // 写入结束标记
    uint8_t endbuf[] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    uint8_t* endp = reserve(8);
    if (!endp)
    {
        DEG_LOG(E, "merge_nv: output buffer too small (%zu bytes)", c_cap);
        delete[] nvid_list_offset;
        ERR_EXIT("merge_nv: output buffer too small\n");
    }
    memcpy(endp, endbuf, 8);
    *c_size = (size_t)(endp - c) + 8;

    delete[] nvid_list_offset;
}

void load_partitions(spdio_t* io, const char* path, unsigned step, int force_ab, int CMethod)
{
    DEG_LOG(OP, "Start to write partitions");
    DEG_LOG(I, "Type CTRL + C to cancel...");
    start_signal();
    bool isHasDownloadNV = false;
    int dlnv_id = -1;
    typedef struct
    {
        std::string name;      // 不再限长（原 char[36]，长文件名会溢出）
        std::string file_path; // 不再限长（原 char[1024]，长路径会被静默截断）
        int written_flag;
    } partition_info_t;
    size_t namelen;
    std::string miscname;
    int VAB = 0; // slot_in_name
    int partition_count = 0;
    partition_info_t* partitions = NEWN partition_info_t[128];
    if (partitions == nullptr) return;
    char* fn;
#if _WIN32
    WIN32_FIND_DATAW findDataW;
    WIN32_FIND_DATAA findDataA;
    HANDLE hFind = INVALID_HANDLE_VALUE;
    BOOL useW = FALSE;

    // 1. 尝试 UTF-16 版本（UTF-8 → UTF-16）；只有非法 UTF-8 才退回 ANSI。
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, nullptr, 0);
    if (wlen > 0)
    {
        std::wstring wdir((size_t)wlen - 1, L'\0');
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wdir.data(), wlen);
        std::wstring wsearchPath = wdir + L"\\*";
        hFind = FindFirstFileW(wsearchPath.c_str(), &findDataW);
    }

    if (hFind != INVALID_HANDLE_VALUE)
    {
        useW = TRUE;
    }
    else
    {
        DWORD err = GetLastError();
        DEG_LOG(W, "FindFirstFileW failed (err=%lu), fallback to ANSI.\n", (unsigned long)err);
    }

    if (!useW)
    {
        std::string searchPath = std::string(path) + "\\*";
        hFind = FindFirstFileA(searchPath.c_str(), &findDataA);
        if (hFind == INVALID_HANDLE_VALUE)
        {
            DEG_LOG(E, "Both W and A versions failed to open directory.\n");
            return;
        }
    }

    // 2. 遍历目录
    if (useW)
    {
        do
        {
            if (findDataW.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            // UTF-8 编码后可能远长于 MAX_PATH 个字节，这里按实际长度分配，
            // 转换失败则跳过该条目，避免使用未初始化的脏名字。
            std::string fn_utf8 = utf16_to_utf8(findDataW.cFileName);
            if (fn_utf8.empty()) continue;
            fn = fn_utf8.data();
            // 以下处理逻辑与原版完全相同（使用窄字符 fn）
            namelen = strlen(fn);
            if (namelen >= 4)
            {
                if (!my_stricmp(fn + namelen - 4, ".xml") ||
                    !my_stricmp(fn + namelen - 4, ".exe") ||
                    !my_stricmp(fn + namelen - 4, ".txt"))
                    continue;
            }
            if (!my_strnicmp(fn, "pgpt", 4) ||
                !my_strnicmp(fn, "sprdpart", 8) ||
                !my_strnicmp(fn, "fdl", 3) ||
                !my_strnicmp(fn, "lk", 2) ||
                !my_strnicmp(fn, "0x", 2) ||
                !my_strnicmp(fn, "custom_exec", 11) ||
                my_stristr(fn, "factorynv"))
                continue;
            if (partition_count >= 128)
            {
                DEG_LOG(E, "Too many candidate files; the rest are ignored.\n");
                break;
            }
            partitions[partition_count].file_path = std::string(path) + "/" + fn;
            char* dot = strrchr(fn, '.');
            if (dot != nullptr) *dot = '\0';
            namelen = strlen(fn);
            if (namelen >= 4 && my_stricmp(fn + namelen - 4, "_bak") == 0) continue;
            if (!my_stricmp(fn, "misc")) miscname = partitions[partition_count].file_path;
            if (namelen > 2)
            {
                if (!my_stricmp(fn + namelen - 2, "_a")) VAB |= 1;
                else if (!my_stricmp(fn + namelen - 2, "_b")) VAB |= 2;
            }
            partitions[partition_count].name = fn;
            partitions[partition_count].written_flag = 0;
            partition_count++;
        }
        while (FindNextFileW(hFind, &findDataW));
    }
    else
    {
        do
        {
            if (findDataA.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            fn = findDataA.cFileName; // 直接获得窄字符
            namelen = strlen(fn);
            if (namelen >= 4)
            {
                if (!my_stricmp(fn + namelen - 4, ".xml") ||
                    !my_stricmp(fn + namelen - 4, ".exe") ||
                    !my_stricmp(fn + namelen - 4, ".txt"))
                    continue;
            }
            if (!my_strnicmp(fn, "pgpt", 4) ||
                !my_strnicmp(fn, "sprdpart", 8) ||
                !my_strnicmp(fn, "fdl", 3) ||
                !my_strnicmp(fn, "lk", 2) ||
                !my_strnicmp(fn, "0x", 2) ||
                !my_strnicmp(fn, "custom_exec", 11) ||
                my_stristr(fn, "factorynv"))
                continue;
            if (partition_count >= 128)
            {
                DEG_LOG(E, "Too many candidate files; the rest are ignored.\n");
                break;
            }
            partitions[partition_count].file_path = std::string(path) + "/" + fn;
            char* dot = strrchr(fn, '.');
            if (dot != nullptr) *dot = '\0';
            namelen = strlen(fn);
            if (namelen >= 4 && my_stricmp(fn + namelen - 4, "_bak") == 0) continue;
            if (!my_stricmp(fn, "misc")) miscname = partitions[partition_count].file_path;
            if (namelen > 2)
            {
                if (!my_stricmp(fn + namelen - 2, "_a")) VAB |= 1;
                else if (!my_stricmp(fn + namelen - 2, "_b")) VAB |= 2;
            }
            partitions[partition_count].name = fn;
            partitions[partition_count].written_flag = 0;
            partition_count++;
        }
        while (FindNextFileA(hFind, &findDataA));
    }

    FindClose(hFind);
#else
    DIR* dir;
    struct dirent* entry;

    if ((dir = opendir(path)) == nullptr || (entry = readdir(dir)) == nullptr)
    {
        DEG_LOG(E, "Failed to open directory.\n");
        return;
    }
    do
    {
        fn = entry->d_name;
        struct stat st;
        if (stat(fn, &st) == 0 && S_ISDIR(st.st_mode)) continue;
        if (entry->d_type == DT_DIR) continue;
        namelen = strlen(fn);
        if (namelen >= 4)
        {
            if (!my_stricmp(fn + namelen - 4, ".xml") ||
                !my_stricmp(fn + namelen - 4, ".exe") ||
                !my_stricmp(fn + namelen - 4, ".txt"))
                continue;
        }
        if (!my_strnicmp(fn, "pgpt", 4) ||
            !my_strnicmp(fn, "sprdpart", 8) ||
            !my_strnicmp(fn, "fdl", 3) ||
            !my_strnicmp(fn, "lk", 2) ||
            !my_strnicmp(fn, "0x", 2) ||
            !my_strnicmp(fn, "custom_exec", 11) ||
            my_stristr(fn, "factorynv"))
            continue;
        if (partition_count >= 128)
        {
            DEG_LOG(E, "Too many candidate files; the rest are ignored.\n");
            break;
        }
        partitions[partition_count].file_path = std::string(path) + "/" + fn;
        char* dot = strrchr(fn, '.');
        if (dot != nullptr) *dot = '\0';
        namelen = strlen(fn);
        if (namelen >= 4 && my_stricmp(fn + namelen - 4, "_bak") == 0) continue;
        if (!my_stricmp(fn, "misc")) miscname = partitions[partition_count].file_path;
        if (namelen > 2)
        {
            if (!my_stricmp(fn + namelen - 2, "_a")) VAB |= 1;
            else if (!my_stricmp(fn + namelen - 2, "_b")) VAB |= 2;
        }

        partitions[partition_count].name = fn;
        partitions[partition_count].written_flag = 0;
        partition_count++;
    }
    while ((entry = readdir(dir)));
    closedir(dir);
#endif
    if (selected_ab < 0) select_ab(io);
    int selected_ab_bak = selected_ab;
    bootloader_control* abc = nullptr;
    size_t misclen = 0;
    if (force_ab && (force_ab & VAB)) selected_ab = force_ab;
    else
    {
        if (!miscname.empty())
        {
            uint8_t* mem = loadfile(miscname.c_str(), &misclen, 0);
            if (misclen >= 0x820)
            {
                abc = (bootloader_control*)(mem + 0x800);
                if (abc->nb_slot != 2) selected_ab = 0;
                if (ab_compare_slots(&abc->slot_info[1], &abc->slot_info[0]) < 0) selected_ab = 2;
                else selected_ab = 1;
            }
            delete[](mem);
        }
        if (!selected_ab)
        {
            if (VAB & 1) selected_ab = 1;
            else if (VAB & 2) selected_ab = 2;
            else if (selected_ab_bak > 0) selected_ab = selected_ab_bak;
        }
    }
    if (selected_ab) DEG_LOG(I, "Flashing to slot %c.\n", 96 + selected_ab);
    std::vector<std::string> flashed_parts;
    for (int i = 0; i < partition_count; i++)
    {
        if (isCancel)
        {
            delete[](partitions);
            return;
        }
        fn = const_cast<char*>(partitions[i].name.c_str());
        std::string relfn = case_part({}, fn, io);
        if (relfn.empty() == false) fn = const_cast<char*>(relfn.c_str());
        bool isRejected = false;
        for (auto& kv : flashed_parts)
        {
            if (!my_stricmp(kv.c_str(), fn))
            {
                DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                        kv.c_str());
                DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                isRejected = true;
                break;
            }
        }
        if (isRejected)
        {
            partitions[i].written_flag = 1;
            continue;
        }
        namelen = strlen(fn);
        if (selected_ab == 1 && namelen > 2 && 0 == my_stricmp(fn + namelen - 2, "_b"))
        {
            partitions[i].written_flag = 1;
            continue;
        }
        else if (selected_ab == 2 && namelen > 2 && 0 == my_stricmp(fn + namelen - 2, "_a"))
        {
            partitions[i].written_flag = 1;
            continue;
        }

        bool isSpl = !my_stricmp(fn, "splloader");
        bool isAbSlot = !my_stricmp(fn, "uboot_a") ||
                        !my_stricmp(fn, "uboot_b") ||
                        !my_stricmp(fn, "vbmeta_a") ||
                        !my_stricmp(fn, "vbmeta_b");
        if (isSpl || isAbSlot)
        {
            if (partitions[i].written_flag == 0)
            {
                bool isAllowed = true;
                for (auto& kv : flashed_parts)
                {
                    if (!my_stricmp(fn, kv.c_str()))
                    {
                        DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                                kv.c_str());
                        DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                        isAllowed = false;
                        break;
                    }
                }
                if (isAllowed)
                {
                    // splloader is written directly; uboot/vbmeta A/B images must
                    // go through unify so the _bak partition and force mode work.
                    if (isSpl)
                        load_partition(io, fn, partitions[i].file_path.c_str(), step, CMethod);
                    else
                        load_partition_unify(io, fn, partitions[i].file_path.c_str(), step, CMethod);
                    flashed_parts.emplace_back(fn);
                }
                partitions[i].written_flag = 1;
            }
            continue;
        }
        if (!my_stricmp(fn, "uboot") || !my_stricmp(fn, "vbmeta"))
        {
            bool isAllowed = true;
            for (auto& kv : flashed_parts)
            {
                if (!my_stricmp(fn, kv.c_str()))
                {
                    DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                            kv.c_str());
                    DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                    isAllowed = false;
                    break;
                }
            }
            if (isAllowed)
            {
                // Plain "uboot"/"vbmeta" must be resolved to the active slot
                // (_a/_b) before writing, then written through unify.
                get_partition_info(io, fn, 0);
                if (gPartInfo.size)
                {
                    load_partition_unify(io, gPartInfo.name, partitions[i].file_path.c_str(), step, CMethod);
                    flashed_parts.emplace_back(fn);
                }
            }
            partitions[i].written_flag = 1;
            continue;
        }
        if (!my_strnicmp(fn, "vbmeta_", 7))
        {
            bool isAllowed = true;
            for (auto& kv : flashed_parts)
            {
                if (!my_stricmp(fn, kv.c_str()))
                {
                    DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                            kv.c_str());
                    DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                    isAllowed = false;
                    break;
                }
            }
            if (isAllowed)
            {
                load_partition_unify(io, fn, partitions[i].file_path.c_str(), step, CMethod);
                flashed_parts.emplace_back(fn);
            }
            partitions[i].written_flag = 1;
            continue;
        }
    }
    int metadata_in_dump = 0, super_in_dump = 0, metadata_id = -1, super_id = -1;
    for (int i = 0; i < partition_count; i++)
    {
        if (isCancel)
        {
            delete[](partitions);
            return;
        }
        if (!partitions[i].written_flag)
        {
            fn = const_cast<char*>(partitions[i].name.c_str());
            std::string relfn = case_part({}, fn, io);
            if (relfn.empty() == false) fn = const_cast<char*>(relfn.c_str());
            if (my_stristr(fn, "downloadnv"))
            {
                isHasDownloadNV = true;
                dlnv_id = i;
                continue;
            }
            if (!my_stricmp(fn, "metadata"))
            {
                metadata_in_dump = 1;
                metadata_id = i;
                continue;
            }
            if (!my_stricmp(fn, "super"))
            {
                super_in_dump = 1;
                super_id = i;
                continue;
            }
            bool isAllowed = true;
            for (auto& kv : flashed_parts)
            {
                if (!my_stricmp(kv.c_str(), fn))
                {
                    DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                            kv.c_str());
                    DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                    isAllowed = false;
                    break;
                }
            }
            if (isAllowed)
            {
                load_partition_unify(io, fn, partitions[i].file_path.c_str(), step, CMethod);
                flashed_parts.emplace_back(fn);
            }
            partitions[i].written_flag = 1;
        }
    }
    if (super_in_dump)
    {
        bool isAllowed = true;
        for (auto& kv : flashed_parts)
        {
            if (!my_stricmp("super", kv.c_str()))
            {
                DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                        kv.c_str());
                DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                isAllowed = false;
                continue;
            }
        }
        if (isAllowed)
            load_partition(io, "super", partitions[super_id].file_path.c_str(), step, CMethod);
        isAllowed = true;
        for (auto& kv : flashed_parts)
        {
            if (!my_stricmp("metadata", kv.c_str()))
            {
                DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                        kv.c_str());
                DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                isAllowed = false;
                continue;
            }
        }
        if (isAllowed)
        {
            if (metadata_in_dump) load_partition(io, "metadata", partitions[metadata_id].file_path.c_str(), step, CMethod);
            else erase_partition(io, "metadata", CMethod);
        }
    }
    // downloadnv must be written before set_active (C order); the sentinel is
    // -1 so an entry at index 0 is not silently skipped.
    if (isHasDownloadNV)
    {
        fn = const_cast<char*>(partitions[dlnv_id].name.c_str());
        std::string relfn = case_part({}, fn, io);
        if (relfn.empty() == false) fn = const_cast<char*>(relfn.c_str());
        bool isAllowed = true;
        for (auto& kv : flashed_parts)
        {
            if (!my_stricmp(fn, kv.c_str()))
            {
                DEG_LOG(W, "Conflicting files were found in the file list, pointing to the same partition: %s",
                        kv.c_str());
                DEG_LOG(I, "To protect this partition, duplicate flashing operations have been rejected.");
                isAllowed = false;
                continue;
            }
        }
        if (isAllowed)
            load_partition_unify(io, fn, partitions[dlnv_id].file_path.c_str(), step, CMethod);
    }
    if (selected_ab == 1) set_active(io, "a", CMethod);
    else if (selected_ab == 2) set_active(io, "b", CMethod);
    selected_ab = selected_ab_bak;
    delete[](partitions);
}

int get_Da_Info(spdio_t* io)
{
    int ret = 1;
    if (io->raw_len > 6)
    {
        if (0x7477656e == *(uint32_t*)(io->raw_buf + 4))
        {
            int len = 8;
            uint16_t tmp[2];
            while (len + 2 < io->raw_len)
            {
                tmp[0] = 0;
                tmp[1] = 0;
                memcpy(tmp, io->raw_buf + len, sizeof(tmp));

                len += sizeof(tmp);
                if (tmp[0] == 0) Da_Info.bDisableHDLC = *(uint32_t*)(io->raw_buf + len);
                else if (tmp[0] == 2) Da_Info.bSupportRawData = *(uint8_t*)(io->raw_buf + len);
                else if (tmp[0] == 3) Da_Info.dwFlushSize = *(uint32_t*)(io->raw_buf + len);
                else if (tmp[0] == 6) Da_Info.dwStorageType = *(uint32_t*)(io->raw_buf + len);
                len += tmp[1];
            }
        }
        else
        {
            memcpy(&Da_Info, io->raw_buf + 4, io->raw_len - 6);
            ret = 0;
        }
    }
    DEG_LOG(I, "FDL2: Incompatible partition");
    return ret;
}

int ab_compare_slots(const slot_metadata* a, const slot_metadata* b)
{
    if (a->priority != b->priority)
        return b->priority - a->priority;
    if (a->successful_boot != b->successful_boot)
        return b->successful_boot - a->successful_boot;
    if (a->tries_remaining != b->tries_remaining)
        return b->tries_remaining - a->tries_remaining;
    return 0;
}

void select_ab(spdio_t* io)
{
    bootloader_control* abc = nullptr;
    int ret;

    select_partition(io, "misc", 0x820, 0, BSL_CMD_READ_START);
    if (send_and_check(io))
    {
        encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
        send_and_check(io);
        selected_ab = 0;
        return;
    }

    //uint32_t data[2] = { 0x20,0x800 };
    uint32_t* data = (uint32_t*)io->temp_buf;
    WRITE32_LE(data, 0x20);
    WRITE32_LE(data + 1, 0x800);
    encode_msg_nocpy(io, BSL_CMD_READ_MIDST, 8);
    send_msg(io);
    ret = recv_msg(io);
    if (!ret) ERR_EXIT("timeout reached\n");
    if (recv_type(io) == BSL_REP_READ_FLASH) abc = (bootloader_control*)(io->raw_buf + 4);
    encode_msg_nocpy(io, BSL_CMD_READ_END, 0);
    send_and_check(io);

    if (abc == nullptr)
    {
        selected_ab = 0;
        return;
    }
    if (abc->nb_slot != 2)
    {
        selected_ab = 0;
        return;
    }
    if (ab_compare_slots(&abc->slot_info[1], &abc->slot_info[0]) < 0) selected_ab = 2;
    else selected_ab = 1;

    if (selected_ab > 0 && check_partition(io, "uboot_a", 0) == 0) selected_ab = 0;
}

void dm_disable(spdio_t* io, unsigned step, int CMethod)
{
    char ch = '\1'; // For SPRD/UNISOC devices, AVB_VBMETA_IMAGE_FLAGS_VERIFICATION_DISABLED is enough.
    w_mem_to_part_offset(io, "vbmeta", 0x7B, (uint8_t*)&ch, 1, step, CMethod); // DHTB
}


void dm_enable(spdio_t* io, unsigned step, int CMethod)
{
    const char* list[] = {
        "vbmeta", "vbmeta_system", "vbmeta_vendor", "vbmeta_system_ext", "vbmeta_product", "vbmeta_odm", nullptr
    };
    char ch = '\0';
    for (int i = 0; list[i] != nullptr; i++)
    {
        w_mem_to_part_offset(io, list[i], 0x7B, (uint8_t*)&ch, 1, step, CMethod);
    } // DHTB
}

uint32_t const crc32_tab[] = {
    0x00000000, 0x77073096, 0xee0e612c, 0x990951ba, 0x076dc419, 0x706af48f, 0xe963a535, 0x9e6495a3,
    0x0edb8832, 0x79dcb8a4, 0xe0d5e91e, 0x97d2d988, 0x09b64c2b, 0x7eb17cbd, 0xe7b82d07, 0x90bf1d91,
    0x1db71064, 0x6ab020f2, 0xf3b97148, 0x84be41de, 0x1adad47d, 0x6ddde4eb, 0xf4d4b551, 0x83d385c7,
    0x136c9856, 0x646ba8c0, 0xfd62f97a, 0x8a65c9ec, 0x14015c4f, 0x63066cd9, 0xfa0f3d63, 0x8d080df5,
    0x3b6e20c8, 0x4c69105e, 0xd56041e4, 0xa2677172, 0x3c03e4d1, 0x4b04d447, 0xd20d85fd, 0xa50ab56b,
    0x35b5a8fa, 0x42b2986c, 0xdbbbc9d6, 0xacbcf940, 0x32d86ce3, 0x45df5c75, 0xdcd60dcf, 0xabd13d59,
    0x26d930ac, 0x51de003a, 0xc8d75180, 0xbfd06116, 0x21b4f4b5, 0x56b3c423, 0xcfba9599, 0xb8bda50f,
    0x2802b89e, 0x5f058808, 0xc60cd9b2, 0xb10be924, 0x2f6f7c87, 0x58684c11, 0xc1611dab, 0xb6662d3d,
    0x76dc4190, 0x01db7106, 0x98d220bc, 0xefd5102a, 0x71b18589, 0x06b6b51f, 0x9fbfe4a5, 0xe8b8d433,
    0x7807c9a2, 0x0f00f934, 0x9609a88e, 0xe10e9818, 0x7f6a0dbb, 0x086d3d2d, 0x91646c97, 0xe6635c01,
    0x6b6b51f4, 0x1c6c6162, 0x856530d8, 0xf262004e, 0x6c0695ed, 0x1b01a57b, 0x8208f4c1, 0xf50fc457,
    0x65b0d9c6, 0x12b7e950, 0x8bbeb8ea, 0xfcb9887c, 0x62dd1ddf, 0x15da2d49, 0x8cd37cf3, 0xfbd44c65,
    0x4db26158, 0x3ab551ce, 0xa3bc0074, 0xd4bb30e2, 0x4adfa541, 0x3dd895d7, 0xa4d1c46d, 0xd3d6f4fb,
    0x4369e96a, 0x346ed9fc, 0xad678846, 0xda60b8d0, 0x44042d73, 0x33031de5, 0xaa0a4c5f, 0xdd0d7cc9,
    0x5005713c, 0x270241aa, 0xbe0b1010, 0xc90c2086, 0x5768b525, 0x206f85b3, 0xb966d409, 0xce61e49f,
    0x5edef90e, 0x29d9c998, 0xb0d09822, 0xc7d7a8b4, 0x59b33d17, 0x2eb40d81, 0xb7bd5c3b, 0xc0ba6cad,
    0xedb88320, 0x9abfb3b6, 0x03b6e20c, 0x74b1d29a, 0xead54739, 0x9dd277af, 0x04db2615, 0x73dc1683,
    0xe3630b12, 0x94643b84, 0x0d6d6a3e, 0x7a6a5aa8, 0xe40ecf0b, 0x9309ff9d, 0x0a00ae27, 0x7d079eb1,
    0xf00f9344, 0x8708a3d2, 0x1e01f268, 0x6906c2fe, 0xf762575d, 0x806567cb, 0x196c3671, 0x6e6b06e7,
    0xfed41b76, 0x89d32be0, 0x10da7a5a, 0x67dd4acc, 0xf9b9df6f, 0x8ebeeff9, 0x17b7be43, 0x60b08ed5,
    0xd6d6a3e8, 0xa1d1937e, 0x38d8c2c4, 0x4fdff252, 0xd1bb67f1, 0xa6bc5767, 0x3fb506dd, 0x48b2364b,
    0xd80d2bda, 0xaf0a1b4c, 0x36034af6, 0x41047a60, 0xdf60efc3, 0xa867df55, 0x316e8eef, 0x4669be79,
    0xcb61b38c, 0xbc66831a, 0x256fd2a0, 0x5268e236, 0xcc0c7795, 0xbb0b4703, 0x220216b9, 0x5505262f,
    0xc5ba3bbe, 0xb2bd0b28, 0x2bb45a92, 0x5cb36a04, 0xc2d7ffa7, 0xb5d0cf31, 0x2cd99e8b, 0x5bdeae1d,
    0x9b64c2b0, 0xec63f226, 0x756aa39c, 0x026d930a, 0x9c0906a9, 0xeb0e363f, 0x72076785, 0x05005713,
    0x95bf4a82, 0xe2b87a14, 0x7bb12bae, 0x0cb61b38, 0x92d28e9b, 0xe5d5be0d, 0x7cdcefb7, 0x0bdbdf21,
    0x86d3d2d4, 0xf1d4e242, 0x68ddb3f8, 0x1fda836e, 0x81be16cd, 0xf6b9265b, 0x6fb077e1, 0x18b74777,
    0x88085ae6, 0xff0f6a70, 0x66063bca, 0x11010b5c, 0x8f659eff, 0xf862ae69, 0x616bffd3, 0x166ccf45,
    0xa00ae278, 0xd70dd2ee, 0x4e048354, 0x3903b3c2, 0xa7672661, 0xd06016f7, 0x4969474d, 0x3e6e77db,
    0xaed16a4a, 0xd9d65adc, 0x40df0b66, 0x37d83bf0, 0xa9bcae53, 0xdebb9ec5, 0x47b2cf7f, 0x30b5ffe9,
    0xbdbdf21c, 0xcabac28a, 0x53b39330, 0x24b4a3a6, 0xbad03605, 0xcdd70693, 0x54de5729, 0x23d967bf,
    0xb3667a2e, 0xc4614ab8, 0x5d681b02, 0x2a6f2b94, 0xb40bbe37, 0xc30c8ea1, 0x5a05df1b, 0x2d02ef8d
};

uint32_t crc32(uint32_t crc_in, const uint8_t* buf, int size)
{
    const uint8_t* p = buf;
    uint32_t crc;

    crc = crc_in ^ ~0U;
    while (size--)
        crc = crc32_tab[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return crc ^ ~0U;
}

void w_mem_to_part_offset(spdio_t* io, const char* name, size_t offset, uint8_t* mem, size_t length, unsigned step,
                          int CMethod)
{
    get_partition_info(io, name, 1);
    if (!gPartInfo.size)
    {
        DEG_LOG(E, "part not exist");
        return;
    }
    else if (gPartInfo.size > 0xffffffff)
    {
        DEG_LOG(E, "part too large");
        return;
    }

    // 用系统临时文件做暂存，离开作用域自动删除；不再把 <name>.bin 落到
    // cwd/savepath（安装版可能因此写进程序目录）。
    TempFile scratch(make_temp_file_path(name && *name ? name : "wmem"));
    if (scratch.empty()) ERR_EXIT("create temp file failed\n");

    EnhancedFile fi;
    if (offset == 0) fi = oxfopen_enhanced(scratch.c_str(), "wb");
    else
    {
        if (gPartInfo.size != (long long)dump_partition(io, gPartInfo.name, 0, gPartInfo.size, scratch.c_str(), step))
        {
            return; // scratch 由 TempFile 析构删除
        }
        fi = oxfopen_enhanced(scratch.c_str(), "rb+");
    }
    if (!fi) ERR_EXIT("fopen %s failed\n", scratch.c_str());
    if (fi.seek(offset, SEEK_SET) != 0) ERR_EXIT("fseek failed\n");
    if (fi.write(mem, 1, length) != length) ERR_EXIT("fwrite failed\n");
    fi.close();
    load_partition_unify(io, gPartInfo.name, scratch.c_str(), step, CMethod);
}

// 1 main written and _bak not written, 2 both written
int load_partition_unify(spdio_t* io, const char* name, const char* fn, unsigned step, int CMethod)
{
    char name0[36], name1[40];
    unsigned size0, size1;

    get_partition_info(io, name, 1);
    if (!gPartInfo.size) return 0;

    if (strstr(name, "fixnv1") ||
        strstr(name, "downloadnv"))
    {
        load_nv_partition(io, name, fn, 4096);
        return 1;
    }
    if (strstr(name, "factorynv"))
    {
        DEG_LOG(W, "factorynv is not supported to flash, skipped.");
        return 0; // (tested) if factorynv flashed, downloadnv will be broken
    }
    if (Da_Info.dwStorageType == 0x101 ||
        io->part_count == 0 ||
        strncmp(name, "splloader", 9) == 0)
    {
        load_partition(io, name, fn, step, CMethod);
        return 1;
    }
    if (selected_ab > 0 && g_app_state.flash.g_w_force == 0)
    {
        load_partition(io, name, fn, step, CMethod);
        return 1;
    }
    // Not VAB must w_force when _bak partition exists (original partition list needed)

    strcpy(name0, name);
    if (strlen(name0) >= sizeof(name0) - 4)
    {
        load_partition(io, name0, fn, step, CMethod);
        return 1;
    }
    snprintf(name1, sizeof(name1), "%s_bak", name0);
    get_partition_info(io, name1, 1);
    if (!gPartInfo.size)
    {
        // No _bak partition on this device: a force write must still go through
        // load_partition_force so the "w_force" placeholder swap is applied.
        if (g_app_state.flash.g_w_force)
        {
            partition_t* table = CMethod ? io->Cptable : io->ptable;
            int count = CMethod ? io->part_count_c : io->part_count;
            bool forced = false;
            for (int i = 0; i < count; i++)
            {
                if (table && !strcmp(name0, table[i].name))
                {
                    load_partition_force(io, i, fn, step, CMethod);
                    forced = true;
                    break;
                }
            }
            if (!forced) load_partition(io, name0, fn, step, CMethod);
        }
        else
        {
            load_partition(io, name0, fn, step, CMethod);
        }
        return 1;
    }
    size1 = gPartInfo.size;
    size0 = check_partition(io, name0, 1);

    for (int i = 0; i < io->part_count; i++)
        if (!strcmp(name0, (*(io->ptable + i)).name))
        {
            load_partition_force(io, i, fn, step, CMethod);
            break;
        }
    if (size0 == size1)
    {
        if (!strcmp(name0, "vbmeta"))
        {
            char ch = '\0';
            EnhancedFile fi = my_oxfopen_enhanced(fn, "rb+");
            if (!fi)
            {
                DEG_LOG(E, "fopen %s failed\n", fn);
                return 1;
            }
            if (fi.seek(0x7B, SEEK_SET) != 0)
            {
                DEG_LOG(E, "fseek failed");
                return 1;
            }
            if (fi.write(&ch, 1, 1) != 1)
            {
                DEG_LOG(E, "fwrite failed\n");
                return 1;
            }
        }
        load_partition(io, name1, fn, step, CMethod);
        return 2;
    }
    return 1;
}

void set_active(spdio_t* io, const char* arg, int CMethod)
{
    int slot = *arg - 'a';
    int other = 1 - slot;

    // 在栈上分配完整结构体，自动清零
    bootloader_control abc = {};

    // 1. 初始化所有多字节字段为小端格式（分区规范要求）
    abc.magic = htole32(0x42414342); // "BCAB"
    abc.version = 1;
    abc.nb_slot = 2; // 共 2 个槽位
    abc.recovery_tries_remaining = 0;
    abc.merge_status = 0;

    // 2. 完整初始化 slot_suffix（保证字符串格式）
    abc.slot_suffix[0] = '_';
    abc.slot_suffix[1] = *arg;
    abc.slot_suffix[2] = '\0'; // slot_suffix[3] 保持 0

    // 3. 设置主槽属性（与原逻辑完全一致）
    abc.slot_info[slot].priority = 15;
    abc.slot_info[slot].tries_remaining = 6;
    abc.slot_info[slot].successful_boot = 0;

    // 4. 设置备用槽属性（与原逻辑完全一致）
    abc.slot_info[other].priority = 14;
    abc.slot_info[other].tries_remaining = 1;
    abc.slot_info[other].successful_boot = 0;

    // 槽位 2、3 已通过 {0} 清零，表示不可用

    // 5. 动态计算 CRC 校验范围（不含 crc32_le 字段）
    size_t crc_len = offsetof(bootloader_control, crc32_le);
    uint32_t crc_val = crc32(0, (const uint8_t*)&abc, crc_len);
    abc.crc32_le = htole32(crc_val); // CRC 结果也转为小端存储

    // 6. 写入 misc 分区
    w_mem_to_part_offset(io, "misc", 0x800,
                         (uint8_t*)&abc, sizeof(abc), 0x1000, CMethod);
}
#ifdef _WIN32
std::wstring utf8_to_utf16(const std::string& utf8)
{
    if (utf8.empty()) return L"";
    int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), -1, nullptr, 0);
    if (len <= 0) return L"";
    std::wstring wstr(len, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.c_str(), -1, wstr.data(), len);
    wstr.pop_back();
    return wstr;
}

std::string utf16_to_utf8(const std::wstring& wstr)
{
    if (wstr.empty()) return "";
    int len = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wstr.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 0) return "";
    std::string utf8(len, '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wstr.c_str(), -1, utf8.data(), len, nullptr, nullptr);
    utf8.pop_back();
    return utf8;
}
#endif

// =========================================================================
// EXTENDED (e_*) commands
//
// All of them need a special FDL that implements the 0x70..0x7A command set.
// Reads are streamed straight into the target file; the _to_temp variants
// write into a system temporary file and return its path, so callers no longer
// keep large buffers in RAM.
// =========================================================================

// 流式把设备内存写入已打开的文件（不在 RAM 里缓存）。
static void e_readmem_stream(spdio_t* io, uint32_t addr, uint32_t length,
                             unsigned step, EnhancedFile* fo, uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    if (!length) return;
    if (!step) step = DEFAULT_BLK_SIZE;

    uint32_t total_read = 0;
    while (total_read < length)
    {
        uint32_t chunk = length - total_read;
        if (chunk > step) chunk = step;
        WRITE32_LE(io->temp_buf, addr + total_read);
        WRITE32_LE(io->temp_buf + 4, chunk);
        encode_msg_nocpy(io, BSL_CMD_E_READ_MEM, 8);
        send_msg(io);
        int ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = (int)recv_type(io)) != BSL_REP_E_READ_MEM)
        {
            DEG_LOG(W, "unexpected response (%s : 0x%04x)",
                    get_bsl_enum_name((unsigned)ret), (unsigned)ret);
            break;
        }
        uint16_t nread = READ16_BE(io->raw_buf + 2);
        if (nread > chunk)
        {
            DEG_LOG(W, "e_readmem: unexpected length");
            break;
        }
        if (fo && nread && fo->write(io->raw_buf + 4, 1, nread) != nread)
            ERR_EXIT("fwrite(e_readmem) failed\n");
        total_read += nread;
        if (nread != chunk) break;
    }

    if (out_size) *out_size = total_read;
    DEG_LOG(I, "e_readmem Done: addr=0x%x, target=0x%x, read=0x%x", addr, length, total_read);
}

TempFile do_e_readmem_to_temp(spdio_t* io, uint32_t addr, uint32_t length,
                              unsigned step, uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    std::string path = make_temp_file_path("e_readmem");
    if (path.empty()) return TempFile{};
    EnhancedFile fo = oxfopen_enhanced(path.c_str(), "wb");
    if (!fo) return TempFile{};
    e_readmem_stream(io, addr, length, step, &fo, out_size);
    fo.close();
    return TempFile(std::move(path));
}

void do_e_readmem(spdio_t* io, uint32_t addr, uint32_t length, const char* fn, unsigned step)
{
    // 输出走 `path`(savepath) 机制，与 dump_mem/dump_flash/read_part 保持一致，
    // 避免未设置路径时把文件落到当前目录（安装版可能是程序目录）。
    EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
    if (!fo) ERR_EXIT("fopen(e_readmem) failed, set a writable dir with `path` first\n");
    e_readmem_stream(io, addr, length, step, &fo, nullptr);
    fo.close();
}

int do_e_bl(spdio_t* io, unsigned step, int CMethod)
{
    if (!step) step = DEFAULT_BLK_SIZE;
    encode_msg_nocpy(io, BSL_CMD_E_BL, 0);
    send_msg(io);
    if (!recv_msg(io)) ERR_EXIT("timeout reached\n");

    uint16_t n = READ16_BE(io->raw_buf + 2);
    unsigned rt = recv_type(io);
    if (rt == BSL_REP_E_BL)
    {
        uint8_t* out = NEWN uint8_t[n ? n : 1];
        if (!out) ERR_EXIT("malloc failed\n");
        for (uint16_t i = 0; i < n; i++)
            out[i] = (uint8_t)((io->raw_buf + 4)[i] ^ (uint8_t)(0x55 + i));
        DEG_LOG(I, "HUK:");
        print_mem(stderr, out, n);

        if (n >= 16)
        {
            uint8_t pt[64];
            uint8_t ct[64];
            memset(pt, 0, sizeof(pt));
            memcpy(pt, "VerifiedBoot-UNLOCK", 19);
            aes128_ecb_encrypt(out, pt, 64, ct);
            DBG_LOG("Encrypted:");
            print_mem(stderr, ct, 64);
            w_mem_to_part_offset(io, "miscdata", 0x2000, ct, 64, step, CMethod);
        }
        else
        {
            DEG_LOG(W, "e_bl: response too short");
        }
        delete[] out;
    }
    else
    {
        DEG_LOG(W, "unexpected response (%s : 0x%04x)",
                get_bsl_enum_name(rt), rt);
        print_mem(stderr, io->raw_buf + 4, n);
    }
    return 1;
}

int do_e_rpmb_pagecount(spdio_t* io)
{
    encode_msg_nocpy(io, BSL_CMD_E_RPMB_PAGECOUNT, 0);
    send_msg(io);
    if (!recv_msg(io)) ERR_EXIT("timeout reached\n");
    unsigned rt = recv_type(io);
    if (rt != BSL_REP_E_RPMB_PAGECOUNT)
    {
        DEG_LOG(W, "unexpected response (%s : 0x%04x)", get_bsl_enum_name(rt), rt);
        g_app_state.flash.rpmb_pagecnt = -1;
        return -1;
    }
    uint32_t cnt = 0;
    memcpy(&cnt, io->raw_buf + 4, sizeof(cnt));
    DEG_LOG(I, "RPMB_PAGECOUNT 0x%x", cnt);
    g_app_state.flash.rpmb_pagecnt = (int)cnt;
    return (int)cnt;
}

int do_e_rpmb_counter(spdio_t* io)
{
    encode_msg_nocpy(io, BSL_CMD_E_RPMB_COUNTER, 0);
    send_msg(io);
    if (!recv_msg(io)) ERR_EXIT("timeout reached\n");
    unsigned rt = recv_type(io);
    if (rt != BSL_REP_E_RPMB_COUNTER)
    {
        DEG_LOG(W, "unexpected response (%s : 0x%04x)", get_bsl_enum_name(rt), rt);
        return -1;
    }
    uint32_t cnt = 0;
    memcpy(&cnt, io->raw_buf + 4, sizeof(cnt));
    DEG_LOG(I, "RPMB_COUNTER 0x%x", cnt);
    return (int)cnt;
}

// 流式把 RPMB 页写入已打开的文件（不在 RAM 里缓存）。
static void e_rpmb_read_stream(spdio_t* io, uint32_t page_start, uint32_t page_count,
                               unsigned step, EnhancedFile* fo, uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    if (!page_count) return;

    uint32_t pages_per_chunk = step >> 8;
    if (pages_per_chunk < 1) pages_per_chunk = 1;

    uint32_t pages_read = 0;
    unsigned long long time_start = GetTickCount64();
    while (pages_read < page_count)
    {
        uint32_t chunk = page_count - pages_read;
        if (chunk > pages_per_chunk) chunk = pages_per_chunk;
        uint8_t* data = (uint8_t*)io->temp_buf;
        WRITE16_LE(data, (uint16_t)(page_start + pages_read));
        WRITE16_LE(data + 2, (uint16_t)chunk);
        encode_msg_nocpy(io, BSL_CMD_E_RPMB_READ, 4);
        send_msg(io);
        int ret = recv_msg(io);
        if (!ret) ERR_EXIT("timeout reached\n");
        if ((ret = (int)recv_type(io)) != BSL_REP_E_RPMB_READ)
        {
            DEG_LOG(W, "unexpected response (%s : 0x%04x)",
                    get_bsl_enum_name((unsigned)ret), (unsigned)ret);
            break;
        }
        uint16_t n = READ16_BE(io->raw_buf + 2);
        uint32_t want = chunk << 8;
        if (n > want)
        {
            DEG_LOG(W, "e_rpmb_read: unexpected length");
            break;
        }
        if (fo && n && fo->write(io->raw_buf + 4, 1, n) != n)
            ERR_EXIT("fwrite(e_rpmb_read) failed\n");
        pages_read += chunk;
        print_progress_bar(io, pages_read, page_count, time_start);
        if (n < want)
        {
            DEG_LOG(W, "short read");
            break;
        }
    }

    if (out_size) *out_size = (uint64_t)pages_read << 8;
    DEG_LOG(I, "e_rpmb_read Done: start=0x%x, count=0x%x, read=%u pages",
            page_start, page_count, pages_read);
}

TempFile do_e_rpmb_read_to_temp(spdio_t* io, uint32_t page_start, uint32_t page_count,
                                unsigned step, uint64_t* out_size)
{
    if (out_size) *out_size = 0;
    std::string path = make_temp_file_path("e_rpmb_read");
    if (path.empty()) return TempFile{};
    EnhancedFile fo = oxfopen_enhanced(path.c_str(), "wb");
    if (!fo) return TempFile{};
    e_rpmb_read_stream(io, page_start, page_count, step, &fo, out_size);
    fo.close();
    return TempFile(std::move(path));
}

void do_e_rpmb_read(spdio_t* io, uint32_t page_start, uint32_t page_count,
                    const char* fn, unsigned step)
{
    // 同 do_e_readmem：输出走 `path`(savepath)，避免落到程序目录。
    EnhancedFile fo = my_oxfopen_enhanced(fn, "wb");
    if (!fo) ERR_EXIT("fopen(e_rpmb_read) failed, set a writable dir with `path` first\n");
    e_rpmb_read_stream(io, page_start, page_count, step, &fo, nullptr);
    fo.close();
}

int do_e_rpmb_read_auto(spdio_t* io, unsigned step)
{
    // On-demand query: never fire an unsupported command at connect time.
    if (g_app_state.flash.rpmb_pagecnt < 0)
    {
        if (do_e_rpmb_pagecount(io) < 0) return 0;
    }
    if (g_app_state.flash.rpmb_pagecnt <= 0) return 0;
    do_e_rpmb_read(io, 0, (uint32_t)g_app_state.flash.rpmb_pagecnt, "rpmb_dump", step);
    return 1;
}

void do_e_rpmb_write(spdio_t* io, uint32_t page_start, const char* fn, unsigned step)
{
    if (g_app_state.flash.rpmb_pagecnt < 0)
    {
        if (do_e_rpmb_pagecount(io) < 0) return;
    }
    if (g_app_state.flash.rpmb_pagecnt <= 0) return;

    uint32_t page_count_max = (uint32_t)g_app_state.flash.rpmb_pagecnt;
    size_t file_size = 0;
    uint8_t* file_buf = loadfile(fn, &file_size, 0);
    if (!file_buf || !file_size) ERR_EXIT("loadfile failed\n");
    if (file_size & 0xFF)
    {
        delete[] file_buf;
        ERR_EXIT("file size must be multiple of 256\n");
    }

    uint32_t page_count = (uint32_t)(file_size >> 8);
    if (page_start >= page_count_max)
    {
        page_count = 0;
    }
    else if (page_start + page_count > page_count_max || page_start + page_count < page_start)
    {
        page_count = page_count_max - page_start;
    }

    uint32_t pages_per_chunk = step >> 8;
    if (pages_per_chunk < 1) pages_per_chunk = 1;

    uint32_t pages_done = 0;
    unsigned long long time_start = GetTickCount64();
    while (pages_done < page_count)
    {
        uint32_t chunk = page_count - pages_done;
        if (chunk > pages_per_chunk) chunk = pages_per_chunk;
        uint8_t* data = (uint8_t*)io->temp_buf;
        WRITE16_LE(data, 0);
        WRITE16_LE(data + 2, (uint16_t)(page_start + pages_done));
        WRITE16_LE(data + 4, (uint16_t)chunk);
        encode_msg_nocpy(io, BSL_CMD_E_RPMB_WRITE, 6);
        if (send_and_check(io))
        {
            DEG_LOG(E, "e_rpmb_write init_config failed");
            break;
        }
        WRITE16_LE(data, 1);
        memcpy(data + 2, file_buf + ((size_t)pages_done << 8), (size_t)chunk << 8);
        encode_msg_nocpy(io, BSL_CMD_E_RPMB_WRITE, (chunk << 8) + 2);
        if (send_and_check(io))
        {
            DEG_LOG(E, "e_rpmb_write send_data failed");
            break;
        }
        WRITE16_LE(data, 2);
        encode_msg_nocpy(io, BSL_CMD_E_RPMB_WRITE, 2);
        if (send_and_check(io))
            print_mem(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
        pages_done += chunk;
        print_progress_bar(io, pages_done, page_count, time_start);
    }

    delete[] file_buf;
    DEG_LOG(I, "e_rpmb_write Done: start=0x%x, count=0x%x pages", page_start, page_count);
}

void do_e_efuse_read(spdio_t* io, uint32_t block_id)
{
    DEG_LOG(I, "e_efuse_read: block_id=0x%x", block_id);
    WRITE32_LE(io->temp_buf, block_id);
    WRITE32_LE(io->temp_buf + 4, 1);
    encode_msg_nocpy(io, BSL_CMD_E_EFUSE_READ, 8);
    send_msg(io);
    if (!recv_msg(io)) ERR_EXIT("timeout reached\n");
    unsigned rt = recv_type(io);
    if (rt == BSL_REP_E_EFUSE_READ)
    {
        uint32_t val = READ32_LE(io->raw_buf + 4);
        DEG_LOG(I, "eFuse[0x%x] = 0x%x", block_id, val);
    }
    else
    {
        DEG_LOG(W, "unexpected response (%s : 0x%04x)", get_bsl_enum_name(rt), rt);
        print_mem(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
    }
}

static void e_build_trustos_name(uint8_t* data, int selected_ab)
{
    memset(data, 0, 32);
    if (selected_ab > 0)
    {
        char name_ab[16];
        snprintf(name_ab, sizeof(name_ab), "trustos_%c", 96 + selected_ab);
        memcpy(data, name_ab, strlen(name_ab));
    }
    else
    {
        memcpy(data, "trustos", 7);
    }
    for (int i = 0; i < 32; i++)
        data[i] = (uint8_t)(data[i] ^ (uint8_t)(0x65 + i));
}

void do_e_pwn(spdio_t* io, int selected_ab)
{
    uint8_t* data = (uint8_t*)io->temp_buf;
    e_build_trustos_name(data, selected_ab);
    encode_msg_nocpy(io, BSL_CMD_E_CHECKPWN, 32);
    if (send_and_check(io) && READ32_LE(io->raw_buf + 4) == 7)
    {
        encode_msg_nocpy(io, BSL_CMD_E_PWN, 32);
        if (send_and_check(io))
            print_mem(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
    }
    else
    {
        print_mem(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
    }
}

void do_e_checkpwn(spdio_t* io, int selected_ab)
{
    uint8_t* data = (uint8_t*)io->temp_buf;
    e_build_trustos_name(data, selected_ab);
    encode_msg_nocpy(io, BSL_CMD_E_CHECKPWN, 32);
    if (send_and_check(io))
        print_mem(stderr, io->raw_buf + 4, READ16_BE(io->raw_buf + 2));
}

static void w_force_commit_table(spdio_t* io, partition_t* table, int count)
{
    if (!io || !table || count <= 0) return;

    uint8_t* buf = io->temp_buf;
    for (int i = 0; i < count; i++)
    {
        memset(buf, 0, 36 * 2);
        char a;
        int j;
        for (j = 0; (a = table[i].name[j]); j++)
            buf[j * 2] = (uint8_t)a;
        if (!j) ERR_EXIT("empty partition name\n");
        if (i + 1 == count) WRITE32_LE(buf + 0x48, ~0);
        else WRITE32_LE(buf + 0x48, (uint32_t)(table[i].size >> 20));
        buf += 0x4c;
    }
    encode_msg_nocpy(io, BSL_CMD_REPARTITION, count * 0x4c);
    if (send_and_check(io))
    {
        DEG_LOG(W, "w_force self-repair: repartition failed, device still holds \"w_force\" partition, fix it manually");
        return; // keep the flag so it can be retried
    }
    g_app_state.flash.w_force_repart = false;
    w_force_ids.clear();
    DEG_LOG(I, "w_force self-repair: repaired partition table written back");
}

void w_force_self_repair(spdio_t* io, int CMethod)
{
    partition_t* table = CMethod ? io->Cptable : io->ptable;
    int count = CMethod ? io->part_count_c : io->part_count;
    w_force_commit_table(io, table, count);
}

// Payload tables, anchor and layout constants are stored obfuscated and are
// rebuilt in memory right before use.
namespace {
volatile uint8_t pwn_seed = 0x5B;
volatile uint32_t pwn_seed32 = 0xA5C39E71u;

inline uint8_t pwn_k(size_t i)
{
    return (uint8_t)(pwn_seed + (uint8_t)(i * 0x1D));
}

inline uint32_t pwn_d32(uint32_t v)
{
    return v ^ pwn_seed32;
}

inline void pwn_dbuf(uint8_t* dst, const uint8_t* src, size_t n)
{
    for (size_t i = 0; i < n; i++)
        dst[i] = (uint8_t)(src[i] ^ pwn_k(i));
}
}

static const uint8_t pwn_blob_a[] = {
    0x5b, 0x78, 0x95, 0xb2, 0xcf, 0xec, 0x09, 0x26, 0x53, 0x60, 0x7d, 0x9a, 0xa7, 0xd4, 0xf1, 0x0e,
    0x2b, 0x48, 0x65, 0x82, 0x9f, 0xbc, 0xd9, 0xf6, 0x13, 0x30, 0x4d, 0x6a, 0x87, 0xa4, 0xc1, 0xde,
    0x7b, 0x70, 0x35, 0x37, 0x4f, 0x8c, 0xa9, 0xd6, 0xe6, 0x00, 0x1d, 0x3a, 0x57, 0x74, 0x91, 0xae,
    0xdf, 0x17, 0x8b, 0xa2, 0x1f, 0x5c, 0x71, 0x96, 0xb6, 0xd0, 0xed, 0x0a, 0x27, 0x44, 0x61, 0x7e,
    0x1b, 0xd0, 0xd5, 0x97, 0x0f, 0x2c, 0x49, 0x66, 0x83, 0xb0, 0x9d, 0xda, 0xf1, 0x15, 0x31, 0x4f,
    0x7f, 0x77, 0x2b, 0x42, 0xdf, 0xfc, 0x19, 0x36, 0x5b, 0x70, 0xad, 0xaa, 0xc2, 0xe5, 0x01, 0x1f
};

static const uint8_t pwn_blob_b[] = {
    0x5b, 0x78, 0x95, 0xb2, 0xcf, 0xec, 0x09, 0x26, 0x53, 0x60, 0x7d, 0x9a, 0xa7, 0xd4, 0xf1, 0x0e,
    0x2b, 0x48, 0x65, 0x82, 0x9f, 0xbc, 0xd9, 0xf6, 0x13, 0x30, 0x4d, 0x6a, 0x87, 0xa4, 0xc1, 0xde,
    0x7b, 0x5c, 0x35, 0x37, 0x4f, 0x8c, 0xa9, 0xd6, 0xe6, 0x00, 0x1d, 0x3a, 0x57, 0x74, 0x91, 0xae,
    0xdf, 0x17, 0x8b, 0xa2, 0x1f, 0x5c, 0x71, 0x96, 0xb6, 0xd0, 0xed, 0x0a, 0x27, 0x44, 0x61, 0x7e,
    0x1b, 0xfc, 0xd5, 0x97, 0x0f, 0x2c, 0x49, 0x66, 0x83, 0xb0, 0x9d, 0xda, 0xf1, 0x15, 0x31, 0x4f,
    0x7f, 0x77, 0x2b, 0x42, 0xdf, 0xfc, 0x19, 0x36, 0x5b, 0x70, 0xad, 0xaa, 0xc2, 0xe5, 0x01, 0x1f
};

static const uint8_t pwn_anchor[] = {
    0x09, 0x37, 0xd8, 0xf1, 0x80, 0xa8, 0x4c
};

typedef struct {
    const char* n;
    uint32_t a, b, c, e;
    const uint8_t* blob;
    unsigned blob_n;
} pwn_desc_t;

static const pwn_desc_t pwn_desc[] = {
    { "9360", 0xC0C3ADEDu, 0xC0C31E71u, 0xC0C3C5B1u, 0x1BC39E71u, pwn_blob_a, sizeof(pwn_blob_a) },
    { "9632", 0xC0C391EDu, 0xC0C31E71u, 0xC0C3A9B1u, 0x1BC39E71u, pwn_blob_b, sizeof(pwn_blob_b) },
};

static int pwn_scan_a(const uint8_t* img, size_t size, uint32_t img_base,
                      uint32_t* tbl_out)
{
    uint8_t anchor[sizeof(pwn_anchor)];
    const size_t alen = sizeof(anchor);
    size_t i;
    pwn_dbuf(anchor, pwn_anchor, alen);
    for (i = 0; i + alen <= size; i += 8)
    {
        size_t p;
        if (memcmp(img + i, anchor, alen)) continue;
        if (i < 8) continue;
        p = i - 8;
        while (p >= 8)
        {
            uint32_t v, hi;
            memcpy(&v, img + p - 8, 4);
            memcpy(&hi, img + p - 4, 4);
            if (hi || v < img_base || v >= img_base + size) break;
            p -= 8;
        }
        *tbl_out = img_base + (uint32_t)p;
        DBG_LOG("pwnexec: usb vtable 0x%x", (unsigned)*tbl_out);
        return 1;
    }
    return 0;
}

static int pwn_check_b(const uint8_t* img, size_t size, uint32_t img_base, size_t off, int n)
{
    int i;
    for (i = 0; i < n; i++)
    {
        uint32_t v, hi;
        if (off + (size_t)i * 8 + 8 > size) return 0;
        memcpy(&v, img + off + (size_t)i * 8, 4);
        memcpy(&hi, img + off + (size_t)i * 8 + 4, 4);
        if (hi || v < img_base || v >= img_base + size) return 0;
    }
    return 1;
}

static int pwn_scan_c(const uint8_t* img, size_t size, uint32_t img_base,
                                uint32_t usb_first, uint32_t* out, int max_out)
{
    uint32_t first;
    size_t off, off2;
    int n = 0;
    for (off = 0; off + 0x40 <= size && n + 2 <= max_out; off += 8)
    {
        if (!pwn_check_b(img, size, img_base, off, 8)) continue;
        if (off >= 8 && pwn_check_b(img, size, img_base, off - 8, 8)) continue;
        memcpy(&first, img + off, 4);
        if (first >= usb_first) continue;
        for (off2 = off + 8; off2 + 0x40 <= size; off2 += 8)
            if (!memcmp(img + off, img + off2, 0x40)) break;
        if (off2 + 0x40 > size) continue;
        out[n++] = img_base + (uint32_t)off;
        out[n++] = img_base + (uint32_t)off2;
        DBG_LOG("pwnexec: uart vtable 0x%x (twin 0x%x)",
                (unsigned)out[n - 2], (unsigned)out[n - 1]);
    }
    return n;
}

// Raw bulk write, bypassing HDLC/BSL framing. len == 0 sends a ZLP.
static int pwn_write_d(spdio_t* io, uint8_t* buf, unsigned len)
{
#if USE_LIBUSB
    int sent = 0;
    int err = libusb_bulk_transfer(io->dev_handle, io->endp_out,
                                   len ? buf : nullptr, (int)len, &sent, io->timeout);
    if (err < 0)
    {
        DBG_LOG("bulk transfer failed: %s", libusb_error_name(err));
        return -1;
    }
    return sent == (int)len ? 0 : -1;
#else
    if (!len) return 0;
    return call_Write(io->handle, buf, (int)len) == (int)len ? 0 : -1;
#endif
}

int jack_fdl1(spdio_t* io, const char* img_fn, const char* platform)
{
    uint8_t *img = nullptr, *file_img = nullptr, *payload = nullptr, *enc = nullptr;
    uint8_t end_byte = HDLC_HEADER;
    size_t img_size = 0, len, poff, nblocks = 0, blk = 0, keep = 0, scan_size;
    const pwn_desc_t* L = nullptr;
    uint32_t dst_addr, img_addr, usb_ctrl_addr, patch_at[10];
    uint32_t usb_tbl = 0, usb_first = 0, uart_tbls[4] = {0};
    int npatch = 0, k, nu, i;
    uint64_t jack_val;
    size_t win;
    unsigned chunk = 512; // chunk <= 768
    unsigned long long time0;

    if (!io || !platform) return 0;

    int np = (int)(sizeof(pwn_desc) / sizeof(pwn_desc[0]));
    for (k = 0; k < np; k++)
        if (!strcmp(pwn_desc[k].n, platform)) break;
    if (k == np)
    {
        DBG_LOG("pwnexec: unknown platform %s (supported: 9360, 9632)", platform);
        return 0;
    }
    L = &pwn_desc[k];

    dst_addr = pwn_d32(L->a);
    img_addr = pwn_d32(L->b);
    usb_ctrl_addr = pwn_d32(L->c);
    jack_val = (uint64_t)pwn_d32(L->e);
    win = (size_t)pwn_d32(0xA5C22671u);
    DBG_LOG("pwnexec: platform %s: dst 0x%x, image base 0x%x, usb ctrl 0x%x",
            L->n, (unsigned)dst_addr, (unsigned)img_addr, (unsigned)usb_ctrl_addr);

    if (img_fn)
    {
        size_t n = 0;
        file_img = loadfile(img_fn, &n, 0);
        if (!file_img)
        {
            DBG_LOG("pwnexec: failed to load %s", img_fn);
            return 0;
        }
        img = file_img;
        img_size = n;
    }
    else
    {
        img = g_fdl1_img;
        img_size = g_fdl1_img_size;
        if (!img)
        {
            DBG_LOG("pwnexec: no cached FDL1 image, send it first or use pwnexecd");
            return 0;
        }
    }

    if (!img_size || img_addr <= dst_addr)
    {
        DBG_LOG("pwnexec: invalid FDL1 image");
        if (file_img) delete[](file_img);
        return 0;
    }

    scan_size = img_size < win ? img_size : win;
    if (!pwn_scan_a(img, scan_size, img_addr, &usb_tbl))
    {
        DBG_LOG("pwnexec: anchor not found");
        if (file_img) delete[](file_img);
        return 0;
    }
    if ((size_t)(usb_tbl - img_addr) + 4 > img_size)
    {
        DBG_LOG("pwnexec: usb vtable outside image");
        if (file_img) delete[](file_img);
        return 0;
    }
    memcpy(&usb_first, img + (usb_tbl - img_addr), 4);
    patch_at[npatch++] = usb_tbl + 8;
    nu = pwn_scan_c(img, scan_size, img_addr, usb_first, uart_tbls, 4);
    for (i = 0; i < nu && npatch < (int)(sizeof(patch_at) / sizeof(patch_at[0])); i++)
        patch_at[npatch++] = uart_tbls[i] + 0x18;
    DBG_LOG("pwnexec: %d jack slot(s) will be patched", npatch);

    len = (size_t)(img_addr - dst_addr) + win;
    payload = (uint8_t*)calloc(1, len);
    if (!payload) ERR_EXIT("malloc failed\n");
    keep = img_size < win ? img_size : win;
    memcpy(payload + (img_addr - dst_addr), img, keep);

    DBG_LOG("pwnexec: image %s, %u bytes (0..0x%x)",
            img_fn ? img_fn : "<cached>", (unsigned)img_size, (unsigned)(img_size - 1));
    DBG_LOG("pwnexec: frame = 0x7e + %u bytes + 0x7e, written to 0x%x..0x%x",
            (unsigned)len, (unsigned)dst_addr, (unsigned)(dst_addr + len - 1));
    DBG_LOG("pwnexec:   0x%x..0x%x <- fill 0x00 (%u bytes)",
            (unsigned)dst_addr, (unsigned)(img_addr - 1), (unsigned)(img_addr - dst_addr));
    DBG_LOG("pwnexec:   0x%x..0x%x <- image",
            (unsigned)img_addr, (unsigned)(dst_addr + len - 1));

    // The image has been copied into the payload, so the cached copy can go.
    if (file_img) delete[](file_img);
    else
    {
        delete[](g_fdl1_img);
        g_fdl1_img = nullptr;
        g_fdl1_img_size = 0;
    }

    uint8_t ctrl[sizeof(pwn_blob_a)];
    if (L->blob_n > sizeof(ctrl))
    {
        DBG_LOG("pwnexec: invalid ctrl descriptor");
        free(payload);
        return 0;
    }
    pwn_dbuf(ctrl, L->blob, L->blob_n);
    size_t off = (size_t)(usb_ctrl_addr - dst_addr);
    if (off + L->blob_n > len)
    {
        DBG_LOG("pwnexec: usb ctrl block outside payload");
        free(payload);
        return 0;
    }
    memcpy(payload + off, ctrl, L->blob_n);
    DBG_LOG("pwnexec:   0x%x..0x%x <- USB ctrl/desc (%s dump, %u bytes)",
            (unsigned)usb_ctrl_addr,
            (unsigned)(usb_ctrl_addr + L->blob_n - 1),
            L->n, L->blob_n);

    for (k = 0; k < npatch; k++)
    {
        uint64_t val = jack_val;
        size_t poff_patch;
        if (patch_at[k] < dst_addr)
        {
            DBG_LOG("pwnexec: patch slot 0x%x below payload", (unsigned)patch_at[k]);
            free(payload);
            return 0;
        }
        poff_patch = (size_t)(patch_at[k] - dst_addr);
        if (poff_patch + 8 > len)
        {
            DBG_LOG("pwnexec: patch slot 0x%x outside payload", (unsigned)patch_at[k]);
            free(payload);
            return 0;
        }
        memcpy(payload + poff_patch, &val, 8);
        DBG_LOG("pwnexec:   [0x%x] = 0x%llx bytes ",
                (unsigned)patch_at[k], (unsigned long long)jack_val);
        print_mem(stderr, payload + poff_patch, 8);
    }

    enc = (uint8_t*)malloc((size_t)chunk * 2 + 2);
    if (!enc)
    {
        free(payload);
        ERR_EXIT("malloc failed\n");
    }

    time0 = GetTickCount64();
    if (pwn_write_d(io, &end_byte, 1)) ERR_EXIT("usb_send failed (frame head)\n");
    for (poff = 0; poff < len;)
    {
        int n = spd_transcode_max(payload + poff, (int)(len - poff), (int)chunk);
        int e = spd_transcode(enc, payload + poff, n);
        nblocks++;
        blk++;
        if (pwn_write_d(io, enc, (unsigned)e))
        {
            DBG_LOG("\npwnexec: FAILED at block %u: payload 0x%x..0x%x -> device 0x%x..0x%x, wire %d",
                    (unsigned)blk, (unsigned)poff, (unsigned)(poff + n - 1),
                    (unsigned)(dst_addr + poff), (unsigned)(dst_addr + poff + n - 1), e);
            DBG_LOG("pwnexec: delivered %u/0x%x payload bytes in %llums,"
                    " last device byte written: 0x%x",
                    (unsigned)poff, (unsigned)len,
                    GetTickCount64() - time0, (unsigned)(dst_addr + poff - 1));
            ERR_EXIT("usb_send failed\n");
        }
#if USE_LIBUSB
        if (io->endp_out_blk > 0 && !((unsigned)e % io->endp_out_blk))
        {
            if (pwn_write_d(io, nullptr, 0))
                ERR_EXIT("usb_send (zlp) failed at payload 0x%x\n", (unsigned)poff);
        }
#endif
        poff += n;
        if (io->verbose >= 1)
            DBG_LOG("pwnexec: device 0x%x..0x%x",
                    (unsigned)(dst_addr + poff - n), (unsigned)(dst_addr + poff - 1));
        else
            print_progress_bar(io, poff, len, time0);
        usleep(1000);
    }
    if (pwn_write_d(io, &end_byte, 1)) ERR_EXIT("usb_send failed (frame tail)\n");
    if (io->verbose < 1) print_progress_bar(io, len, len, time0);
    unsigned long long ms = GetTickCount64() - time0 + 1;
    DBG_LOG("\npwnexec: frame sent: %u payload bytes, %u blocks, %llums (%.0f KB/s)",
            (unsigned)len, (unsigned)nblocks, ms, (double)len / (double)ms);
    free(enc);
    free(payload);
    return 1;
}

