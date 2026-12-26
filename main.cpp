#include "archive_manager.hpp"
#include <iostream>
#include <vector>
#include <string>
#include <cctype>
#include <filesystem>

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

bool isValidUtf8(const std::string& s) {            // является ли строка корректным UTF-8?
    const unsigned char* p = reinterpret_cast<const unsigned char*>(s.data());
    size_t len = s.size();
    size_t i = 0;
    while (i < len) {
        unsigned char c = p[i];
        if (c < 0x80) { ++i; continue; }
        int n;
        if ((c & 0xE0) == 0xC0) n = 1;
        else if ((c & 0xF0) == 0xE0) n = 2;
        else if ((c & 0xF8) == 0xF0) n = 3;
        else return false;
        if (i + n >= len) return false;
        for (int j = 1; j <= n; ++j)
            if ((p[i + j] & 0xC0) != 0x80) return false;
        i += n + 1;
    }
    return true;
}

std::string ansiToUtf8(const std::string& s) {          // Конвертирует ANSI-строку в UTF-8
#ifdef _WIN32
    if (s.empty()) return s;
    int wlen = MultiByteToWideChar(CP_ACP, 0, s.c_str(),    // через MultiByteToWideChar
                                   static_cast<int>(s.size()), nullptr, 0);
    if (wlen <= 0) return s;
    std::wstring ws(wlen, L'\0');
    MultiByteToWideChar(CP_ACP, 0, s.c_str(),
                        static_cast<int>(s.size()), &ws[0], wlen);
    int ulen = WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), wlen,    // и WideCharToMultiByte
                                   nullptr, 0, nullptr, nullptr);
    if (ulen <= 0) return s;
    std::string out(ulen, '\0');
    WideCharToMultiByte(CP_UTF8, 0, ws.c_str(), wlen,
                        &out[0], ulen, nullptr, nullptr);
    return out;
#else
    return s;
#endif
}

std::string toUtf8(const std::string& s) {      // Нормализует строку: если уже UTF-8 - оставляет, иначе конвертирует из ANSI
    if (isValidUtf8(s)) return s;
    return ansiToUtf8(s);
}

std::string ask(const std::string& prompt) {    // Выводит приглашение
    std::cout << prompt << std::flush;
    std::string s;
    if (!std::getline(std::cin, s)) return "";
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return toUtf8(s.substr(a, b - a + 1));
}

std::string toLower(std::string s) {        // Приводит строку к нижнему регистру
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string stripQuotes(std::string s) {    // Снимает внешние кавычки с введённого пути
    if (s.size() >= 2 &&
        ((s.front() == '"' && s.back() == '"') ||
         (s.front() == '\'' && s.back() == '\''))) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

void printMainMenu() {      // Печатает главное меню
    std::cout << "\n Архиватор файлов \n"
              << "1. Архивировать файлы или папку\n"
              << "2. Распаковать архив\n"
              << "0. Выход\n";
}

void doCompress() {     // Диалог для архивации
    std::cout << "\n Архивирование \n";
    std::cout << "Введите пути к файлам и/или папкам по одному в строке.\n"
              << "Пустая строка завершает ввод.\n";

    std::vector<std::string> inputs;
    while (true) {
        std::string p = stripQuotes(ask("Путь: "));
        if (std::cin.eof() || p.empty()) break;
        inputs.push_back(p);
    }
    if (inputs.empty()) {
        std::cout << "Пути не указаны — отмена.\n";
        return;
    }

    std::cout << "\nФормат архива:\n"
              << "  1. zip\n"
              << "  2. 7z\n"
              << "  3. tar.gz\n";

    std::string format, defaultExt;
    while (true) {
        std::string s = ask("Выбор: ");
        if (std::cin.eof()) return;
        if (s.empty() || s == "1") { format = "zip";  defaultExt = ".zip";    break; }
        if (s == "2")              { format = "7zip"; defaultExt = ".7z";     break; }
        if (s == "3")              { format = "tar";  defaultExt = ".tar.gz"; break; }
        std::cout << "Неверный выбор, попробуйте ещё раз.\n";
    }

    std::string out = stripQuotes(ask("Путь для архива или папка (Enter — out" + defaultExt + "): "));
    if (out.empty()) out = "out" + defaultExt;

    fs::path outPath = fs::u8path(out);
    if (fs::is_directory(outPath)) {
        outPath /= ("out" + defaultExt);
        std::cout << "Указана папка — архив будет сохранён как: "
                  << outPath.u8string() << "\n";
    } else if (!outPath.has_extension()) {
        outPath += defaultExt;
    }

    int level = 9;
    std::string lvlStr = ask("Уровень сжатия 0-9: ");
    if (!lvlStr.empty()) {
        try {
            level = std::stoi(lvlStr);
            if (level < 0) level = 0;
            if (level > 9) level = 9;
        } catch (...) {
            level = 9;
        }
    }

    ArchiveManager mgr;
    if (mgr.createArchive(outPath.u8string(), inputs, format, level))
        std::cout << "Готово.\n";
    else
        std::cout << "Не удалось создать архив.\n";
}

void doExtract() {      // Диалог для распаковки
    std::cout << "\n Распаковка \n";
    std::string arc = stripQuotes(ask("Путь к архиву: "));
    if (std::cin.eof() || arc.empty()) {
        std::cout << "Отмена.\n";
        return;
    }

    std::string dir = stripQuotes(ask("Куда распаковать (Enter — текущая папка '.'): "));
    if (dir.empty()) dir = ".";

    ArchiveManager mgr;
    if (mgr.extractArchive(arc, dir))
        std::cout << "Распаковка завершена.\n";
    else
        std::cout << "Ошибка распаковки.\n";
}

void printUsage(const char* prog) {     // Печатает справку по CLI-режиму
    std::cout
        << "Archiver\n"
        << "Usage:\n"
        << "  " << prog << " compress <output> <format> <path1> [path2 ...]\n"
        << "      format: zip | 7zip | tar\n"
        << "  " << prog << " extract  <archive> [output_dir]\n"
        << "  " << prog << "           (без аргументов — интерактивный режим)\n";
}

int runCli(int argc, char* argv[]) {    // Разбор аргументов командной строки: compress, extract, а также возвращает код выхода.
    ArchiveManager mgr;
    std::string mode = toUtf8(argv[1]);

    if (mode == "compress") {
        if (argc < 5) { printUsage(argv[0]); return 1; }
        std::string output = toUtf8(argv[2]);
        std::string format = toUtf8(argv[3]);
        std::vector<std::string> inputs;
        for (int i = 4; i < argc; ++i) inputs.push_back(toUtf8(argv[i]));
        return mgr.createArchive(output, inputs, format) ? 0 : 1;
    }
    if (mode == "extract") {
        if (argc < 3) { printUsage(argv[0]); return 1; }
        std::string archive = toUtf8(argv[2]);
        std::string outDir = (argc > 3) ? toUtf8(argv[3]) : ".";
        return mgr.extractArchive(archive, outDir) ? 0 : 1;
    }

    std::cerr << "Unknown mode: " << mode << "\n";
    printUsage(argv[0]);
    return 1;
}

int runInteractive() {      // Цикл главного меню
    while (true) {
        printMainMenu();
        std::string choice = ask("> ");
        if (std::cin.eof()) {
            std::cout << "\nЗавершение работы.\n";
            return 0;
        }
        if (choice.empty()) continue;

        std::string c = toLower(choice);
        if (c == "0" || c == "q" || c == "exit" || c == "выход") {
            std::cout << "До свидания.\n";
            return 0;
        }
        if (c == "1" || c == "c" || c == "compress" || c == "а") {
            doCompress();
        } else if (c == "2" || c == "e" || c == "extract" || c == "р") {
            doExtract();
        } else {
            std::cout << "Неизвестный пункт: " << choice << "\n";
        }
    }
}

}

int main(int argc, char* argv[]) {      // Точка входа
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);        // на Windows включает UTF-8 в консоли
    SetConsoleCP(CP_UTF8);
#endif
    if (argc > 1) return runCli(argc, argv);        // выбирает CLI или интерактивный режим
    return runInteractive();
}