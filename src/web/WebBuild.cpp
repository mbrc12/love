#include "WebBuild.h"

#include <zlib.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <ctime>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

extern "C" {
extern unsigned char love_web_runtime_js[], love_web_runtime_wasm[];
extern unsigned int love_web_runtime_js_len, love_web_runtime_wasm_len;
extern unsigned char love_web_game_js[], love_web_template[], love_web_css[];
extern unsigned int love_web_game_js_len, love_web_template_len, love_web_css_len;
}

namespace {
namespace fs = std::filesystem;

bool webCliSupportsColor(FILE *stream)
{
    if (std::getenv("NO_COLOR") != nullptr)
        return false;
    if (std::getenv("CLICOLOR_FORCE") != nullptr || std::getenv("FORCE_COLOR") != nullptr)
        return true;
#if defined(_WIN32)
    return _isatty(_fileno(stream)) != 0;
#else
    return isatty(fileno(stream)) != 0;
#endif
}

struct WebCliPalette
{
    const char *reset;
    const char *bold;
    const char *teal;
    const char *sage;
    const char *sand;
    const char *grey;
};

WebCliPalette webCliPalette(FILE *stream)
{
    const bool color = webCliSupportsColor(stream);
    return {
        color ? "\033[0m" : "",
        color ? "\033[1m" : "",
        color ? "\033[38;5;109m" : "",
        color ? "\033[38;5;108m" : "",
        color ? "\033[38;5;180m" : "",
        color ? "\033[38;5;245m" : "",
    };
}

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
void makeArchive(const fs::path &source, const fs::path &output, const fs::path &archivePath)
{
    std::vector<std::pair<std::string, fs::path>> files;

    if (fs::is_directory(source))
    {
        std::error_code error;
        fs::path canonicalOutput = fs::weakly_canonical(output, error);
        std::string outputPath = canonicalOutput.generic_string();

        for (auto it = fs::recursive_directory_iterator(source); it != fs::recursive_directory_iterator(); ++it)
        {
            const auto &path = it->path();
            auto name = path.filename().string();
            if (!name.empty() && name[0] == '.')
            {
                if (it->is_directory()) it.disable_recursion_pending();
                continue;
            }

            std::error_code pathError;
            fs::path canonicalPath = fs::weakly_canonical(path, pathError);
            std::string pathString = canonicalPath.generic_string();
            if (!outputPath.empty() && (pathString == outputPath || pathString.rfind(outputPath + "/", 0) == 0))
            {
                if (it->is_directory()) it.disable_recursion_pending();
                continue;
            }

            if (!it->is_regular_file()) continue;
            auto relative = fs::relative(path, source).generic_string();
            if (relative.size() > 65535) throw std::runtime_error("ZIP path is too long: " + relative);
            files.emplace_back(relative, path);
        }
    }
    else if (fs::is_regular_file(source))
    {
        // A standalone .lua file becomes the archive's main.lua.
        files.emplace_back("main.lua", source);
    }
    else
    {
        throw std::runtime_error("game must be a directory, .lua file or .love file");
    }

    std::ofstream out(archivePath, std::ios::binary);
    if (!out) throw std::runtime_error("cannot create " + archivePath.string());
    std::vector<Entry> entries;

    for (const auto &[relative, path] : files)
    {
        auto size = checked32(fs::file_size(path));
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

#if defined(_WIN32)
using socket_t = SOCKET;
using socklen_type = int;
const socket_t INVALID_SOCKET_VALUE = INVALID_SOCKET;
#else
using socket_t = int;
using socklen_type = socklen_t;
const socket_t INVALID_SOCKET_VALUE = -1;
#endif

void closeSocket(socket_t socket)
{
#if defined(_WIN32)
	closesocket(socket);
#else
	close(socket);
#endif
}

bool sendAll(socket_t socket, const char *data, size_t length)
{
	size_t sent = 0;
	while (sent < length)
	{
#if defined(_WIN32)
		int chunk = send(socket, data + sent, (int) std::min<size_t>(length - sent, 1 << 20), 0);
#else
		ssize_t chunk = send(socket, data + sent, std::min<size_t>(length - sent, 1 << 20), 0);
#endif
		if (chunk <= 0)
			return false;
		sent += (size_t) chunk;
	}
	return true;
}

std::string httpDate()
{
	std::time_t now = std::time(nullptr);
	std::tm value{};
#if defined(_WIN32)
	gmtime_s(&value, &now);
#else
	gmtime_r(&now, &value);
#endif
	char buffer[64];
	std::strftime(buffer, sizeof(buffer), "%a, %d %b %Y %H:%M:%S GMT", &value);
	return buffer;
}

std::string contentType(const fs::path &path)
{
	std::string ext = path.extension().string();
	for (char &c : ext)
		c = (char) std::tolower((unsigned char) c);

	if (ext == ".html") return "text/html; charset=utf-8";
	if (ext == ".js" || ext == ".mjs") return "text/javascript; charset=utf-8";
	if (ext == ".css") return "text/css; charset=utf-8";
	if (ext == ".json") return "application/json";
	if (ext == ".wasm") return "application/wasm";
	if (ext == ".data") return "application/octet-stream";
	if (ext == ".png") return "image/png";
	if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
	if (ext == ".svg") return "image/svg+xml";
	if (ext == ".ico") return "image/x-icon";
	return "application/octet-stream";
}

std::string decodePath(const std::string &raw)
{
	std::string path = raw;
	size_t end = path.find_first_of("?#");
	if (end != std::string::npos)
		path.resize(end);

	std::string decoded;
	decoded.reserve(path.size());
	for (size_t i = 0; i < path.size(); i++)
	{
		if (path[i] == '%' && i + 2 < path.size())
		{
			auto hex = [](char c) -> int {
				if (c >= '0' && c <= '9') return c - '0';
				if (c >= 'a' && c <= 'f') return c - 'a' + 10;
				if (c >= 'A' && c <= 'F') return c - 'A' + 10;
				return -1;
			};
			int hi = hex(path[i + 1]);
			int lo = hex(path[i + 2]);
			if (hi < 0 || lo < 0)
				return {};
			decoded.push_back((char) ((hi << 4) | lo));
			i += 2;
		}
		else
		{
			decoded.push_back(path[i]);
		}
	}
	return decoded;
}

void sendError(socket_t client, int code, const char *message)
{
	std::string body = message;
	std::string header = "HTTP/1.0 " + std::to_string(code) + " " + message + "\r\n"
		+ "Server: love-web\r\n"
		+ "Date: " + httpDate() + "\r\n"
		+ "Content-Type: text/plain; charset=utf-8\r\n"
		+ "Content-Length: " + std::to_string(body.size()) + "\r\n"
		+ "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
	sendAll(client, header.data(), header.size());
	sendAll(client, body.data(), body.size());
}

void serveRequest(socket_t client, const fs::path &root)
{
	char request[16384];
	int length = (int) recv(client, request, sizeof(request) - 1, 0);
	if (length <= 0)
		return;
	request[length] = '\0';

	std::string line(request);
	size_t lineEnd = line.find("\r\n");
	if (lineEnd == std::string::npos)
	{
		sendError(client, 400, "Bad Request");
		return;
	}
	line.resize(lineEnd);
	size_t methodEnd = line.find(' ');
	size_t pathEnd = line.find(' ', methodEnd + 1);
	if (methodEnd == std::string::npos || pathEnd == std::string::npos || line.substr(0, methodEnd) != "GET")
	{
		sendError(client, 405, "Method Not Allowed");
		return;
	}

	std::string path = decodePath(line.substr(methodEnd + 1, pathEnd - methodEnd - 1));
	if (path.empty() || path[0] != '/')
	{
		sendError(client, 400, "Bad Request");
		return;
	}
	if (path == "/")
		path = "/index.html";

	fs::path candidate = root / path.substr(1);
	std::error_code error;
	if (!fs::is_regular_file(candidate, error))
	{
		sendError(client, 404, "Not Found");
		return;
	}

	fs::path canonical = fs::weakly_canonical(candidate, error);
	fs::path canonicalRoot = fs::weakly_canonical(root, error);
	std::string canonicalString = canonical.generic_string();
	std::string rootString = canonicalRoot.generic_string();
	if (error || (canonicalString != rootString && canonicalString.rfind(rootString + "/", 0) != 0))
	{
		sendError(client, 404, "Not Found");
		return;
	}

	std::ifstream input(canonical, std::ios::binary);
	if (!input)
	{
		sendError(client, 404, "Not Found");
		return;
	}
	input.seekg(0, std::ios::end);
	std::streamoff size = input.tellg();
	input.seekg(0, std::ios::beg);
	if (size < 0)
	{
		sendError(client, 500, "Internal Server Error");
		return;
	}

	std::string header = std::string("HTTP/1.0 200 OK\r\n")
		+ "Server: love-web\r\n"
		+ "Date: " + httpDate() + "\r\n"
		+ "Content-Type: " + contentType(canonical) + "\r\n"
		+ "Content-Length: " + std::to_string(size) + "\r\n"
		+ "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
	if (!sendAll(client, header.data(), header.size()))
		return;

	std::vector<char> buffer(64 * 1024);
	while (input.read(buffer.data(), (std::streamsize) buffer.size()) || input.gcount() > 0)
	{
		if (!sendAll(client, buffer.data(), (size_t) input.gcount()))
			return;
	}
}

void setReceiveTimeout(socket_t client)
{
#if defined(_WIN32)
	DWORD timeoutMs = 5000;
	setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, (const char *) &timeoutMs, sizeof(timeoutMs));
#else
	timeval timeout{5, 0};
	setsockopt(client, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
#endif
}

int runServer(const fs::path &root)
{
#if defined(_WIN32)
	WSADATA data;
	if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
		throw std::runtime_error("cannot initialize Winsock");
#endif
#ifndef _WIN32
	std::signal(SIGPIPE, SIG_IGN);
#endif

	socket_t listener = socket(AF_INET, SOCK_STREAM, 0);
	if (listener == INVALID_SOCKET_VALUE)
		throw std::runtime_error("cannot create HTTP socket");

	int yes = 1;
	setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, (const char *) &yes, sizeof(yes));

	sockaddr_in address{};
	address.sin_family = AF_INET;
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	address.sin_port = 0;
	if (bind(listener, (sockaddr *) &address, sizeof(address)) != 0)
	{
		closeSocket(listener);
		throw std::runtime_error("cannot bind HTTP socket");
	}
	if (listen(listener, 16) != 0)
	{
		closeSocket(listener);
		throw std::runtime_error("cannot listen on HTTP socket");
	}

	socklen_type addressLength = sizeof(address);
	if (getsockname(listener, (sockaddr *) &address, &addressLength) != 0)
	{
		closeSocket(listener);
		throw std::runtime_error("cannot read HTTP port");
	}

	std::cout << "Serving: " << root.string() << '\n';
	std::cout << "Open: http://127.0.0.1:" << ntohs(address.sin_port) << "/\n";
	std::cout << "Press Ctrl-C to stop.\n" << std::flush;

	// Browsers open speculative connections and may leave them idle. Use a bounded
	// worker pool with a receive timeout so those connections cannot leak threads or
	// block real requests.
	constexpr size_t WORKER_COUNT = 8;
	std::mutex queueMutex;
	std::condition_variable queueCv;
	std::deque<socket_t> pending;
	std::vector<std::thread> workers;
	workers.reserve(WORKER_COUNT);

	for (size_t i = 0; i < WORKER_COUNT; i++)
	{
		workers.emplace_back([&]() {
			for (;;)
			{
				socket_t client = INVALID_SOCKET_VALUE;
				{
					std::unique_lock<std::mutex> lock(queueMutex);
					queueCv.wait(lock, [&]() { return !pending.empty(); });
					client = pending.front();
					pending.pop_front();
				}

				try
				{
					serveRequest(client, root);
				}
				catch (...)
				{
				}
				closeSocket(client);
			}
		});
	}

	for (;;)
	{
		sockaddr_in peer{};
		socklen_type peerLength = sizeof(peer);
		socket_t client = accept(listener, (sockaddr *) &peer, &peerLength);
		if (client == INVALID_SOCKET_VALUE)
		{
			std::this_thread::sleep_for(std::chrono::milliseconds(50));
			continue;
		}

		setReceiveTimeout(client);
		{
			std::lock_guard<std::mutex> lock(queueMutex);
			pending.push_back(client);
		}
		queueCv.notify_one();
	}
}

}

int buildWebGame(int argc, char **argv)
{
    try
    {
        if (argc < 3 || argc > 4)
        {
            std::cerr << "usage: love --web-build <game directory, .lua file or .love> [output directory]\n";
            return 1;
        }
        fs::path game = fs::canonical(argv[2]);
        if (!fs::is_directory(game) && !fs::is_regular_file(game))
            throw std::runtime_error("game must be a directory or .love file");
        fs::path output = argc == 4 ? fs::absolute(argv[3])
            : (fs::is_directory(game) ? game / "build/web" : game.parent_path() / (game.stem().string() + "-web"));

        if (fs::is_regular_file(game))
        {
            std::string extension = game.extension().string();
            for (char &c : extension)
                c = (char) std::tolower((unsigned char) c);
            if (extension == ".lua")
            {
                std::error_code error;
                fs::path outputCanonical = fs::weakly_canonical(output, error);
                bool hasSiblings = false;
                for (const auto &entry : fs::directory_iterator(game.parent_path(), fs::directory_options::skip_permission_denied, error))
                {
                    const fs::path &path = entry.path();
                    std::string name = path.filename().string();
                    if (name.empty() || name[0] == '.' || path == game)
                        continue;
                    std::error_code entryError;
                    if (path.filename() == output.filename() &&
                        fs::weakly_canonical(path, entryError) == outputCanonical)
                        continue;
                    hasSiblings = true;
                    break;
                }
                if (hasSiblings)
                {
                    const WebCliPalette p = webCliPalette(stderr);
                    fprintf(stderr,
                        "%swarning:%s %s%s%s is packaged as a standalone Lua file; sibling files and assets in %s%s%s are not included. Pass %s%s%s to include them.\n",
                        p.sand, p.reset, p.bold, game.string().c_str(), p.reset,
                        p.sage, game.parent_path().string().c_str(), p.reset,
                        p.teal, "the game directory", p.reset);
                }
            }
        }

        fs::create_directories(output);
        output = fs::canonical(output);
        if (fs::is_directory(game) && output == game)
            throw std::runtime_error("output directory must differ from the game directory");
        fs::path archive = output / "game.data";
        if (fs::is_directory(game))
        {
            makeArchive(game, output, archive);
        }
        else
        {
            std::string extension = game.extension().string();
            for (char &c : extension)
                c = (char) std::tolower((unsigned char) c);
            if (extension == ".love")
                fs::copy_file(game, archive, fs::copy_options::overwrite_existing);
            else if (extension == ".lua")
                makeArchive(game, output, archive);
            else
                throw std::runtime_error("game file must be .lua or .love");
        }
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

int serveWebGame(int argc, char **argv)
{
	try
	{
		if (argc > 3)
		{
			std::cerr << "usage: love --web [game directory, .lua file or .love]\n";
			return 1;
		}

		fs::path game = argc >= 3 ? fs::absolute(argv[2]) : fs::current_path();
		if (!fs::is_directory(game) && !fs::is_regular_file(game))
			throw std::runtime_error("game must be a directory or .love file");

		auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
		fs::path output = fs::temp_directory_path() / ("love-web-" + std::to_string(stamp));
		std::string gameArg = game.string();
		std::string outputArg = output.string();
		char *buildArgv[5] = {argv[0], const_cast<char *>("--web-build"), gameArg.data(), outputArg.data(), nullptr};
		int result = buildWebGame(4, buildArgv);
		if (result != 0)
			return result;

		return runServer(output);
	}
	catch (const std::exception &e)
	{
		std::cerr << "Web server failed: " << e.what() << '\n';
		return 1;
	}
}
