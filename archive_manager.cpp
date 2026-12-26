#include "archive_manager.hpp"
#include "zlib_codec.hpp"

#include <archive.h>
#include <archive_entry.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32

std::wstring utf8ToWide(const std::string& s) {         // Конвертирует UTF-8 строку в UTF-16
    if (s.empty()) return {};
    int wlen = MultiByteToWideChar(CP_UTF8, 0, s.c_str(),
                                   static_cast<int>(s.size()), nullptr, 0);
    if (wlen <= 0) return {};
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(),
                        static_cast<int>(s.size()), &ws[0], wlen);
    return ws;
}

std::string wideToUtf8(const wchar_t* w) {          // Обратная конвертация: UTF-16 в UTF-8
    if (!w || !*w) return {};
    int ulen = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (ulen <= 1) return {};
    std::string out(static_cast<size_t>(ulen - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &out[0], ulen - 1, nullptr, nullptr);
    return out;
}

#endif

void collectFiles(const fs::path& root,         // Обходит папку и собирает пары «полный путь/путь относительно корня»
                  const fs::path& current,
                  std::vector<std::pair<fs::path, fs::path>>& out) {
    for (const auto& entry : fs::directory_iterator(current)) {
        if (entry.is_directory()) {
            collectFiles(root, entry.path(), out);
        } else if (entry.is_regular_file()) {
            out.emplace_back(entry.path(), fs::relative(entry.path(), root));
        }
    }
}

std::vector<uint8_t> readAll(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
}

void setEntryPathUtf8(struct archive_entry* e, const std::string& nameUtf8) {           // Записывает имя файла в archive_entry: на Windows через archive_entry_copy_pathname_w, иначе через UTF-8-API
#ifdef _WIN32
    std::wstring wname = utf8ToWide(nameUtf8);
    if (!wname.empty()) {
        archive_entry_copy_pathname_w(e, wname.c_str());
        return;
    }
    archive_entry_update_pathname_utf8(e, nameUtf8.c_str());
#else
    archive_entry_update_pathname_utf8(e, nameUtf8.c_str());
#endif
}

void writeArchiveEntry(struct archive* a,           // Добавляет один файл в открытый архив
                       const std::string& internalNameUtf8,
                       const std::vector<uint8_t>& data) {
    struct archive_entry* e = archive_entry_new();
    setEntryPathUtf8(e, internalNameUtf8);
    archive_entry_set_size(e, static_cast<la_int64_t>(data.size()));
    archive_entry_set_filetype(e, AE_IFREG);
    archive_entry_set_perm(e, 0644);
    archive_write_header(a, e);
    if (!data.empty())
        archive_write_data(a, data.data(), data.size());
    archive_entry_free(e);
}

std::string entryNameUtf8(struct archive_entry* e) {        // Извлекает имя записи при чтении архива с цепочкой: UTF-8 - wide - MBS
    const char* u8 = archive_entry_pathname_utf8(e);
    if (u8 && *u8) return u8;

#ifdef _WIN32
    const wchar_t* w = archive_entry_pathname_w(e);
    if (w && *w) {
        std::string res = wideToUtf8(w);
        if (!res.empty()) return res;
    }
#endif

    const char* mbs = archive_entry_pathname(e);
    return mbs ? mbs : std::string();
}

bool openArchiveWrite(struct archive* a, const fs::path& p) {       // Открывает выходной архив
#ifdef _WIN32
    return archive_write_open_filename_w(a, p.wstring().c_str()) == ARCHIVE_OK;
#else
    return archive_write_open_filename(a, p.string().c_str()) == ARCHIVE_OK;
#endif
}

bool openArchiveRead(struct archive* a, const fs::path& p, size_t blockSize) {      // Открывает входной архив для чтения
#ifdef _WIN32
    return archive_read_open_filename_w(a, p.wstring().c_str(), blockSize) == ARCHIVE_OK;
#else
    return archive_read_open_filename(a, p.string().c_str(), blockSize) == ARCHIVE_OK;
#endif
}

}

bool ArchiveManager::createArchive(const std::string& outputPath,
                                   const std::vector<std::string>& inputPaths,
                                   const std::string& format,
                                   int compressionLevel) {
    fs::path outPath = fs::u8path(outputPath);

    if (fs::is_directory(outPath)) {
        std::cerr << "Ошибка: путь для архива указывает на папку: "
                  << outputPath << "\nУкажите имя файла.\n";
        return false;
    }
    if (outPath.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(outPath.parent_path(), ec);
        if (ec) {
            std::cerr << "Не удалось создать папку: "
                      << outPath.parent_path().u8string()
                      << " (" << ec.message() << ")\n";
            return false;
        }
    }

    std::vector<std::pair<fs::path, fs::path>> files;
    for (const auto& inp : inputPaths) {
        fs::path p = fs::u8path(inp);
        if (!fs::exists(p)) {
            std::cerr << "Skip (not found): " << inp << "\n";
            continue;
        }
        if (fs::is_directory(p))
            collectFiles(p, p, files);
        else
            files.emplace_back(p, p.filename());
    }
    if (files.empty()) {
        std::cerr << "No files to archive.\n";
        return false;
    }

    struct archive* a = archive_write_new();
    if (format == "zip") {
        archive_write_set_format_zip(a);
        archive_write_set_format_option(a, "zip", "compression-level",
                                        std::to_string(compressionLevel).c_str());
    } else if (format == "7zip") {
        archive_write_set_format_7zip(a);
    } else if (format == "tar") {
        archive_write_set_format_pax_restricted(a);
        archive_write_add_filter_gzip(a);
        archive_write_set_filter_option(a, "gzip", "compression-level",
                                        std::to_string(compressionLevel).c_str());
    } else {
        std::cerr << "Unsupported format: " << format << "\n";
        archive_write_free(a);
        return false;
    }

    int hdrRc = archive_write_set_options(a, "hdrcharset=UTF-8");
    if (hdrRc != ARCHIVE_OK && hdrRc != ARCHIVE_WARN) {
        std::cerr << "Warning: hdrcharset=UTF-8 not applied: "
                  << archive_error_string(a) << "\n";
    }

    if (!openArchiveWrite(a, outPath)) {
        std::cerr << "Open failed (" << outPath.u8string() << "): "
                  << archive_error_string(a) << "\n";
        archive_write_free(a);
        return false;
    }

    size_t totalOriginal = 0;
    for (const auto& [full, rel] : files) {
        auto data = readAll(full);
        totalOriginal += data.size();
        uint32_t crc = ZLibCodec::crc32(data);
        std::cout << "  + " << rel.generic_u8string()
                  << "  (" << data.size() << " байт, CRC32="
                  << std::hex << std::setw(8) << std::setfill('0') << crc
                  << std::dec << ")\n";
        writeArchiveEntry(a, rel.generic_u8string(), data);
    }

    archive_write_close(a);
    archive_write_free(a);

    auto archiveBytes = readAll(outPath);
    uint32_t archiveCrc = ZLibCodec::crc32(archiveBytes);

    std::cout << "Архив: " << outPath.u8string() << "\n"
              << "  Файлов: " << files.size() << "\n"
              << "  Исходный размер: " << totalOriginal << " байт\n"
              << "  Размер архива:   " << archiveBytes.size() << " байт\n";
    if (totalOriginal > 0) {
        double ratio = 100.0 * archiveBytes.size() / totalOriginal;
        std::cout << "  Отношение: " << std::fixed << std::setprecision(1)
                  << ratio << "%\n";
    }
    std::cout << "  CRC32 архива (ZLib): " << std::hex << std::setw(8)
              << std::setfill('0') << archiveCrc << std::dec << "\n";

    return true;
}

bool ArchiveManager::extractArchive(const std::string& archivePath,
                                    const std::string& outputDir) {
    struct archive* a = archive_read_new();
    archive_read_support_format_all(a);
    archive_read_support_filter_all(a);

    fs::path inPath = fs::u8path(archivePath);
    if (!openArchiveRead(a, inPath, 10240)) {
        std::cerr << "Open failed (" << inPath.u8string() << "): "
                  << archive_error_string(a) << "\n";
        archive_read_free(a);
        return false;
    }

    fs::path outRoot = fs::u8path(outputDir);
    fs::create_directories(outRoot);

    struct archive_entry* entry;
    size_t fileCount = 0;
    size_t totalSize = 0;

    while (archive_read_next_header(a, &entry) == ARCHIVE_OK) {
        std::string name = entryNameUtf8(entry);

        std::vector<uint8_t> data;
        const void* buff;
        size_t size;
        la_int64_t offset;
        while (archive_read_data_block(a, &buff, &size, &offset) == ARCHIVE_OK) {
            const uint8_t* p = static_cast<const uint8_t*>(buff);
            data.insert(data.end(), p, p + size);
        }

        fs::path outPath = outRoot / fs::u8path(name);
        if (archive_entry_filetype(entry) == AE_IFDIR) {
            fs::create_directories(outPath);
            continue;
        }

        fs::create_directories(outPath.parent_path());
        std::ofstream out(outPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()), data.size());
        out.close();

        ++fileCount;
        totalSize += data.size();

        uint32_t crc = ZLibCodec::crc32(data);
        std::cout << "  - " << name << "  (" << data.size()
                  << " байт, CRC32=" << std::hex << std::setw(8)
                  << std::setfill('0') << crc << std::dec << ")\n";
    }

    archive_read_close(a);
    archive_read_free(a);

    std::cout << "Распаковано файлов: " << fileCount
              << ", общий размер: " << totalSize << " байт\n";
    return true;
}