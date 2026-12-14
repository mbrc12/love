#include "WebBuild.h"

#include <zlib.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

extern "C" {
extern unsigned char love_web_runtime_js[], love_web_runtime_wasm[];
extern unsigned int love_web_runtime_js_len, love_web_runtime_wasm_len;
extern unsigned char love_web_game_js[], love_web_template[], love_web_css[];
extern unsigned int love_web_game_js_len, love_web_template_len, love_web_css_len;
}

namespace {
namespace fs = std::filesystem;

void put16(std::ostream &out, uint16_t value)
{
    out.put(static_cast<char>(value));
    out.put(static_cast<char>(value >> 8));
}

void put32(std::ostream &out, uint32_t value)
{
    put16(out, static_cast<uint16_t>(value));
    put16(out, static_cast<uint16_t>(value >> 16));
}

uint32_t checked32(uintmax_t n)
{
    if (n > std::numeric_limits<uint32_t>::max())
        throw std::runtime_error("game exceeds the 4 GiB ZIP limit");
    return static_cast<uint32_t>(n);
}

struct Entry {
    std::string name;
    uint32_t crc, size, offset;
};

// Write a standard, uncompressed ZIP. LÖVE loads game.data as a .love archive.
void makeArchive(const fs::path &game, const fs::path &output, const fs::path &archivePath)
{
    std::ofstream out(archivePath, std::ios::binary);
    if (!out) throw std::runtime_error("cannot create " + archivePath.string());
    std::vector<Entry> entries;
    for (auto it = fs::recursive_directory_iterator(game); it != fs::recursive_directory_iterator(); ++it)
    {
        const auto &path = it->path();
        auto name = path.filename().string();
        if ((!name.empty() && name[0] == '.') || fs::weakly_canonical(path) == output)
        {
            if (it->is_directory()) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file()) continue;
        auto relative = fs::relative(path, game).generic_string();
        if (relative.size() > 65535) throw std::runtime_error("ZIP path is too long: " + relative);
        auto size = checked32(it->file_size());
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error("cannot read " + path.string());
        Entry entry{relative, static_cast<uint32_t>(crc32(0L, Z_NULL, 0)), size, checked32(out.tellp())};
        // Read once for the CRC and once for the archive data, without buffering large assets.
        char buffer[65536];
        while (input.read(buffer, sizeof(buffer)) || input.gcount())
            entry.crc = static_cast<uint32_t>(crc32(entry.crc, reinterpret_cast<const Bytef *>(buffer), static_cast<uInt>(input.gcount())));
        if (input.bad()) throw std::runtime_error("error reading " + path.string());
        input.clear();
        input.seekg(0);
        put32(out, 0x04034b50); put16(out, 20); put16(out, 0x800); put16(out, 0);
        put16(out, 0); put16(out, 0); put32(out, entry.crc); put32(out, size); put32(out, size);
        put16(out, static_cast<uint16_t>(relative.size())); put16(out, 0); out.write(relative.data(), relative.size());
        while (input.read(buffer, sizeof(buffer)) || input.gcount())
            out.write(buffer, input.gcount());
        if (input.bad() || !out) throw std::runtime_error("error writing " + path.string());
        entries.push_back(entry);
        if (entries.size() > 65535) throw std::runtime_error("game has more than 65535 files");
    }
    uint32_t central = checked32(out.tellp());
    for (const auto &entry : entries)
    {
        put32(out, 0x02014b50); put16(out, 20); put16(out, 20); put16(out, 0x800); put16(out, 0);
        put16(out, 0); put16(out, 0); put32(out, entry.crc); put32(out, entry.size); put32(out, entry.size);
        put16(out, static_cast<uint16_t>(entry.name.size())); put16(out, 0); put16(out, 0);
        put16(out, 0); put16(out, 0); put32(out, 0); put32(out, entry.offset);
        out.write(entry.name.data(), entry.name.size());
    }
    uint32_t centralSize = checked32(out.tellp()) - central;
    put32(out, 0x06054b50); put16(out, 0); put16(out, 0);
    put16(out, static_cast<uint16_t>(entries.size())); put16(out, static_cast<uint16_t>(entries.size()));
    put32(out, centralSize); put32(out, central); put16(out, 0);
    out.close();
    if (!out) throw std::runtime_error("error finishing game archive");
}

std::string text(const unsigned char *data, unsigned int length)
{
    return std::string(reinterpret_cast<const char *>(data), length);
}

void replace(std::string &value, const std::string &needle, const std::string &replacement)
{
    size_t pos = 0;
    while ((pos = value.find(needle, pos)) != std::string::npos)
    {
        value.replace(pos, needle.size(), replacement);
        pos += replacement.size();
    }
}

std::string htmlEscape(const std::string &s)
{
    std::string result;
    for (char c : s)
    {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '"': result += "&quot;"; break;
        default: result += c;
        }
    }
    return result;
}

void writeFile(const fs::path &path, const unsigned char *data, size_t size)
{
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char *>(data), size);
    if (!out) throw std::runtime_error("cannot write " + path.string());
}

void writeFile(const fs::path &path, const std::string &value)
{
    writeFile(path, reinterpret_cast<const unsigned char *>(value.data()), value.size());
}
}

int buildWebGame(int argc, char **argv)
{
    try
    {
        if (argc < 3 || argc > 4)
        {
            std::cerr << "usage: love --web-build <game directory or .love> [output directory]\n";
            return 1;
        }
        fs::path game = fs::canonical(argv[2]);
        if (!fs::is_directory(game) && !fs::is_regular_file(game))
            throw std::runtime_error("game must be a directory or .love file");
        fs::path output = argc == 4 ? fs::absolute(argv[3])
            : (fs::is_directory(game) ? game / "build/web" : game.parent_path() / (game.stem().string() + "-web"));
        fs::create_directories(output);
        output = fs::canonical(output);
        if (fs::is_directory(game) && output == game)
            throw std::runtime_error("output directory must differ from the game directory");
        fs::path archive = output / "game.data";
        if (fs::is_directory(game)) makeArchive(game, output, archive);
        else fs::copy_file(game, archive, fs::copy_options::overwrite_existing);
        auto size = fs::file_size(archive);
        std::string id = std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        std::string metadata = "{\"files\":[{\"filename\":\"/game.love\",\"start\":0,\"end\":" + std::to_string(size)
            + "}],\"remote_package_size\":" + std::to_string(size) + ",\"package_uuid\":\"" + id + "\"}";
        std::string loader = text(love_web_game_js, love_web_game_js_len);
        replace(loader, "{{{ FILES }}}", "[\"/game.love\"]");
        replace(loader, "{{{ PACKAGE }}}", metadata);
        std::string page = text(love_web_template, love_web_template_len);
        replace(page, "{{{ TITLE }}}", htmlEscape(game.stem().string()));
        fs::create_directories(output / "theme");
        writeFile(output / "index.html", page);
        writeFile(output / "game.js", loader);
        writeFile(output / "theme/love.css", love_web_css, love_web_css_len);
        writeFile(output / "love.js", love_web_runtime_js, love_web_runtime_js_len);
        writeFile(output / "love.wasm", love_web_runtime_wasm, love_web_runtime_wasm_len);
        std::cout << "Web build: " << output.string() << '\n';
        return 0;
    }
    catch (const std::exception &e)
    {
        std::cerr << "Web build failed: " << e.what() << '\n';
        return 1;
    }
}
