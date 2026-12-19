#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "pac_extract.h"
#include "common.h"

namespace
{
// ---------------------------------------------------------------------------
// 构造一个最小可用的 PAC（V2 布局）。PacFile::load() 只校验 magic /
// dir_offset / file_count / struct_size，因此不需要真实 CRC。
// ---------------------------------------------------------------------------
constexpr std::size_t kHeadSize = 2124;
constexpr std::size_t kEntrySize = 2580;

struct FakeFile
{
    std::string id;
    std::string name;
    uint32_t type = 1;     // PAC 表里的 nFileFlag：0=操作项 1=有数据
    uint32_t nsize = 0;    // 文件大小
    std::string payload;   // 实际数据（nsize 会自动对齐）
};

void put_u16(std::vector<uint8_t>& buf, std::size_t off, const std::string& s, std::size_t max_chars)
{
    for (std::size_t i = 0; i < s.size() && i < max_chars - 1; ++i)
    {
        buf[off + i * 2] = static_cast<uint8_t>(s[i]);
        buf[off + i * 2 + 1] = 0;
    }
}

void put_u32(std::vector<uint8_t>& buf, std::size_t off, uint32_t v)
{
    std::memcpy(buf.data() + off, &v, sizeof(v));
}

std::string make_pac_file(const std::string& path, const std::string& fw_name,
                          const std::vector<FakeFile>& files)
{
    std::vector<uint8_t> buf(kHeadSize + kEntrySize * files.size(), 0);

    put_u16(buf, 0, "BP_R2.0.1", 24);
    put_u32(buf, 48, static_cast<uint32_t>(buf.size()));
    put_u16(buf, 52, fw_name, 256);
    put_u16(buf, 564, "V1", 256);
    put_u32(buf, 1076, static_cast<uint32_t>(files.size()));
    put_u32(buf, 1080, static_cast<uint32_t>(kHeadSize));
    put_u16(buf, 1104, fw_name, 100);
    put_u32(buf, 2116, 0xFFFAFFFAu);  // ~0x50005

    std::size_t data_off = kHeadSize + kEntrySize * files.size();
    for (std::size_t i = 0; i < files.size(); ++i)
    {
        const FakeFile& f = files[i];
        const std::size_t base = kHeadSize + i * kEntrySize;
        put_u32(buf, base + 0, static_cast<uint32_t>(kEntrySize));
        put_u16(buf, base + 4, f.id, 256);
        put_u16(buf, base + 516, f.name, 256);
        put_u32(buf, base + 1540, f.nsize);
        put_u32(buf, base + 1544, f.type);
        put_u32(buf, base + 1548, (f.nsize != 0) ? 1u : 2u);  // nCheckFlag
        put_u32(buf, base + 1552, static_cast<uint32_t>(data_off));

        if (f.nsize != 0)
        {
            buf.resize(data_off + f.nsize, 0xCD);
            data_off += f.nsize;
        }
    }

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.good());
    out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
    out.close();
    return path;
}

std::string xml_doc(const std::string& product, const std::string& files_xml)
{
    return "<BMAConfig><ProductList><Product name=\"" + product +
           "\"><SchemeName>S1</SchemeName></Product></ProductList>"
           "<SchemeList><Scheme name=\"S1\">" + files_xml + "</Scheme></SchemeList></BMAConfig>";
}

class TempPac
{
public:
    explicit TempPac(const std::string& name) : path_("test_pac_plan_" + name + ".pac") {}
    ~TempPac() { std::remove(path_.c_str()); }
    std::string path() const { return path_; }

private:
    std::string path_;
};

bool load(PacFile& pac, const std::string& path)
{
    return pac.load(path.c_str());
}
}  // namespace

TEST_CASE("pac_plan: execution order follows the XML scheme, not the PAC table")
{
    TempPac pac_path("order");
    std::vector<FakeFile> files = {
        {"BOOT", "boot.img", 1, 16, "0123456789abcdef"},
        {"EraseSPL", "", 0, 0, ""},
        {"FDL", "fdl1.bin", 0x101, 8, "fdl1data"},
        {"SPLLoader", "spl.bin", 1, 8, "spldata!"},
        {"PhaseCheck", "", 0, 0, ""},
    };
    make_pac_file(pac_path.path(), "demo", files);

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo",
        "<File><ID>FDL</ID><Type>FDL</Type><Flag>1</Flag><CheckFlag>1</CheckFlag>"
        "<Block id=\"fdl\"><Base>0x5000</Base><Size>0x0</Size></Block></File>"
        "<File><ID>EraseSPL</ID><Type>EraseFlash2</Type><Flag>0</Flag><CheckFlag>2</CheckFlag>"
        "<Block id=\"uboot\"><Base>0x0</Base><Size>0x0</Size></Block></File>"
        "<File><ID>PhaseCheck</ID><Type>CODE2</Type><Flag>0</Flag><CheckFlag>2</CheckFlag>"
        "<Block id=\"miscdata\"><Base>0x0</Base><Size>0x100000</Size></Block></File>"
        "<File><ID>BOOT</ID><Type>CODE2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
        "<Block id=\"boot\"><Base>0x0</Base><Size>0x0</Size></Block></File>"
        "<File><ID>SPLLoader</ID><Type>UBOOT_LOADER2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
        "<Block id=\"splloader\"><Base>0x80000000</Base><Size>0x0</Size></Block></File>")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    REQUIRE(plan.size() == 5);

    CHECK(plan[0].pac_id == "FDL");
    CHECK(plan[0].kind == pac_plan::Kind::Skip);

    CHECK(plan[1].pac_id == "EraseSPL");
    CHECK(plan[1].kind == pac_plan::Kind::Erase);
    CHECK(plan[1].partition == "uboot");

    CHECK(plan[2].pac_id == "PhaseCheck");
    CHECK(plan[2].kind == pac_plan::Kind::Unsupported);
    CHECK(plan[2].partition == "miscdata");

    CHECK(plan[3].pac_id == "BOOT");
    CHECK(plan[3].kind == pac_plan::Kind::Flash);
    CHECK(plan[3].partition == "boot");
    CHECK(plan[3].pac_size == 16);

    CHECK(plan[4].pac_id == "SPLLoader");
    CHECK(plan[4].kind == pac_plan::Kind::Flash);
    CHECK(plan[4].partition == "splloader");
}

TEST_CASE("pac_plan: Flag=1 entry without data in PAC is skipped")
{
    TempPac pac_path("nodata");
    std::vector<FakeFile> files = {{"GHOST", "", 1, 0, ""}};
    make_pac_file(pac_path.path(), "demo", files);

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo",
        "<File><ID>GHOST</ID><Type>CODE2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
        "<Block id=\"boot\"><Base>0x0</Base><Size>0x0</Size></Block></File>")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    REQUIRE(plan.size() == 1);
    CHECK(plan[0].kind == pac_plan::Kind::Skip);
    CHECK(plan[0].reason == "no data for this file in PAC");
}

TEST_CASE("pac_plan: PAC data not listed in XML becomes a leftover flash item")
{
    TempPac pac_path("leftover");
    std::vector<FakeFile> files = {
        {"BOOT", "boot.img", 1, 8, "bootdata"},
        {"EXTRA", "extra.bin", 1, 8, "extradat"},
    };
    make_pac_file(pac_path.path(), "demo", files);

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo",
        "<File><ID>BOOT</ID><Type>CODE2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
        "<Block id=\"boot\"><Base>0x0</Base><Size>0x0</Size></Block></File>")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    REQUIRE(plan.size() == 2);
    CHECK(plan[0].pac_id == "BOOT");
    CHECK(plan[0].kind == pac_plan::Kind::Flash);
    CHECK(plan[0].leftover == false);

    CHECK(plan[1].pac_id == "EXTRA");
    CHECK(plan[1].kind == pac_plan::Kind::Flash);
    CHECK(plan[1].leftover == true);
}

TEST_CASE("pac_plan: PAC product name with PAC_ prefix still matches XML")
{
    TempPac pac_path("prefix");
    std::vector<FakeFile> files = {{"BOOT", "boot.img", 1, 8, "bootdata"}};
    make_pac_file(pac_path.path(), "PAC_demo", files);

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo",
        "<File><ID>BOOT</ID><Type>CODE2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
        "<Block id=\"boot\"><Base>0x0</Base><Size>0x0</Size></Block></File>")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    REQUIRE(plan.size() == 1);
    CHECK(plan[0].pac_id == "BOOT");
    CHECK(plan[0].kind == pac_plan::Kind::Flash);
    CHECK(plan[0].pac_index == 0);
}

TEST_CASE("pac_plan: XML IDAlias matches the ID in the PAC table")
{
    TempPac pac_path("alias");
    std::vector<FakeFile> files = {{"NV_NR", "nv.bin", 1, 8, "nvdata!!"}};
    make_pac_file(pac_path.path(), "demo", files);

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo",
        "<File><ID>NVX</ID><IDAlias>NV_NR</IDAlias><Type>NV_COMM_SLOT</Type>"
        "<Flag>1</Flag><CheckFlag>2</CheckFlag>"
        "<Block id=\"nr_fixnv1_a\"><Base>0x0</Base><Size>0x0</Size></Block></File>")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    REQUIRE(plan.size() == 1);
    CHECK(plan[0].pac_id == "NVX");
    CHECK(plan[0].kind == pac_plan::Kind::Flash);
    CHECK(plan[0].partition == "nr_fixnv1_a");
    CHECK(plan[0].pac_index == 0);
}

TEST_CASE("pac_plan: empty PAC or empty XML yields an empty plan")
{
    TempPac pac_path("empty");
    make_pac_file(pac_path.path(), "demo", {});

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));

    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo", "")));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml);
    CHECK(plan.empty());
}

namespace
{
std::string spl_xml()
{
    return "<File><ID>SPLLoaderEMMC</ID><IDAlias>SPL_LOADER_EMMC</IDAlias>"
           "<Type>UBOOT_LOADER2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
           "<Block id=\"splloader\"><Base>0x80000000</Base><Size>0x0</Size></Block></File>"
           "<File><ID>SPLLoaderUFS</ID><IDAlias>SPL_LOADER_UFS</IDAlias>"
           "<Type>UBOOT_LOADER2</Type><Flag>1</Flag><CheckFlag>0</CheckFlag>"
           "<Block id=\"splloader\"><Base>0x80000000</Base><Size>0x0</Size></Block></File>";
}
}  // namespace

TEST_CASE("pac_plan: eMMC device flashes only SPLLoaderEMMC and skips SPLLoaderUFS")
{
    TempPac pac_path("spl_emmc");
    make_pac_file(pac_path.path(), "demo", {
        {"SPLLoaderEMMC", "spl_emmc.bin", 1, 8, "emmcSpl!"},
        {"SPLLoaderUFS", "spl_ufs.bin", 1, 8, "ufsSpl!!"},
    });

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));
    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo", spl_xml())));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml, pac_plan::kStorageEmmc);
    REQUIRE(plan.size() == 2);

    CHECK(plan[0].pac_id == "SPLLoaderEMMC");
    CHECK(plan[0].kind == pac_plan::Kind::Flash);
    CHECK(plan[1].pac_id == "SPLLoaderUFS");
    CHECK(plan[1].kind == pac_plan::Kind::Skip);
    CHECK(plan[1].reason.find("UFS") != std::string::npos);
}

TEST_CASE("pac_plan: UFS device flashes only SPLLoaderUFS and skips SPLLoaderEMMC")
{
    TempPac pac_path("spl_ufs");
    make_pac_file(pac_path.path(), "demo", {
        {"SPLLoaderEMMC", "spl_emmc.bin", 1, 8, "emmcSpl!"},
        {"SPLLoaderUFS", "spl_ufs.bin", 1, 8, "ufsSpl!!"},
    });

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));
    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo", spl_xml())));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml, pac_plan::kStorageUfs);
    REQUIRE(plan.size() == 2);

    CHECK(plan[0].pac_id == "SPLLoaderEMMC");
    CHECK(plan[0].kind == pac_plan::Kind::Skip);
    CHECK(plan[0].reason.find("eMMC") != std::string::npos);
    CHECK(plan[1].pac_id == "SPLLoaderUFS");
    CHECK(plan[1].kind == pac_plan::Kind::Flash);
}

TEST_CASE("pac_plan: unknown storage type keeps both SPL variants (legacy behavior)")
{
    TempPac pac_path("spl_unknown");
    make_pac_file(pac_path.path(), "demo", {
        {"SPLLoaderEMMC", "spl_emmc.bin", 1, 8, "emmcSpl!"},
        {"SPLLoaderUFS", "spl_ufs.bin", 1, 8, "ufsSpl!!"},
    });

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));
    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo", spl_xml())));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml, 0);
    REQUIRE(plan.size() == 2);
    CHECK(plan[0].kind == pac_plan::Kind::Flash);
    CHECK(plan[1].kind == pac_plan::Kind::Flash);
}

TEST_CASE("pac_plan: single SPL variant in the PAC is never filtered out")
{
    TempPac pac_path("spl_only_ufs");
    make_pac_file(pac_path.path(), "demo", {
        {"SPLLoaderUFS", "spl_ufs.bin", 1, 8, "ufsSpl!!"},
    });

    PacFile pac;
    REQUIRE(load(pac, pac_path.path()));
    PacXMLParser xml;
    REQUIRE(xml.loadFromString(xml_doc("demo", spl_xml())));

    const std::vector<pac_plan::Item> plan = pac_plan::build(pac, xml, pac_plan::kStorageEmmc);
    REQUIRE(plan.size() == 2);
    CHECK(plan[0].kind == pac_plan::Kind::Skip);   // EMMC：PAC 里没有数据
    CHECK(plan[1].pac_id == "SPLLoaderUFS");
    CHECK(plan[1].kind == pac_plan::Kind::Flash);  // 唯一变体，保留
}

TEST_CASE("PacXMLParser: reads the product-level <APR> flag")
{
    PacXMLParser xml;
    REQUIRE(xml.loadFromString(
        "<BMAConfig><ProductList>"
        "<Product name=\"demo\"><SchemeName>S1</SchemeName><APR>1</APR></Product>"
        "<Product name=\"other\"><SchemeName>S2</SchemeName><APR>0</APR></Product>"
        "</ProductList>"
        "<SchemeList><Scheme name=\"S1\"/><Scheme name=\"S2\"/></SchemeList></BMAConfig>"));

    CHECK(xml.getProductApr("demo") == 1);
    CHECK(xml.getProductApr("other") == 0);
    CHECK(xml.getProductApr("missing") == 0);
}

// ---------------------------------------------------------------------------
// 已解包目录：没有 PAC 文件表时，用 XML + 目录文件名重建。
// ---------------------------------------------------------------------------
#include <filesystem>

extern AppState g_app_state;
extern spdio_t*& io;

namespace
{
std::string write_file(const std::filesystem::path& path, const std::string& data)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.good());
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
    out.close();
    return path.string();
}
}  // namespace

TEST_CASE("pac_load_folder: rebuilds PAC table from XML and folder files")
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "sfd_tool_test_pac_folder";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);

    const std::string xml =
        "<BMAConfig><ProductList><Product name=\"demo\">"
        "<SchemeName>S</SchemeName></Product></ProductList>"
        "<SchemeList><Scheme name=\"S\">"
        "<File><ID>FDL</ID><IDAlias>FDL1</IDAlias><Type>FDL</Type>"
        "<Block><Base>0x5000</Base></Block><Flag>1</Flag><CheckFlag>1</CheckFlag></File>"
        "<File><ID>BOOT</ID><IDAlias>BOOT</IDAlias><Type>CODE2</Type>"
        "<Block id=\"boot\"><Base>0x0</Base></Block><Flag>1</Flag><CheckFlag>0</CheckFlag></File>"
        "<File><ID>Logo</ID><IDAlias>Logo</IDAlias><Type>CODE2</Type>"
        "<Block id=\"logo\"><Base>0x0</Base></Block><Flag>1</Flag><CheckFlag>0</CheckFlag></File>"
        "</Scheme></SchemeList>"
        "<Partitions><Partition id=\"boot\" size=\"35\"/>"
        "<Partition id=\"logo\" size=\"1\"/></Partitions></BMAConfig>";
    write_file(dir / "demo.xml", xml);
    write_file(dir / "fdl1.bin", std::string(16, 'f'));
    write_file(dir / "boot.img", std::string(32, 'b'));
    write_file(dir / "logo.bmp", std::string(8, 'l'));

    spdio_t fake{};
    io = &fake;

    REQUIRE(pac_load_folder(dir.string().c_str()));
    CHECK(g_app_state.flash.isPacFromFolder);
    CHECK(g_app_state.flash.pacFilePath.empty());

    auto find_entry = [](const std::string& id) -> const sprd_file_t* {
        for (int i = 0; i < g_app_state.pacFile.fileCount; ++i)
        {
            const sprd_file_t* f = &g_app_state.pacFile.files[i];
            if (PacFile::u16_to_u8(f->id, MAX_U16_SN) == id) return f;
        }
        return nullptr;
    };

    const sprd_file_t* fdl = find_entry("FDL");
    REQUIRE(fdl != nullptr);
    CHECK(PacFile::u16_to_u8(fdl->name, MAX_U16_SN) == "fdl1.bin");
    CHECK(fdl->type == 0x101);
    CHECK(fdl->addr[0] == 0x5000);

    const sprd_file_t* boot = find_entry("BOOT");
    REQUIRE(boot != nullptr);
    CHECK(PacFile::u16_to_u8(boot->name, MAX_U16_SN) == "boot.img");
    CHECK(boot->size == 32);

    const sprd_file_t* logo = find_entry("Logo");
    REQUIRE(logo != nullptr);
    CHECK(PacFile::u16_to_u8(logo->name, MAX_U16_SN) == "logo.bmp");
    CHECK(logo->size == 8);

    delete[] fake.pacptable;
    fake.pacptable = nullptr;
    io = nullptr;
    fs::remove_all(dir, ec);
}

TEST_CASE("pac_plan: operation mode follows RD BMFileType.ini")
{
    using pac_plan::PacOpMode;
    using pac_plan::pac_op_mode_of;

    CHECK(pac_op_mode_of("CODE") == PacOpMode::Address);
    CHECK(pac_op_mode_of("NV") == PacOpMode::Address);
    CHECK(pac_op_mode_of("NV_NAND") == PacOpMode::Address);
    CHECK(pac_op_mode_of("BOOT_LOADER") == PacOpMode::Address);
    CHECK(pac_op_mode_of("EraseFlash") == PacOpMode::Address);
    CHECK(pac_op_mode_of("MiscDataCode") == PacOpMode::Address);

    CHECK(pac_op_mode_of("CODE2") == PacOpMode::ById);
    CHECK(pac_op_mode_of("NV_COMM") == PacOpMode::ById);
    CHECK(pac_op_mode_of("NV_COMM_SLOT") == PacOpMode::ById);
    CHECK(pac_op_mode_of("UBOOT_LOADER2") == PacOpMode::ById);
    CHECK(pac_op_mode_of("YAFFS_IMG2") == PacOpMode::ById);
    CHECK(pac_op_mode_of("EraseFlash2") == PacOpMode::ById);
    CHECK(pac_op_mode_of("MiscDataCode2") == PacOpMode::ById);

    CHECK(pac_op_mode_of("FDL") == PacOpMode::BootStage);
    CHECK(pac_op_mode_of("NAND_FDL") == PacOpMode::BootStage);
    CHECK(pac_op_mode_of("PhaseCheck") == PacOpMode::Unknown);
    CHECK(pac_op_mode_of("") == PacOpMode::Unknown);
}
