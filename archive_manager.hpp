#pragma once
#include <string>
#include <vector>

class ArchiveManager {
public:
    bool createArchive(const std::string& outputPath,       // Создаёт архив заданного формата из списка
                       const std::vector<std::string>& inputPaths,
                       const std::string& format,
                       int compressionLevel = 9);

    bool extractArchive(const std::string& archivePath,     // Распаковывает архив в указанный путь.
                        const std::string& outputDir);
};