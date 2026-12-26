# SFD Tool 使用说明

SFD Tool 是一个面向 Spreadtrum / UNISOC 设备的跨平台刷机与维护工具，
同时提供 **图形界面（GUI）** 和 **命令行（CLI）** 两种使用方式。

它主要用于：

- 备份 / 还原设备分区；
- 刷写 PAC 固件包；
- 进行手动低级操作（按地址读写、执行代码等）；
- 执行一些高级维护功能（如 AVB 相关操作、调试辅助等）。

> 更完整的图形界面使用说明请阅读
> **[docs/USER_GUIDE_ZH.md](docs/USER_GUIDE_ZH.md)**。

---

**提示：SFD Tool对Windows7的维护已停止，其原因是GTK开发团队于2026年10月17日停止了对MinGW64预编译包的维护。**

## 支持平台与预编译包

当前主要支持并测试的运行平台：

- **Windows 10/11 x64**
- **Linux x86_64**（如 Debian/Ubuntu、部分 RPM 系发行版）
- **macOS**（近期版本）
- **Termux / Android**（仅命令行模式，通过 `--no-gui`）


GitHub Releases 中通常会提供：

- Windows x64 可执行文件（LibUSB / SPRD 驱动版本）；
- Linux `.deb` / `.rpm` 安装包；
- macOS `.dmg` 应用包。

Arch Linux 用户可以使用此AUR包：

[sfd_tool_arch_aur_package](https://aur.archlinux.org/packages/sfd-tool)

具体支持的系统版本和产物名称，请以最新 Release 页面和
[.github/workflows/build.yml](.github/workflows/build.yml) 为准。

![Logo](icon.png)

![License](https://img.shields.io/github/license/C-Hidery/sfd_tool)

**GPL-3.0-or-later**

## 介绍


这是工具'spreadtrum_flash'的增强版本


**(这个版本添加了GTK4图形化)**

[spreadtrum_flash](https://github.com/TomKing062/spreadtrum_flash)

---

编译之前:

``` bash
# Ubuntu/Debian
sudo apt install libusb-1.0-0-dev gcc g++ libgtk-4-dev libzip-dev pkg-config make cmake gettext nlohmann-json3-dev libxml2-dev
# Fedora/RHEL
sudo dnf install gcc-c++ gtk4-devel libusb1-devel libusb1 libzip-devel pkgconf-pkg-config make cmake gettext json-devel libxml2-devel
# macOS
brew install libusb gtk4 libzip pkg-config make cmake gettext nlohmann-json libxml2
# Android(Termux)
pkg install x11-repo
pkg install termux-api libusb clang git pkg-config gtk4 glib pango libcairo gdk-pixbuf at-spi2-core xorgproto xorg-util-macros make cmake attr gettext nlohmann-json libxml2 libzip
```

然后make:
``` bash
make
# Termux
make termux
# Locales 国际化
make locales
```

在Termux上使用（无GUI）:

``` bash
# 搜索OTG设备
termux-usb -l
#输出示例
#[
#  "/dev/bus/usb/xxx/xxx"
#]
# 授权OTG设备(示例)
termux-usb -r /dev/bus/usb/xxx/xxx
# 运行
termux-usb -e './sfd_tool --no-gui --usb-fd' /dev/bus/usb/xxx/xxx
```

**警告：你可能需要使用ROOT权限运行工具！**

---

***对比spd_dump修改的一些CLI命令:***

    part_table [FILE PATH]

**等效于`partition_list`命令.**

    exec_addr [BINARY FILE] [ADDR]
    
**已修改, 你需要提供文件路径和发送地址**

    exec <ADDR>

**已修改, 在执行FDL1是需要提供FDL1地址**

    read_spec [PART NAME] [OFFSET] [SIZE] [FILE]

**已修改, 等效于`read_part`命令，`read_part` 之后就等同于 `r`**

    --no-fdl

**新参数, 如果你想在SPRD4下无FDL刷机，那么执行它.**

    cptable
    
**新命令, 如果分区表不可用，可在FDL2下使用兼容性模式读取分区表**

    --no-gui

**新参数，无GUI启动工具（下文也会提到）**

    dis_avb_tos
    
**新命令，谨慎使用**

    --tool-mode

**新参数，你可以使用一些不需要设备连接的命令，使用`exit`退出**

## GUI下的重连模式

您可以用下面的参数启动`sfd_tool`:

    --reconnect

这个选项将使工具尝试重连设备，等效于CLI模式中的`-r`参数

## PAC刷写

**当你决定刷写PAC固件时，设备可以处于任意模式**

**工具将根据阶段来执行PAC里的FDL文件**

当然，你可以手动执行自己的FDL再来烧录

注意事项：

 - 厂商魔改的PAC固件 (比如OPPO、Realme) 不支持
 - 已解包 PAC：GUI 勾选「Load from a folder」后选择目录；CLI 使用 `pac <目录>` 直接加载。


### 已解包 PAC 文件夹加载

除了 `.pac` 文件，也可以直接加载已经解包的 PAC 目录：

- GUI：勾选「Load from a folder」后用「...」选择目录，再点击「Unpack PAC」；
- CLI：`pac <目录>`，不需要提供解包路径。

解包目录中没有原始 PAC 文件表，工具会按以下方式重建文件与 XML 条目的对应关系：

1. 读取目录中的 XML，按产品名/Scheme 取出 `<File>` 列表（`ID`、`IDAlias`、`Type`、`Block id/Base`、`Flag` 等）；
2. 枚举目录中的镜像文件，将文件名、去掉扩展名后的名称与 XML 的 `ID`、`IDAlias`、`Block id` 进行比较；
3. 支持 FDL1/FDL2 前缀等特殊匹配；
4. 优先采用高置信度匹配，证据不足时再使用低权重匹配；不会按目录顺序强行配对；
5. 匹配不到的文件或 XML 条目会告警并跳过，不会写入错误分区；
6. 没有 `<Partitions>` 的 XML 按 RDA Table PAC 处理，使用 XML 中的物理 `Base` 地址；
7. 依赖原始 PAC 文件表的功能（APR 时间戳、PAC 完整性/CRC 校验等）会跳过或降级。

**警告：此功能通过文件名和 XML 线索进行匹配（不会强行匹配）。如果厂商将文件名设为与分区名/ID 没有任何关联的信息，工具将无法可靠匹配这些文件，并会跳过它们。需要完全一致的行为时，请使用原始 `.pac` 文件。**

## 警告 - 禁用 VERITY 与 AVB

**命令：** `dis_avb_tos [BACKUP FILE]` / `verity 0` / `bl 0` / `e_bl [BACKUP MISCDATA PATH]`

此命令将**禁用**您设备上的 Android DM-verity 和 AVB 安全校验机制。

## 后果说明

- 您的设备将**失去系统完整性保护**
- 以下应用可能**停止工作**：
  - 银行 App 和 Google Pay
  - 使用指纹/密码支付的应用（微信支付、支付宝等）
  - Netflix 高清播放及部分 DRM 保护内容
  - 带有反作弊保护的游戏
- 恶意软件可在无任何警告的情况下轻松修改您的系统
- 您的设备将变得极易遭受数据窃取攻击
- 用户须了解风险并承担此操作所带来的后果

## 操作前须知

**完整的备份在操作前很重要！**

- 对于  `dis_avb_tos`，SFD Tool 会自动备份您的 `trustos` 分区
- 对于  `e_bl`, SFD Tool 会自动备份您的`miscdata`分区
- **请妥善保管此备份** - 恢复时需要用到

## 如何恢复

对于`verity 0`, 使用命令：`verity 1`

对于 `dis_avb_tos`，刷回备份文件

对于 `bl 0`, 使用命令: `bl 1`

对于 `e_bl`, 刷回备份文件并恢复出厂设置

**如果这些操作不生效，请刷回所有的分区备份！**

[更多技术细节](https://github.com/TomKing062/unisoc_chipram_signcheck_exploit/)

---

## 主要功能概览

- **图形界面（GTK4）**
  - 「连接」页：设备连接与基本信息。
  - 「分区操作」页：分区列表、备份、还原、从文件夹批量还原等。
  - 「PAC 刷写」页：加载 PAC、查看分区、选择刷写内容并执行刷机。
  - 「自动化任务」页：加载 ZIP 自动化包，检查分区兼容性，按 `actions` 执行命令并查看日志（[说明](docs/AUTOMATED_TASK_ZH.md)）。
  - 「手动操作」页：按地址读写、执行指定地址代码等高级操作。
  - 「高级操作」页：其他高风险维护功能。
  - 「高级设置」页：块大小模式、调试选项等全局设置。
  - 「调试设置」页：日志等级、实验性开关等。
  - 「日志」页：运行时日志查看。
  - 「关于」页：版本信息和 [docs/VERSION_LOG.md](docs/VERSION_LOG.md) 中的更新记录。

- **分区备份 / 还原**
  - 支持单分区备份/还原；
  - 使用统一的 `PartitionReadService` 与块大小模式，避免对齐问题；
  - 支持 **从文件夹批量还原**：从一个目录中自动匹配多个分区镜像并一次性刷写。

- **PAC 刷机**
  - 解析 PAC 文件，展示其中的分区列表；
  - 按选项执行 PAC 刷机流程；
  - 可以只解析 PAC，不立即刷写。

- **自动化任务包**
  - 加载包含 `package.json` 和可选 `images/` 的 ZIP 包；
  - 按包内分区表检查设备分区是否存在、大小是否匹配；
  - 按顺序执行 `write_part`、`repartition`、`reset` 等命令；
  - 页面底部提供独立日志窗口。

- **命令行模式（CLI）**
  - 使用 `--no-gui` 参数在终端中运行；
  - 提供读取分区表、按地址读取、执行代码等命令；
  - 完整命令列表请使用 `sfd_tool --help` 或 Linux 下 `man sfd-tool` 查看。

---

## 构建方式（CMake）

项目使用 **CMake** 作为主要构建系统，根目录下的旧版 Makefile 仅作为历史兼容参考。

最简单的 out-of-source 构建示例：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

不同平台可选择不同生成器：

- Windows：Visual Studio 生成器；
- macOS / Linux：Ninja 或 Unix Makefiles。

详细说明请参考：

- [docs/AUTOMATED_TASK_ZH.md](docs/AUTOMATED_TASK_ZH.md) – 自动化任务包格式与命令说明；
- [docs/cmake.md](docs/cmake.md) – CMake 使用说明（中文，包含 per-user 配置与 `ui_language`）；
- [docs/cmake_EN.md](docs/cmake_EN.md) – CMake 使用说明（英文简版）。


---

## 运行与使用

### 图形界面

构建完成后，从构建目录启动 GUI，可例如：

```bash
./build/sfd_tool
```

安装后可以通过桌面菜单或执行 `sfd_tool` 启动。

图形界面的详细使用步骤（包括「从文件夹还原」、「高级操作」等）
请阅读 [docs/USER_GUIDE_ZH.md](docs/USER_GUIDE_ZH.md)。

### 命令行模式

在终端中以命令行方式运行：

```bash
sfd_tool --no-gui --help
```

常见用法示例：

- 查看分区表；
- 按地址读取数据到文件；
- 执行指定地址的代码；
- 使用 `--no-fdl` 等参数控制启动方式。

**注意：** CLI 命令列表随版本演进，权威说明以 `--help` 输
出和 `man sfd-tool` 为准，本项目文档只给出典型示例。

---

## 配置文件与多语言

SFD Tool 在不同平台上使用 per-user 配置文件保存用户偏好，
包括 UI 语言、最近使用路径等。配置文件路径由 `config_service`
统一管理，一般位于当前用户目录下。

关键字段：

- `ui_language`：`auto` / `zh_CN` / `zh_TW` / `ja_JP` / `ko_KR` / `es_ES` / `fr_FR` / `de_DE` / `ru_RU` / `pt_BR` / `pt_PT` / `en_US`；
- 旧版本可能在项目根目录存放配置文件，首次运行新版本时会自动迁移。

更多细节请查看 [docs/cmake.md](docs/cmake.md) 中关于配置与语言的章节。

---

## 文档索引

- **中文用户手册（权威 GUI & CLI 使用说明）**
  - [docs/USER_GUIDE_ZH.md](docs/USER_GUIDE_ZH.md)
- **英文总览**
  - [README.md](README.md)
- **架构与开发说明**
  - [ARCHITECTURE.md](ARCHITECTURE.md)
- **构建与配置**
  - [docs/cmake.md](docs/cmake.md)
  - [docs/cmake_EN.md](docs/cmake_EN.md)
- **发布与 CI（维护者）**
  - [docs/RELEASE_GUIDE_ZH.md](docs/RELEASE_GUIDE_ZH.md)
  - CI 工作流：[.github/workflows/build.yml](.github/workflows/build.yml)
- **更新日志**
  - [docs/VERSION_LOG.md](docs/VERSION_LOG.md) – 在「关于」页展示。

---

## 风险提示与免责声明

对设备分区和引导链进行写入操作具有较高风险，
错误操作可能导致设备变砖或数据永久丢失。

- 强烈建议在任何刷写和高级操作前先完整备份关键分区；
- 对不理解的选项与功能不要轻易尝试；
- 仔细阅读用户手册以及界面上的警告提示，特别是
  「高级操作」相关内容。

本项目遵循 GPL 等开源许可证发布，详细信息请参见仓库中的 LICENSE 及相关说明。

## 无root权限运行SFD Tool?

实际上，SFD Tool可以在没有root权限的情况下正常运行，但首先需要添加一条`udev`规则。

创建`/etc/udev/rules.d/80-spd.rules`，写入这一条：

```text
SUBSYSTEMS=="usb", ATTRS{idVendor}=="1782", ATTRS{idProduct}=="4d00", MODE="0666", TAG+="uaccess"
```

`80-spd.rules`也在仓库中，可以直接使用
