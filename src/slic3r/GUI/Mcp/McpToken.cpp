#include "McpToken.hpp"
#include <boost/nowide/convert.hpp>
#include <stdexcept>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/nowide/fstream.hpp>
#include <boost/system/error_code.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <random>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Slic3r { namespace GUI { namespace Mcp {

namespace fs = boost::filesystem;

namespace {

// Token directories and discovery records must use the same complete mapping.
// A fallthrough to another action scope would overwrite its published credential.
const char* scope_name(CredentialScope scope)
{
    switch (scope) {
    case CredentialScope::Inspection: return "mcp-inspection";
    case CredentialScope::SliceActions: return "mcp-slice-actions";
    case CredentialScope::ProcessActions: return "mcp-process-actions";
    case CredentialScope::ExportActions: return "mcp-export-actions";
    case CredentialScope::PlateActions: return "mcp-plate-actions";
    default: throw std::invalid_argument("Unknown MCP credential scope");
    }
}

std::string path_to_utf8(const fs::path& path)
{
#ifdef _WIN32
    return boost::nowide::narrow(path.native());
#else
    return path.string();
#endif
}

// Fail closed on an existing shared or symlinked token namespace. Do not repair permissions on
// another installation's files, and never place a credential in the full MCP namespace.
void require_private(const fs::path& path, bool directory)
{
    const auto status = fs::symlink_status(path);
    if (directory ? !fs::is_directory(status) : !fs::is_regular_file(status))
        throw std::runtime_error("Inspection credential path is not a private regular file/directory");
#ifndef _WIN32
    struct stat st;
    if (::lstat(path.string().c_str(), &st) != 0 || st.st_uid != ::geteuid() || (st.st_mode & 0077) != 0)
        throw std::runtime_error("Inspection credential path must be owned by this user with owner-only permissions");
#endif
}

bool is_token(const std::string& s)
{
    return s.size() == 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
}

int current_pid()
{
#ifdef _WIN32
    return int(GetCurrentProcessId());
#else
    return int(getpid());
#endif
}

// A process that exists but belongs to another user still counts: the question is whether the pid is taken.
bool process_running(int pid)
{
    if (pid <= 0)
        return false;
#ifdef _WIN32
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, DWORD(pid));
    if (process == nullptr)
        return GetLastError() == ERROR_ACCESS_DENIED;
    DWORD      code    = 0;
    const bool running = GetExitCodeProcess(process, &code) && code == STILL_ACTIVE;
    CloseHandle(process);
    return running;
#else
    return ::kill(pid_t(pid), 0) == 0 || errno == EPERM;
#endif
}

} // namespace

std::string random_token()
{
    std::random_device rd;
    std::string        out;
    out.reserve(64);
    static const char* hex = "0123456789abcdef";
    for (int i = 0; i < 32; ++i) {
        const unsigned v = rd() & 0xFFu;
        out.push_back(hex[v >> 4]);
        out.push_back(hex[v & 0xF]);
    }
    return out;
}

fs::path mcp_dir(const fs::path& datadir, CredentialScope scope)
{
    const fs::path dir = datadir / scope_name(scope);
#ifndef _WIN32
    // Atomic private creation: another startup must never observe a freshly made 0755 directory.
    if (::mkdir(dir.string().c_str(), 0700) != 0 && errno != EEXIST)
        throw std::runtime_error("Cannot create inspection credential directory");
#else
    boost::system::error_code ec;
    fs::create_directory(dir, ec);
    if (ec)
        throw std::runtime_error("Cannot create inspection credential directory");
#endif
    require_private(dir, true);
    return dir;
}

bool write_private_file(const fs::path& path, const std::string& content, std::string& err)
{
    fs::path tmp = path;
    tmp += ".tmp-" + random_token().substr(0, 8);
#ifndef _WIN32
    const int fd = ::open(tmp.string().c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
        err = "cannot create " + path_to_utf8(tmp);
        return false;
    }
    const char* data = content.data();
    std::size_t left = content.size();
    while (left > 0) {
        const ssize_t n = ::write(fd, data, left);
        if (n <= 0) {
            ::close(fd);
            ::unlink(tmp.string().c_str());
            err = "cannot write " + path_to_utf8(tmp);
            return false;
        }
        data += n;
        left -= std::size_t(n);
    }
    ::close(fd);
#else
    // %APPDATA% is private to the user through its ACL; the file inherits it.
    {
        boost::nowide::ofstream out(path_to_utf8(tmp).c_str(), std::ios::binary | std::ios::trunc);
        if (!out) {
            err = "cannot create " + path_to_utf8(tmp);
            return false;
        }
        out << content;
    }
#endif
    boost::system::error_code ec;
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(tmp, ec);
        err = "cannot replace " + path_to_utf8(path);
        return false;
    }
    return true;
}

std::string load_or_create_token(const fs::path& datadir, std::string& err, CredentialScope scope)
{
    const fs::path file = mcp_dir(datadir, scope) / "token";
    const auto read_token = [&]() -> std::string {
        require_private(file, false);
        boost::nowide::ifstream in(path_to_utf8(file).c_str());
        std::string             token;
        std::getline(in, token);
        token.erase(std::remove_if(token.begin(), token.end(), [](unsigned char c) { return std::isspace(c) != 0; }), token.end());
        if (is_token(token))
            return token;
        err = "Existing inspection token is invalid; it was not replaced";
        return {};
    };
    if (fs::exists(fs::symlink_status(file)))
        return read_token();

    // Publish a completely written private inode without replacing another startup's winner.
    // Opening the final file with O_EXCL would expose an empty/partial token to concurrent readers.
    const fs::path staged = file.parent_path() / ("token-stage-" + random_token());
    if (!write_private_file(staged, random_token() + "\n", err))
        return {};
    boost::system::error_code ec, cleanup;
    fs::create_hard_link(staged, file, ec);
    fs::remove(staged, cleanup);
    if (ec && ec != boost::system::errc::file_exists) {
        err = "Cannot publish inspection token without replacing an existing file";
        return {};
    }
    return read_token();
}

std::string regenerate_token(const fs::path& datadir, std::string& err, CredentialScope scope)
{
    const std::string token = random_token();
    if (!write_private_file(mcp_dir(datadir, scope) / "token", token + "\n", err))
        return {};
    return token;
}

fs::path discovery_path(const fs::path& datadir, CredentialScope scope) { return datadir / scope_name(scope) / "server.json"; }

bool write_discovery(const fs::path& datadir, const nlohmann::json& info, std::string& err, CredentialScope scope)
{
    mcp_dir(datadir, scope);
    return write_private_file(discovery_path(datadir, scope), info.dump(2) + "\n", err);
}

nlohmann::json load_discovery(const fs::path& datadir, CredentialScope scope)
{
    boost::nowide::ifstream in(path_to_utf8(discovery_path(datadir, scope)).c_str());
    if (!in)
        return nullptr;
    nlohmann::json info = nlohmann::json::parse(in, nullptr, false);
    return info.is_object() ? info : nlohmann::json();
}

void remove_discovery(const fs::path& datadir, CredentialScope scope)
{
    // A file that does not parse names no owner and is removed.
    const nlohmann::json info = load_discovery(datadir, scope);
    if (info.is_object() && info.value("pid", 0) != current_pid())
        return;
    boost::system::error_code ec;
    fs::remove(discovery_path(datadir, scope), ec);
}

bool discovery_held_by_other(const fs::path& datadir, int port, CredentialScope scope)
{
    const nlohmann::json info = load_discovery(datadir, scope);
    if (!info.is_object() || info.value("port", 0) != port)
        return false;
    const int pid = info.value("pid", 0);
    return pid != current_pid() && process_running(pid);
}

}}} // namespace Slic3r::GUI::Mcp
