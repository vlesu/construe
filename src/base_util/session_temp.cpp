// SPDX-License-Identifier: AGPL-3.0-only
// Copyright (C) 2026 Arsenii Kurin — https://github.com/vlesu/construe
// Part of construe. Use, copying and modification only under the GNU AGPL v3; see LICENSE.

#include "base_util/session_temp.h"

#include "base_util/files.h"

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <process.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace construe {

namespace fs = std::filesystem;

namespace {

constexpr const char* kSessionTempLockName = ".construe-lock";
std::atomic<detail::SessionTempHook> lockOpenedHook{nullptr};
std::atomic<detail::SessionTempHook> removingHook{nullptr};

constexpr auto kUnlockedGrace = std::chrono::minutes(10);
constexpr std::intptr_t kNoLock = -1;

long processId() {
#ifdef _WIN32
    return static_cast<long>(_getpid());
#else
    return static_cast<long>(getpid());
#endif
}

enum class LockState { Acquired, Busy, Missing, Replaced };

LockState tryLock(const fs::path& p, bool create, std::intptr_t& out) {
    out = kNoLock;
#ifdef _WIN32
    const HANDLE h = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE | DELETE, 0, nullptr,
                                 create ? OPEN_ALWAYS : OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        const DWORD e = GetLastError();
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? LockState::Missing : LockState::Busy;
    }
    out = reinterpret_cast<std::intptr_t>(h);
    return LockState::Acquired;
#else
    const int fd = ::open(p.c_str(), (create ? O_CREAT : 0) | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) return errno == ENOENT ? LockState::Missing : LockState::Busy;
    if (const auto hook = lockOpenedHook.load()) hook(p);
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd);
        return LockState::Busy;
    }
    struct stat opened {};
    struct stat named {};
    if (::fstat(fd, &opened) != 0 || ::stat(p.c_str(), &named) != 0 || opened.st_dev != named.st_dev ||
        opened.st_ino != named.st_ino) {
        ::close(fd);
        return LockState::Replaced;
    }
    out = fd;
    return LockState::Acquired;
#endif
}

void closeLock(std::intptr_t lock) {
    if (lock == kNoLock) return;
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(lock));
#else
    ::close(static_cast<int>(lock));
#endif
}

bool raised(const std::atomic<bool>* cancel) { return cancel && cancel->load(std::memory_order_relaxed); }

bool removeTree(const fs::path& dir, const std::atomic<bool>* cancel) {
    std::error_code ec;
    std::vector<fs::path> entries;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) entries.push_back(it->path());
    for (const fs::path& p : entries) {
        if (raised(cancel)) return false;
        const fs::file_status st = fs::symlink_status(p, ec);
        if (!ec && fs::is_directory(st)) {
            removeTree(p, cancel);
        } else {
            fs::remove(p, ec);
        }
    }
    if (raised(cancel)) return false;
    fs::remove(dir, ec);
    return !fs::exists(fs::symlink_status(dir, ec));
}

bool removeHeld(const fs::path& dir, std::intptr_t lock, const std::atomic<bool>* cancel) {
    if (const auto hook = removingHook.load()) hook(dir);
#ifdef _WIN32
    std::error_code ec;
    std::vector<fs::path> entries;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->path().filename() != kSessionTempLockName) entries.push_back(it->path());
    for (const fs::path& p : entries) {
        if (raised(cancel)) break;
        const fs::file_status st = fs::symlink_status(p, ec);
        if (!ec && fs::is_directory(st)) {
            removeTree(p, cancel);
        } else {
            fs::remove(p, ec);
        }
    }
    if (raised(cancel)) {
        closeLock(lock);
        return false;
    }
    FILE_DISPOSITION_INFO info{};
    info.DeleteFile = TRUE;
    SetFileInformationByHandle(reinterpret_cast<HANDLE>(lock), FileDispositionInfo, &info, sizeof info);
    closeLock(lock);
    fs::remove(dir, ec);
    return !fs::exists(fs::symlink_status(dir, ec));
#else
    const bool gone = removeTree(dir, cancel);
    closeLock(lock);
    return gone;
#endif
}

bool hasPrefix(const std::string& name, const std::string& prefix) {
    return name.size() > prefix.size() + 1 && name.compare(0, prefix.size(), prefix) == 0 && name[prefix.size()] == '-';
}

}

const char* sessionTempLockName() { return kSessionTempLockName; }

void detail::setSessionTempLockOpenedHook(SessionTempHook hook) { lockOpenedHook.store(hook); }
void detail::setSessionTempRemovingHook(SessionTempHook hook) { removingHook.store(hook); }

struct SessionTempDir::State {
    fs::path path;
    std::intptr_t lock = kNoLock;
    bool keep = false;
};

std::optional<SessionTempDir> SessionTempDir::create(const fs::path& parent, const std::string& prefix) {
    std::error_code ec;
    const std::string base = prefix + "-" + std::to_string(processId());
    int removedUnderUs = 0;
    for (int n = 0; n < 100; ++n) {
        const fs::path dir = parent / (n == 0 ? base : base + "-" + std::to_string(n));
        if (!fs::create_directory(dir, ec)) {
            if (ec == std::errc::file_exists && ++removedUnderUs < 100) {
                --n;
                continue;
            }
#ifdef _WIN32
            if (ec.value() == ERROR_FILE_NOT_FOUND && ++removedUnderUs < 100) {
                --n;
                continue;
            }
            if (ec.value() == ERROR_ACCESS_DENIED && ++removedUnderUs < 100) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                --n;
                continue;
            }
#endif
            if (ec) return std::nullopt;
        }
        std::intptr_t lock = kNoLock;
        const LockState state = tryLock(dir / kSessionTempLockName, true, lock);
        if ((state == LockState::Replaced || state == LockState::Missing) && ++removedUnderUs < 100) {
            --n;
            continue;
        }
        if (state != LockState::Acquired) continue;
        std::vector<fs::path> old;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().filename() != kSessionTempLockName) old.push_back(it->path());
        for (const fs::path& p : old) fs::remove_all(p, ec);
        auto held = std::make_unique<State>();
        held->path = dir;
        held->lock = lock;
        return SessionTempDir(std::move(held));
    }
    return std::nullopt;
}

SessionTempDir::SessionTempDir(std::unique_ptr<State> s) noexcept : s_(std::move(s)) {}

SessionTempDir::SessionTempDir(SessionTempDir&& other) noexcept = default;

SessionTempDir& SessionTempDir::operator=(SessionTempDir&& other) noexcept {
    if (this != &other) {
        release();
        s_ = std::move(other.s_);
    }
    return *this;
}

SessionTempDir::~SessionTempDir() { release(); }

fs::path SessionTempDir::path() const { return s_ ? s_->path : fs::path(); }

void SessionTempDir::keep() {
    if (s_) s_->keep = true;
}

void SessionTempDir::release() {
    if (!s_) return;
    if (s_->keep) {
        closeLock(s_->lock);
    } else {
        removeHeld(s_->path, s_->lock, nullptr);
    }
    s_.reset();
}

int removeStaleSessionTempDirs(const fs::path& parent, const std::string& prefix, const std::atomic<bool>* cancel) {
    std::error_code ec;
    std::vector<fs::path> candidates;
    for (fs::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec)) {
        if (raised(cancel)) return 0;
        if (hasPrefix(it->path().filename().string(), prefix)) candidates.push_back(it->path());
    }
    int removed = 0;
    for (const fs::path& dir : candidates) {
        if (raised(cancel)) break;
        const fs::file_status st = fs::symlink_status(dir, ec);
        if (ec || !fs::is_directory(st)) continue;
        std::intptr_t lock = kNoLock;
        const LockState state = tryLock(dir / kSessionTempLockName, false, lock);
        if (state == LockState::Busy || state == LockState::Replaced) continue;
        if (state == LockState::Missing) {
            const auto written = fs::last_write_time(dir, ec);
            if (ec || fs::file_time_type::clock::now() - written < kUnlockedGrace) continue;
        }
        if (state == LockState::Missing) {
            if (removeTree(dir, cancel)) ++removed;
        } else if (removeHeld(dir, lock, cancel)) {
            ++removed;
        }
    }
    return removed;
}

namespace {

#ifdef _WIN32
const char* const kTempVars[] = {"TMP", "TEMP"};
#else
const char* const kTempVars[] = {"TMPDIR"};
#endif

std::optional<std::string> readVar(const char* name) {
#ifdef _WIN32
    const std::wstring wname(name, name + std::char_traits<char>::length(name));
    std::wstring buf(512, L'\0');
    for (;;) {
        SetLastError(ERROR_SUCCESS);
        const DWORD n = GetEnvironmentVariableW(wname.c_str(), buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return GetLastError() == ERROR_ENVVAR_NOT_FOUND ? std::nullopt : std::optional<std::string>(std::string());
        if (n < buf.size()) {
            buf.resize(n);
            break;
        }
        buf.resize(n + 1);
    }
    const auto u8 = fs::path(buf).u8string();
    return std::string(u8.begin(), u8.end());
#else
    const char* v = std::getenv(name);
    return v ? std::optional<std::string>(v) : std::nullopt;
#endif
}

void writeVar(const char* name, const std::optional<std::string>& value) {
#ifdef _WIN32
    const std::wstring wname(name, name + std::char_traits<char>::length(name));
    _wputenv_s(wname.c_str(), value ? u8path(*value).c_str() : L"");
#else
    if (value) {
        ::setenv(name, value->c_str(), 1);
    } else {
        ::unsetenv(name);
    }
#endif
}

std::string nativeU8(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

struct ProcessTemp {
    std::mutex mutex;
    std::optional<SessionTempDir> dir;
    fs::path systemDir;
    std::vector<std::optional<std::string>> saved;
    std::thread sweeper;
    std::atomic<bool> cancelSweep{false};
    bool exitHook = false;
};

ProcessTemp& processTemp() {
    static ProcessTemp* const state = new ProcessTemp;
    return *state;
}

void redirect(ProcessTemp& s, bool toProcessDir) {
    for (std::size_t i = 0; i < std::size(kTempVars); ++i)
        writeVar(kTempVars[i], toProcessDir ? std::optional<std::string>(nativeU8(s.dir->path())) : s.saved[i]);
}

}

bool beginProcessTemp(const std::string& prefix, const std::string& sweepPrefix, bool sweepInBackground) {
    ProcessTemp& s = processTemp();
    const std::lock_guard<std::mutex> guard(s.mutex);
    if (s.dir) return true;
    std::error_code ec;
    const fs::path system = fs::temp_directory_path(ec);
    if (ec) return false;
    s.dir = SessionTempDir::create(system, prefix);
    if (!s.dir) return false;
    s.systemDir = system;
    s.saved.clear();
    for (const char* name : kTempVars) s.saved.push_back(readVar(name));
    redirect(s, true);
    if (!s.exitHook) {
        s.exitHook = true;
        std::atexit([] { endProcessTemp(); });
    }
    s.cancelSweep = false;
    if (sweepInBackground) {
        s.sweeper = std::thread([system, sweepPrefix, &s] { removeStaleSessionTempDirs(system, sweepPrefix, &s.cancelSweep); });
    } else {
        removeStaleSessionTempDirs(system, sweepPrefix, nullptr);
    }
    return true;
}

void endProcessTemp() {
    ProcessTemp& s = processTemp();
    std::thread sweeper;
    {
        const std::lock_guard<std::mutex> guard(s.mutex);
        s.cancelSweep = true;
        sweeper = std::move(s.sweeper);
    }
    if (sweeper.joinable()) sweeper.join();
    const std::lock_guard<std::mutex> guard(s.mutex);
    if (!s.dir) return;
    redirect(s, false);
    s.dir.reset();
    s.systemDir.clear();
}

fs::path processTempDir() {
    ProcessTemp& s = processTemp();
    const std::lock_guard<std::mutex> guard(s.mutex);
    return s.dir ? s.dir->path() : fs::path();
}

fs::path systemTempDir() {
    ProcessTemp& s = processTemp();
    {
        const std::lock_guard<std::mutex> guard(s.mutex);
        if (s.dir) return s.systemDir;
    }
    std::error_code ec;
    return fs::temp_directory_path(ec);
}

void keepProcessTemp() {
    ProcessTemp& s = processTemp();
    const std::lock_guard<std::mutex> guard(s.mutex);
    if (s.dir) s.dir->keep();
}

SystemTempScope::SystemTempScope() {
    ProcessTemp& s = processTemp();
    const std::lock_guard<std::mutex> guard(s.mutex);
    if (s.dir) redirect(s, false);
}

SystemTempScope::~SystemTempScope() {
    ProcessTemp& s = processTemp();
    const std::lock_guard<std::mutex> guard(s.mutex);
    if (s.dir) redirect(s, true);
}

}
