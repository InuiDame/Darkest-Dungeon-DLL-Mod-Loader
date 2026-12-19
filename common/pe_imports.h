#pragma once
// 读 PE 文件的导入表，列出它要的 DLL 名字。只读文件内容，不把 DLL 载入进程。加载器用它给「找不到依赖」的错误补充说明。

#include "pe_exports.h"

#include <string>
#include <vector>

namespace dd::common {

// file/size 是 DLL 文件的原始内容。只认 x64 映像；结构不完整时返回已经读到的名字。不含延迟加载的导入（它们不影响 LoadLibrary）
inline std::vector<std::string> PeImportNames(const std::uint8_t* file, std::size_t size)
{
    using namespace pe_detail;
    std::vector<std::string> names;

    const auto* dos = At<IMAGE_DOS_HEADER>(file, size, 0);
    if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew < 0) {
        return names;
    }
    const auto ntOffset = static_cast<std::size_t>(dos->e_lfanew);
    const auto* nt = At<IMAGE_NT_HEADERS64>(file, size, ntOffset);
    if (!nt || nt->Signature != IMAGE_NT_SIGNATURE || nt->FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt->OptionalHeader.NumberOfRvaAndSizes <= IMAGE_DIRECTORY_ENTRY_IMPORT) {
        return names;
    }
    const DWORD importRva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    const WORD sectionCount = nt->FileHeader.NumberOfSections;
    const std::size_t sectionOffset =
        ntOffset + offsetof(IMAGE_NT_HEADERS64, OptionalHeader) + nt->FileHeader.SizeOfOptionalHeader;
    const auto* sections = At<IMAGE_SECTION_HEADER>(file, size, sectionOffset, sectionCount);
    std::size_t offset = 0;
    if (importRva == 0 || !sections || !RvaToOffset(file, size, sections, sectionCount, importRva, offset)) {
        return names;
    }

    // 描述符以 Name 为 0 的一项结尾
    for (; names.size() < 1024; offset += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        const auto* import = At<IMAGE_IMPORT_DESCRIPTOR>(file, size, offset);
        std::size_t nameOffset = 0;
        if (!import || import->Name == 0 || !RvaToOffset(file, size, sections, sectionCount, import->Name, nameOffset)) {
            break;
        }
        const char* name = reinterpret_cast<const char*>(file + nameOffset);
        const std::size_t limit = size - nameOffset < MAX_PATH ? size - nameOffset : MAX_PATH;
        const std::size_t length = strnlen(name, limit);
        if (length == 0 || length == limit) {
            break;
        }
        names.emplace_back(name, length);
    }
    return names;
}

}  // namespace dd::common
