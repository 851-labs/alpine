#pragma once
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdexcept>
#include <set>
#include <cstdint>
#include <vector>

namespace alpine {
// Fixed-size TrueColor surface with a back buffer. Drawing stays on the UI thread.
class Surface {
    Display* display = XOpenDisplay(nullptr);
    Window window;
    GC brush;
    Pixmap buffer;
    Atom close;
    int width, height;
    std::set<KeySym> keys;
public:
    Surface(const char* title, int w, int h) : width(w), height(h) {
        if (!display) throw std::runtime_error("X11 display unavailable");
        auto root = DefaultRootWindow(display);
        window = XCreateSimpleWindow(display, root, 0, 0, w, h, 0, 0, 0);
        XStoreName(display, window, title);
        XSizeHints hints{};
        hints.flags = PMinSize | PMaxSize;
        hints.min_width = hints.max_width = w;
        hints.min_height = hints.max_height = h;
        XSetWMNormalHints(display, window, &hints);
        XSelectInput(display, window, KeyPressMask | KeyReleaseMask | FocusChangeMask);
        close = XInternAtom(display, "WM_DELETE_WINDOW", False);
        XSetWMProtocols(display, window, &close, 1);
        brush = XCreateGC(display, window, 0, nullptr);
        buffer = XCreatePixmap(display, window, w, h, DefaultDepth(display, DefaultScreen(display)));
        XMapWindow(display, window);
    }
    Surface(const Surface&) = delete;
    Surface& operator=(const Surface&) = delete;
    ~Surface() {
        XFreeGC(display, brush);
        XFreePixmap(display, buffer);
        XDestroyWindow(display, window);
        XCloseDisplay(display);
    }
    bool poll() {
        while (XPending(display)) {
            XEvent e;
            XNextEvent(display, &e);
            if (e.type == ClientMessage && Atom(e.xclient.data.l[0]) == close) return false;
            if (e.type == FocusOut) keys.clear();
            if (e.type == KeyPress) keys.insert(XLookupKeysym(&e.xkey, 0));
            if (e.type == KeyRelease) keys.erase(XLookupKeysym(&e.xkey, 0));
        }
        return true;
    }
    bool down(KeySym key) const { return keys.count(key); }
    // Copy a complete 0x00RRGGBB frame into the back buffer. XPutImage
    // consumes the borrowed bytes before returning.
    void blit(const std::vector<std::uint32_t>& pixels) {
        if (pixels.size() != std::size_t(width)*height)
            throw std::invalid_argument("surface pixel count mismatch");
        XImage image{};
        image.width = width;
        image.height = height;
        image.depth = DefaultDepth(display,DefaultScreen(display));
        image.format = ZPixmap;
        image.bits_per_pixel = image.bitmap_pad = image.bitmap_unit = 32;
        image.bytes_per_line = width*4;
        std::uint32_t test = 1;
        image.byte_order = *reinterpret_cast<unsigned char*>(&test) ? LSBFirst : MSBFirst;
        image.bitmap_bit_order = image.byte_order;
        image.data = reinterpret_cast<char*>(const_cast<std::uint32_t*>(pixels.data()));
        if (image.depth != 24 || !XInitImage(&image))
            throw std::runtime_error("expected a 24-bit TrueColor display");
        XPutImage(display,buffer,brush,&image,0,0,0,0,width,height);
    }
    void present() {
        XCopyArea(display, buffer, window, brush, 0, 0, width, height, 0, 0);
        XFlush(display);
    }
    void rect(int x,int y,int w,int h,unsigned rgb) {
        XSetForeground(display, brush, rgb);
        XFillRectangle(display, buffer, brush, x,y,w,h);
    }
    void disk(int x,int y,int r,unsigned rgb) {
        XSetForeground(display, brush, rgb);
        XFillArc(display, buffer, brush, x-r,y-r,2*r,2*r,0,360*64);
    }
    // Angles in turns, clockwise from twelve o'clock.
    void arc(int x,int y,int r,double start,double length,int stroke,unsigned rgb) {
        XSetForeground(display, brush, rgb);
        XSetLineAttributes(display, brush, stroke, LineSolid, CapRound, JoinRound);
        XDrawArc(display, buffer, brush, x-r,y-r,2*r,2*r,
                 int((.25-start)*360*64), -int(length*360*64));
    }
};
}
