// Native Linux X11 desktop window frontend for PocketNT's shared ARM64 `pocketnt` NT kernel.
// Works on X11 and Wayland (via XWayland): launches `pocketnt` with POCKETNT_SCREEN and POCKETNT_INPUT,
// displays the live 32bpp BMP framebuffer in a real desktop window, and forwards mouse/keyboard events.
//
// Build:
//   clang++ -std=c++20 -O2 -Wall -Wextra -fno-rtti linux/pntwindow.cpp -o pntwindow -lX11
// Usage:
//   ./pntwindow [--pocketnt PATH] [--size WxH] --root /path/to/rootfs [pocketnt args...]
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

volatile sig_atomic_t g_stop = 0;

void on_sig(int) { g_stop = 1; }

uint16_t rd16(const uint8_t* p) {
    uint16_t v;
    std::memcpy(&v, p, 2);
    return v;
}

uint32_t rd32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

int32_t rdi32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

uint32_t keysym_to_vk(KeySym ks) {
    if (ks >= XK_a && ks <= XK_z) return static_cast<uint32_t>('A' + (ks - XK_a));
    if (ks >= XK_A && ks <= XK_Z) return static_cast<uint32_t>(ks);
    if (ks >= XK_0 && ks <= XK_9) return static_cast<uint32_t>(ks);
    if (ks >= XK_F1 && ks <= XK_F12) return static_cast<uint32_t>(0x70 + (ks - XK_F1));
    switch (ks) {
        case XK_Return:
        case XK_KP_Enter: return 0x0D;
        case XK_BackSpace: return 0x08;
        case XK_Tab: return 0x09;
        case XK_Escape: return 0x1B;
        case XK_space: return 0x20;
        case XK_Left: return 0x25;
        case XK_Up: return 0x26;
        case XK_Right: return 0x27;
        case XK_Down: return 0x28;
        case XK_Home: return 0x24;
        case XK_End: return 0x23;
        case XK_Page_Up: return 0x21;
        case XK_Page_Down: return 0x22;
        case XK_Insert: return 0x2D;
        case XK_Delete: return 0x2E;
        case XK_Shift_L: return 0xA0;
        case XK_Shift_R: return 0xA1;
        case XK_Control_L: return 0xA2;
        case XK_Control_R: return 0xA3;
        case XK_Alt_L: return 0xA4;
        case XK_Alt_R: return 0xA5;
        default: return 0;
    }
}

void write_input(int fd, const std::string& line) {
    if (fd < 0 || line.empty()) return;
    const char* p = line.data();
    size_t left = line.size();
    while (left > 0) {
        const ssize_t n = ::write(fd, p, left);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        p += n;
        left -= static_cast<size_t>(n);
    }
}

bool load_bmp(const std::string& path, int& out_w, int& out_h, std::vector<uint8_t>& out_bgra) {
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    if (fstat(fd, &st) != 0 || st.st_size < 54 || st.st_size > (64 * 1024 * 1024)) {
        ::close(fd);
        return false;
    }
    std::vector<uint8_t> raw(static_cast<size_t>(st.st_size));
    size_t got = 0;
    while (got < raw.size()) {
        const ssize_t r = ::read(fd, raw.data() + got, raw.size() - got);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        got += static_cast<size_t>(r);
    }
    ::close(fd);
    if (got < 54 || raw[0] != 'B' || raw[1] != 'M') return false;

    const uint32_t off = rd32(raw.data() + 10);
    const int32_t w = rdi32(raw.data() + 18);
    const int32_t h_raw = rdi32(raw.data() + 22);
    const uint16_t bpp = rd16(raw.data() + 28);
    if (w <= 0 || h_raw == 0 || bpp != 32) return false;
    const bool top_down = h_raw < 0;
    const int32_t h = top_down ? -h_raw : h_raw;
    if (w > 4096 || h > 4096) return false;
    const size_t stride = static_cast<size_t>(w) * 4u;
    const size_t need = static_cast<size_t>(off) + stride * static_cast<size_t>(h);
    if (got < need) return false;

    out_w = w;
    out_h = h;
    out_bgra.resize(stride * static_cast<size_t>(h));
    for (int32_t y = 0; y < h; ++y) {
        const int32_t src_y = top_down ? y : (h - 1 - y);
        std::memcpy(out_bgra.data() + static_cast<size_t>(y) * stride,
                    raw.data() + off + static_cast<size_t>(src_y) * stride, stride);
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    signal(SIGINT, on_sig);
    signal(SIGTERM, on_sig);

    std::string pocketnt_bin = "./pocketnt";
    std::string size_str = "1280x800";
    std::vector<std::string> child_args;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--pocketnt" && i + 1 < argc) {
            pocketnt_bin = argv[++i];
        } else if (a == "--size" && i + 1 < argc) {
            size_str = argv[++i];
        } else if (a == "--help" || a == "-h") {
            std::printf("Usage: %s [--pocketnt PATH] [--size WxH] --root /path/to/rootfs [pocketnt args...]\n", argv[0]);
            return 0;
        } else {
            child_args.push_back(a);
        }
    }

    int win_w = 1280, win_h = 800;
    if (std::sscanf(size_str.c_str(), "%dx%d", &win_w, &win_h) != 2 || win_w < 200 || win_h < 200) {
        win_w = 1280;
        win_h = 800;
    }

    Display* dpy = XOpenDisplay(nullptr);
    if (!dpy) {
        std::fprintf(stderr, "pntwindow: cannot open X11 display (is DISPLAY set?)\n");
        return 1;
    }

    char tmp_tmpl[] = "/tmp/pocketnt-x11-XXXXXX";
    char* tmp_dir = mkdtemp(tmp_tmpl);
    if (!tmp_dir) {
        std::fprintf(stderr, "pntwindow: mkdtemp failed: %s\n", strerror(errno));
        XCloseDisplay(dpy);
        return 1;
    }
    const std::string screen_path = std::string(tmp_dir) + "/screen.bmp";
    const std::string input_path = std::string(tmp_dir) + "/input.fifo";
    if (mkfifo(input_path.c_str(), 0600) != 0) {
        std::fprintf(stderr, "pntwindow: mkfifo failed: %s\n", strerror(errno));
        ::rmdir(tmp_dir);
        XCloseDisplay(dpy);
        return 1;
    }

    const int screen = DefaultScreen(dpy);
    Window win = XCreateSimpleWindow(dpy, RootWindow(dpy, screen), 0, 0,
                                     static_cast<unsigned>(win_w), static_cast<unsigned>(win_h),
                                     0, BlackPixel(dpy, screen), BlackPixel(dpy, screen));
    XStoreName(dpy, win, "PocketNT (Linux)");
    Atom wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &wm_delete, 1);
    XSelectInput(dpy, win, ExposureMask | KeyPressMask | KeyReleaseMask |
                               ButtonPressMask | ButtonReleaseMask | PointerMotionMask);
    XMapWindow(dpy, win);
    XFlush(dpy);

    const pid_t pid = fork();
    if (pid < 0) {
        std::fprintf(stderr, "pntwindow: fork failed: %s\n", strerror(errno));
        ::unlink(input_path.c_str());
        ::rmdir(tmp_dir);
        XDestroyWindow(dpy, win);
        XCloseDisplay(dpy);
        return 1;
    }
    if (pid == 0) {
        setenv("POCKETNT_SCREEN", screen_path.c_str(), 1);
        setenv("POCKETNT_INPUT", input_path.c_str(), 1);
        setenv("POCKETNT_SCREEN_SIZE", size_str.c_str(), 1);
        std::vector<char*> cargv;
        cargv.push_back(const_cast<char*>(pocketnt_bin.c_str()));
        for (const auto& s : child_args) cargv.push_back(const_cast<char*>(s.c_str()));
        cargv.push_back(nullptr);
        execvp(pocketnt_bin.c_str(), cargv.data());
        std::fprintf(stderr, "pntwindow: exec %s failed: %s\n", pocketnt_bin.c_str(), strerror(errno));
        _exit(127);
    }

    // Open write end non-blocking so UI remains responsive until pocketnt opens the FIFO for reading.
    int input_fd = ::open(input_path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
    GC gc = DefaultGC(dpy, screen);
    Visual* visual = DefaultVisual(dpy, screen);
    const int depth = DefaultDepth(dpy, screen);

    std::vector<uint8_t> frame;
    int frame_w = 0, frame_h = 0;
    struct timespec last_mtim{};
    off_t last_size = 0;
    unsigned buttons = 0;

    auto redraw = [&]() {
        if (frame.empty() || frame_w <= 0 || frame_h <= 0) return;
        XImage* img = XCreateImage(dpy, visual, static_cast<unsigned>(depth), ZPixmap, 0,
                                   reinterpret_cast<char*>(frame.data()),
                                   static_cast<unsigned>(frame_w), static_cast<unsigned>(frame_h), 32,
                                   frame_w * 4);
        if (img) {
            XPutImage(dpy, win, gc, img, 0, 0, 0, 0,
                      static_cast<unsigned>(frame_w), static_cast<unsigned>(frame_h));
            img->data = nullptr;  // frame vector owns memory
            XDestroyImage(img);
        }
    };

    while (!g_stop) {
        int status = 0;
        if (waitpid(pid, &status, WNOHANG) == pid) break;

        while (XPending(dpy) > 0) {
            XEvent ev;
            XNextEvent(dpy, &ev);
            if (ev.type == ClientMessage && static_cast<Atom>(ev.xclient.data.l[0]) == wm_delete) {
                g_stop = 1;
            } else if (ev.type == Expose) {
                redraw();
            } else if (ev.type == MotionNotify) {
                char buf[64];
                std::snprintf(buf, sizeof(buf), "m %d %d %u\n", ev.xmotion.x, ev.xmotion.y, buttons);
                write_input(input_fd, buf);
            } else if (ev.type == ButtonPress || ev.type == ButtonRelease) {
                const bool down = ev.type == ButtonPress;
                if (down && (ev.xbutton.button == Button4 || ev.xbutton.button == Button5)) {
                    write_input(input_fd, ev.xbutton.button == Button4 ? "w 120\n" : "w -120\n");
                } else {
                    unsigned bit = 0;
                    if (ev.xbutton.button == Button1) bit = 1u;
                    else if (ev.xbutton.button == Button3) bit = 2u;
                    else if (ev.xbutton.button == Button2) bit = 4u;
                    if (down) buttons |= bit;
                    else buttons &= ~bit;
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "m %d %d %u\n", ev.xbutton.x, ev.xbutton.y, buttons);
                    write_input(input_fd, buf);
                }
            } else if (ev.type == KeyPress || ev.type == KeyRelease) {
                const bool down = ev.type == KeyPress;
                char text[16] = {};
                KeySym ks = 0;
                const int n = XLookupString(&ev.xkey, text, sizeof(text) - 1, &ks, nullptr);
                const uint32_t vk = keysym_to_vk(ks);
                const uint32_t ch = (down && n == 1 && static_cast<unsigned char>(text[0]) >= 32)
                                        ? static_cast<unsigned char>(text[0])
                                        : 0;
                if (vk) {
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "k %u %u %u\n", vk, down ? 1u : 0u, ch);
                    write_input(input_fd, buf);
                } else if (ch) {
                    char buf[64];
                    std::snprintf(buf, sizeof(buf), "c %u\n", ch);
                    write_input(input_fd, buf);
                }
            }
        }

        struct stat sb{};
        if (stat(screen_path.c_str(), &sb) == 0 &&
            (sb.st_size != last_size || sb.st_mtim.tv_sec != last_mtim.tv_sec ||
             sb.st_mtim.tv_nsec != last_mtim.tv_nsec)) {
            int w = 0, h = 0;
            std::vector<uint8_t> next;
            if (load_bmp(screen_path, w, h, next)) {
                frame = std::move(next);
                frame_w = w;
                frame_h = h;
                last_size = sb.st_size;
                last_mtim = sb.st_mtim;
                redraw();
            }
        }
        usleep(16000);  // ~60 Hz poll
    }

    if (input_fd >= 0) ::close(input_fd);
    ::kill(pid, SIGTERM);
    int st = 0;
    ::waitpid(pid, &st, 0);
    ::unlink(screen_path.c_str());
    ::unlink(input_path.c_str());
    ::rmdir(tmp_dir);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    return 0;
}
