#pragma once
#include "project/discord_settings.hpp"
#include "scripting/luau_compat.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <thread>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#endif

// Discord local IPC only: no network connection, bot token or Discord SDK.
namespace DiscordPresence {
struct Activity {
    std::string appId = "1099618430065324082", details, state, largeImage, largeImageText,
                smallImage, smallImageText;
    double startTimestamp = 0, endTimestamp = 0;
};
class Connection {
#ifdef _WIN32
    HANDLE fd = INVALID_HANDLE_VALUE;
#else
    int fd = -1;
#endif
  public:
    ~Connection() {
        close();
    }
    bool valid() const {
#ifdef _WIN32
        return fd != INVALID_HANDLE_VALUE;
#else
        return fd >= 0;
#endif
    }
    void close() {
#ifdef _WIN32
        if (valid()) {
            CloseHandle(fd);
        }
        fd = INVALID_HANDLE_VALUE;
#else
        if (valid()) {
            ::close(fd);
        }
        fd = -1;
#endif
    }
    bool ready(int timeout = 0) {
#ifdef _WIN32
        DWORD available = 0;
        return valid() && PeekNamedPipe(fd, nullptr, 0, nullptr, &available, nullptr) &&
               available > 0;
#else
        pollfd p{fd, POLLIN, 0};
        return valid() && poll(&p, 1, timeout) > 0;
#endif
    }
    bool connect() {
        close();
#ifdef _WIN32
        for (int i = 0; i < 10; ++i) {
            const auto name = "\\\\.\\pipe\\discord-ipc-" + std::to_string(i);
            fd = CreateFileA(name.c_str(),
                             GENERIC_READ | GENERIC_WRITE,
                             0,
                             nullptr,
                             OPEN_EXISTING,
                             FILE_FLAG_OVERLAPPED,
                             nullptr);
            if (valid()) {
                return true;
            }
        }
#else
        std::vector<std::string> roots;
        for (const char* key : {"XDG_RUNTIME_DIR", "TMPDIR", "TMP", "TEMP"}) {
            if (const char* p = std::getenv(key)) {
                if (*p) {
                    roots.emplace_back(p);
                }
            }
        }
        roots.emplace_back("/run/user/" + std::to_string(getuid()));
        roots.emplace_back("/tmp");
        for (const auto& root : roots) {
            for (const char* folder : {"/", "/app/com.discordapp.Discord/"}) {
                for (int i = 0; i < 10; ++i) {
                    const auto path = root + folder + "discord-ipc-" + std::to_string(i);
                    sockaddr_un address{};
                    address.sun_family = AF_UNIX;
                    if (path.size() >= sizeof(address.sun_path)) {
                        continue;
                    }
                    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
                    fd = socket(AF_UNIX, SOCK_STREAM, 0);
                    if (!valid()) {
                        continue;
                    }
                    fcntl(fd, F_SETFL, O_NONBLOCK);
                    fcntl(fd, F_SETFD, FD_CLOEXEC);
                    const int status =
                        ::connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address));
                    if (status == 0) {
                        return true;
                    }
                    if (errno == EINPROGRESS) {
                        pollfd p{fd, POLLOUT, 0};
                        int error = 0;
                        socklen_t size = sizeof(error);
                        if (poll(&p, 1, 30) > 0 &&
                            getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && !error) {
                            return true;
                        }
                    }
                    close();
                }
            }
        }
#endif
        return false;
    }
    bool transfer(void* buffer, std::size_t size, bool writing) {
        auto* bytes = static_cast<char*>(buffer);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        while (size && valid()) {
            const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                                       deadline - std::chrono::steady_clock::now())
                                       .count();
            if (remaining <= 0) {
                return false;
            }
#ifdef _WIN32
            OVERLAPPED operation{};
            operation.hEvent = CreateEventA(nullptr, TRUE, FALSE, nullptr);
            if (!operation.hEvent) {
                return false;
            }
            DWORD count = 0;
            const BOOL immediate = writing ? WriteFile(fd, bytes, DWORD(size), &count, &operation)
                                           : ReadFile(fd, bytes, DWORD(size), &count, &operation);
            bool ok = immediate;
            if (!immediate && GetLastError() == ERROR_IO_PENDING) {
                ok = WaitForSingleObject(operation.hEvent, DWORD(remaining)) == WAIT_OBJECT_0;
                if (!ok) {
                    CancelIoEx(fd, &operation);
                }
                const bool completed = GetOverlappedResult(fd, &operation, &count, TRUE) != 0;
                ok = ok && completed;
            }
            CloseHandle(operation.hEvent);
            if (!ok || !count) {
                return false;
            }
#else
            pollfd p{fd, short(writing ? POLLOUT : POLLIN), 0};
            const int status = poll(&p, 1, int(remaining));
            if (status < 0 && errno == EINTR) {
                continue;
            }
            if (status <= 0) {
                return false;
            }
            const auto count =
                writing ? send(fd, bytes, size, MSG_NOSIGNAL) : recv(fd, bytes, size, 0);
            if (count < 0 && (errno == EINTR || errno == EAGAIN)) {
                continue;
            }
            if (count <= 0) {
                return false;
            }
#endif
            bytes += count;
            size -= count;
        }
        return size == 0;
    }
    bool sendFrame(unsigned opcode, const std::string& data) {
        if (data.size() > 65536) {
            return false;
        }
        unsigned char header[8]{};
        const unsigned length = unsigned(data.size());
        for (int i = 0; i < 4; ++i) {
            header[i] = (opcode >> (i * 8)) & 255;
            header[i + 4] = (length >> (i * 8)) & 255;
        }
        return transfer(header, 8, true) &&
               transfer(const_cast<char*>(data.data()), data.size(), true);
    }
    bool receive(unsigned& opcode, std::string& data) {
        unsigned char header[8];
        if (!transfer(header, 8, false)) {
            return false;
        }
        unsigned length = 0;
        opcode = 0;
        for (int i = 0; i < 4; ++i) {
            opcode |= unsigned(header[i]) << (i * 8);
            length |= unsigned(header[i + 4]) << (i * 8);
        }
        if (length > 65536) {
            return false;
        }
        data.resize(length);
        return transfer(data.data(), length, false);
    }
};
class Service {
    std::mutex mutex;
    std::condition_variable wake;
    std::thread worker;
    bool stopping = false, dirty = false, allowed = false;
    Activity pending;
    std::string statusText = "Disabled";
    void status(const std::string& text) {
        std::lock_guard<std::mutex> lock(mutex);
        statusText = text;
    }
    static Json payload(const Activity& a, unsigned nonce) {
        Json activity = Json::object();
        if (!a.details.empty()) {
            activity["details"] = a.details;
        }
        if (!a.state.empty()) {
            activity["state"] = a.state;
        }
        Json assets = Json::object();
        if (!a.largeImage.empty()) {
            assets["large_image"] = a.largeImage;
        }
        if (!a.largeImageText.empty()) {
            assets["large_text"] = a.largeImageText;
        }
        if (!a.smallImage.empty()) {
            assets["small_image"] = a.smallImage;
        }
        if (!a.smallImageText.empty()) {
            assets["small_text"] = a.smallImageText;
        }
        if (!assets.empty()) {
            activity["assets"] = assets;
        }
        if (a.startTimestamp > 0) {
            activity["timestamps"]["start"] = static_cast<long long>(a.startTimestamp);
        }
        if (a.endTimestamp > 0) {
            activity["timestamps"]["end"] = static_cast<long long>(a.endTimestamp);
        }
#ifdef _WIN32
        const auto pid = GetCurrentProcessId();
#else
        const auto pid = getpid();
#endif
        return Json{{"cmd", "SET_ACTIVITY"},
                    {"args", {{"pid", pid}, {"activity", activity}}},
                    {"nonce", std::to_string(nonce)}};
    }
    void run() {
        Connection connection;
        std::string client;
        unsigned nonce = 0;
        auto nextSend = std::chrono::steady_clock::now();
        while (true) {
            Activity activity;
            bool update = false;
            {
                std::unique_lock<std::mutex> lock(mutex);
                wake.wait_for(lock, std::chrono::milliseconds(100), [&] { return stopping; });
                if (stopping) {
                    break;
                }
                if (dirty && std::chrono::steady_clock::now() >= nextSend) {
                    activity = pending;
                    dirty = false;
                    update = true;
                }
            }
            try {
                if (update) {
                    nextSend = std::chrono::steady_clock::now() + std::chrono::seconds(2);
                    if (!connection.valid() || client != activity.appId) {
                        connection.close();
                        client.clear();
                        if (!connection.connect()) {
                            throw std::runtime_error(
                                "Discord desktop IPC unavailable; start Discord and refresh again");
                        }
                        if (!connection.sendFrame(
                                0, Json{{"v", 1}, {"client_id", activity.appId}}.dump())) {
                            throw std::runtime_error("Discord handshake send failed");
                        }
                        unsigned op;
                        std::string data;
                        if (!connection.receive(op, data) || op != 1) {
                            throw std::runtime_error("Discord handshake timed out or was rejected");
                        }
                        const auto reply = parseJson(data, 65536);
                        if (reply.value("evt", std::string{}) != "READY") {
                            throw std::runtime_error("Discord did not accept application ID");
                        }
                        client = activity.appId;
                    }
                    if (!connection.sendFrame(1, payload(activity, ++nonce).dump())) {
                        throw std::runtime_error("Discord activity send failed");
                    }
                    status("Activity submitted (awaiting Discord)");
                }
                if (connection.ready()) {
                    unsigned op;
                    std::string data;
                    if (!connection.receive(op, data) || op == 2) {
                        throw std::runtime_error("Discord IPC closed");
                    }
                    if (op == 3) {
                        if (!connection.sendFrame(4, data)) {
                            throw std::runtime_error("Discord heartbeat failed");
                        }
                    } else if (op == 1) {
                        const auto response = parseJson(data, 65536);
                        if (response.contains("evt") && response["evt"].is_string() &&
                            response["evt"].get<std::string>() == "ERROR") {
                            status(
                                "Discord rejected activity: " +
                                response.at("data").value("message", std::string("Unknown error")));
                        } else if (response.value("cmd", std::string{}) == "SET_ACTIVITY") {
                            status("Connected");
                        }
                    }
                }
            } catch (const std::exception& e) {
                connection.close();
                client.clear();
                status(e.what());
            }
        }
        connection.close(); // Discord clears this process's activity on disconnect.
    }

  public:
    ~Service() {
        stop();
    }
    void stop() {
        {
            std::lock_guard<std::mutex> lock(mutex);
            stopping = true;
            allowed = false;
            dirty = false;
        }
        wake.notify_all();
        if (worker.joinable()) {
            worker.join();
        }
        std::lock_guard<std::mutex> lock(mutex);
        statusText = "Disabled";
    }
    void configure(bool enabled) {
        stop();
        std::lock_guard<std::mutex> lock(mutex);
        allowed = enabled;
        stopping = false;
        pending = {};
        statusText = enabled ? "Idle (call refresh)" : "Disabled";
    }
    bool submit(const Activity& a) {
        std::lock_guard<std::mutex> lock(mutex);
        if (!allowed) {
            return false;
        }
        pending = a;
        dirty = true;
        if (!worker.joinable()) {
            worker = std::thread([this] { run(); });
        }
        wake.notify_all();
        return true;
    }
    std::string status() {
        std::lock_guard<std::mutex> lock(mutex);
        return statusText;
    }
};
inline Service service;
inline Activity authored;
inline void configure(const AssetManager& assets) {
    DiscordSettings settings;
    settings.load(assets);
    authored = {};
    service.configure(settings.enabled && settings.error.empty());
}
inline int refresh(lua_State* L) {
    if (authored.appId.empty() || authored.appId.size() > 32 ||
        authored.appId.find_first_not_of("0123456789") != std::string::npos) {
        return luaL_error(L, "DiscordRPC.appId must be a decimal application ID string");
    }
    if (authored.endTimestamp > 0 && authored.startTimestamp > 0 &&
        authored.endTimestamp < authored.startTimestamp) {
        return luaL_error(L, "DiscordRPC.endTimestamp must not precede startTimestamp");
    }
    bool submitted = false;
    char failure[256]{};
    try {
        submitted = service.submit(authored);
    } catch (const std::exception& e) {
        std::snprintf(failure, sizeof(failure), "%s", e.what());
    }
    if (*failure) {
        lua_pushboolean(L, false);
        lua_pushstring(L, failure);
        return 2;
    }
    lua_pushboolean(L, submitted);
    if (!submitted) {
        lua_pushliteral(L, "Enable Discord RPC in Project settings before Play");
        return 2;
    }
    return 1;
}
inline std::string* field(const char* key) {
    if (!std::strcmp(key, "appId")) {
        return &authored.appId;
    }
    if (!std::strcmp(key, "details")) {
        return &authored.details;
    }
    if (!std::strcmp(key, "state")) {
        return &authored.state;
    }
    if (!std::strcmp(key, "largeImage")) {
        return &authored.largeImage;
    }
    if (!std::strcmp(key, "largeImageText")) {
        return &authored.largeImageText;
    }
    if (!std::strcmp(key, "smallImage")) {
        return &authored.smallImage;
    }
    if (!std::strcmp(key, "smallImageText")) {
        return &authored.smallImageText;
    }
    return nullptr;
}
inline int index(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    if (auto* text = field(key)) {
        lua_pushlstring(L, text->data(), text->size());
    } else if (!std::strcmp(key, "startTimestamp")) {
        lua_pushnumber(L, authored.startTimestamp);
    } else if (!std::strcmp(key, "endTimestamp")) {
        lua_pushnumber(L, authored.endTimestamp);
    } else if (!std::strcmp(key, "refresh")) {
        lua_pushcfunction(L, refresh);
    } else if (!std::strcmp(key, "status")) {
        const auto s = service.status();
        lua_pushlstring(L, s.data(), s.size());
    } else {
        return luaL_error(L, "Unknown DiscordRPC field");
    }
    return 1;
}
inline int write(lua_State* L) {
    const char* key = luaL_checkstring(L, 2);
    if (auto* text = field(key)) {
        luaL_checktype(L, 3, LUA_TSTRING);
        std::size_t size;
        const char* value = lua_tolstring(L, 3, &size);
        if (size > 128 || std::memchr(value, 0, size)) {
            return luaL_error(L, "DiscordRPC strings are limited to 128 bytes without NUL");
        }
        text->assign(value, size);
    } else if (!std::strcmp(key, "startTimestamp") || !std::strcmp(key, "endTimestamp")) {
        const double value = lua_isnil(L, 3) ? 0 : luaL_checknumber(L, 3);
        if (!std::isfinite(value) || value < 0 || value > 253402300799.0 ||
            value != std::floor(value)) {
            return luaL_error(
                L, "DiscordRPC timestamps must be nonnegative whole Unix seconds, or nil");
        }
        if (!std::strcmp(key, "startTimestamp")) {
            authored.startTimestamp = value;
        } else {
            authored.endTimestamp = value;
        }
    } else {
        return luaL_error(L, "Unknown or read-only DiscordRPC field");
    }
    return 0;
}
inline void install(lua_State* L) {
    lua_newuserdatauv(L, 1, 0);
    lua_newtable(L);
    lua_pushcfunction(L, index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, write);
    lua_setfield(L, -2, "__newindex");
    lua_pushliteral(L, "locked");
    lua_setfield(L, -2, "__metatable");
    lua_setmetatable(L, -2);
    lua_setglobal(L, "DiscordRPC");
}
} // namespace DiscordPresence
