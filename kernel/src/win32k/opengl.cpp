// Between Windows OpenGL 3.2+ clients (driver/gl/pntgl_dll.cpp) and the Android OpenGL ES 3.x
// daemon (`pntgl --serve`): spawns the daemon lazily over a stdin/stdout pipe pair, monitors
// daemon liveness with poll(), and exchanges framed PTGL messages with strict bounds checks.
#include "opengl.hpp"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>

#include "../../../driver/common/gl_protocol.hpp"
#include "../log.hpp"

namespace pn::win32k {

namespace {

std::mutex g_gl_mu;
int g_gl_to_daemon = -1;
int g_gl_from_daemon = -1;
pid_t g_gl_pid = -1;

void close_locked() {
    if (g_gl_to_daemon >= 0) {
        ::close(g_gl_to_daemon);
        g_gl_to_daemon = -1;
    }
    if (g_gl_from_daemon >= 0) {
        ::close(g_gl_from_daemon);
        g_gl_from_daemon = -1;
    }
    if (g_gl_pid > 0) {
        ::kill(g_gl_pid, SIGTERM);
        int status = 0;
        ::waitpid(g_gl_pid, &status, WNOHANG);
        g_gl_pid = -1;
    }
}

bool fd_dead(int fd) {
    if (fd < 0) return true;
    pollfd p{fd, 0, 0};
    return ::poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR | POLLNVAL));
}

bool write_all(int fd, const void* buf, size_t n) {
    const auto* p = static_cast<const u8*>(buf);
    while (n > 0) {
        const ssize_t k = ::write(fd, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

bool read_all(int fd, void* buf, size_t n) {
    auto* p = static_cast<u8*>(buf);
    while (n > 0) {
        const ssize_t k = ::read(fd, p, n);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return false;
        p += k;
        n -= static_cast<size_t>(k);
    }
    return true;
}

bool ensure_locked() {
    if (g_gl_pid > 0 && !fd_dead(g_gl_to_daemon) && !fd_dead(g_gl_from_daemon)) return true;
    close_locked();

    int in_pipe[2] = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (::pipe2(in_pipe, O_CLOEXEC) != 0 || ::pipe2(out_pipe, O_CLOEXEC) != 0) {
        if (in_pipe[0] >= 0) ::close(in_pipe[0]);
        if (in_pipe[1] >= 0) ::close(in_pipe[1]);
        if (out_pipe[0] >= 0) ::close(out_pipe[0]);
        if (out_pipe[1] >= 0) ::close(out_pipe[1]);
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        return false;
    }
    if (pid == 0) {
        ::dup2(in_pipe[0], STDIN_FILENO);
        ::dup2(out_pipe[1], STDOUT_FILENO);
        ::close(in_pipe[0]);
        ::close(in_pipe[1]);
        ::close(out_pipe[0]);
        ::close(out_pipe[1]);
        ::execlp("pntgl", "pntgl", "--serve", nullptr);
        _exit(127);
    }

    ::close(in_pipe[0]);
    ::close(out_pipe[1]);
    g_gl_to_daemon = in_pipe[1];
    g_gl_from_daemon = out_pipe[0];
    g_gl_pid = pid;
    PN_INFO("[gl] started pntgl --serve (pid %d)", pid);
    return true;
}

}  // namespace

bool gl_is_pipe_name(const std::u16string& name) {
    // Strip optional \Device\NamedPipe\ or \\.\pipe\ prefix if passed by caller.
    std::u16string tail = name;
    for (const char16_t* prefix : {u"\\Device\\NamedPipe\\", u"\\\\.\\pipe\\"}) {
        const std::u16string p(prefix);
        if (tail.size() >= p.size() && tail.compare(0, p.size(), p) == 0) {
            tail.erase(0, p.size());
            break;
        }
    }
    const std::u16string target = u"pntgl";
    if (tail.size() != target.size()) return false;
    for (size_t i = 0; i < target.size(); ++i) {
        char16_t c = tail[i];
        if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c + 32);
        if (c != target[i]) return false;
    }
    return true;
}

bool gl_ensure_daemon() {
    std::lock_guard lk(g_gl_mu);
    return ensure_locked();
}

NTSTATUS gl_exchange(const void* req, size_t req_size, std::vector<u8>& out_resp) {
    out_resp.clear();
    if (!req || req_size < sizeof(::pntgl::proto::CommandHeader)) return st::INVALID_PARAMETER;
    if (req_size - sizeof(::pntgl::proto::CommandHeader) > ::pntgl::proto::kMaxPayloadBytes) {
        return st::INVALID_PARAMETER;
    }
    std::lock_guard lk(g_gl_mu);
    if (!ensure_locked()) return st::UNSUCCESSFUL;
    if (!write_all(g_gl_to_daemon, req, req_size)) {
        close_locked();
        return st::UNSUCCESSFUL;
    }
    ::pntgl::proto::ResponseHeader hdr{};
    if (!read_all(g_gl_from_daemon, &hdr, sizeof(hdr))) {
        close_locked();
        return st::UNSUCCESSFUL;
    }
    if (hdr.magic != ::pntgl::proto::kMagic || hdr.version != ::pntgl::proto::kVersion ||
        hdr.size < sizeof(hdr) || hdr.size - sizeof(hdr) > ::pntgl::proto::kMaxPayloadBytes) {
        close_locked();
        return st::UNSUCCESSFUL;
    }
    out_resp.resize(hdr.size);
    std::memcpy(out_resp.data(), &hdr, sizeof(hdr));
    const size_t tail = hdr.size - sizeof(hdr);
    if (tail && !read_all(g_gl_from_daemon, out_resp.data() + sizeof(hdr), tail)) {
        close_locked();
        return st::UNSUCCESSFUL;
    }
    return st::SUCCESS;
}

void gl_shutdown_daemon() {
    std::lock_guard lk(g_gl_mu);
    close_locked();
}

}  // namespace pn::win32k
