/* qwm (quartz window manager) */
/* v0.1 - see LICENSE for details */

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/XKBlib.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <time.h>
#define VERSION "0.1"

/* config */
#define MOD Mod1Mask
#define BORDER_WIDTH 0
#define BORDER_COLOR 0x000000
#define FPS 70
#define FPS_NS (1000000000 / FPS)


static Display *dpy;
static Window root;
static XButtonEvent drag_start;
static XWindowAttributes drag_attr;
static Window drag_window;
static Window focused_window = None;
static struct timespec last_frame_time;
typedef struct {
    unsigned int mod;
    KeySym keysym;
    void (*func)(const char *);
    const char *arg;
} Key;

static void spawn_cmd(const char *cmd) {
    if (fork() == 0) {
        if (dpy)
            close(ConnectionNumber(dpy));
        execl("/bin/sh", "sh", "-c", cmd, NULL);
        _exit(1);
    }
}
static void killclient(const char *arg) {
    XEvent ke;
    Atom *protocols;
    int n, i;
    int exists = 0;
    Atom wm_delete;
    if (focused_window == None)
        return;
    wm_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    if (XGetWMProtocols(dpy, focused_window, &protocols, &n)) {
        for (i = 0; i < n; i++) {
            if (protocols[i] == wm_delete)
                exists = 1;
        }
        XFree(protocols);
    }
    if (exists) {
        ke.type = ClientMessage;
        ke.xclient.window = focused_window;
        ke.xclient.message_type = XInternAtom(dpy, "WM_PROTOCOLS", False);
        ke.xclient.format = 32;
        ke.xclient.data.l[0] = wm_delete;
        ke.xclient.data.l[1] = CurrentTime;
        XSendEvent(dpy, focused_window, False, NoEventMask, &ke);
    } else {
        XGrabServer(dpy);
        XSetCloseDownMode(dpy, DestroyAll);
        XKillClient(dpy, focused_window);
        XSync(dpy, False);
        XUngrabServer(dpy);
    }
}

static Key keys[] = {
    { MOD|ShiftMask,     XK_x,      spawn_cmd,  "urxvt" },
    { MOD,               XK_d,      spawn_cmd,  "dmenu_run" },
    { MOD|ShiftMask,     XK_f,      spawn_cmd,  "firefox" },
    { MOD|ShiftMask,     XK_Return, spawn_cmd,  "urxvt" },
    { MOD|ShiftMask,     XK_q,      killclient, NULL },
};




static void grabkeys(void) {
    unsigned int i;
    KeyCode code;
    XUngrabKey(dpy, AnyKey, AnyModifier, root);
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if ((code = XKeysymToKeycode(dpy, keys[i].keysym))) {
            XGrabKey(dpy, code, keys[i].mod, root,
                     True, GrabModeAsync, GrabModeAsync);
            XGrabKey(dpy, code, keys[i].mod | Mod2Mask, root,
                     True, GrabModeAsync, GrabModeAsync);
            XGrabKey(dpy, code, keys[i].mod | LockMask, root,
                     True, GrabModeAsync, GrabModeAsync);
            XGrabKey(dpy, code, keys[i].mod | Mod2Mask | LockMask, root,
                     True, GrabModeAsync, GrabModeAsync);
        }
    }
}

static void keypress(XEvent *e) {
    unsigned int i;
    KeySym keysym;
    XKeyEvent *ev = &e->xkey;
    keysym = XkbKeycodeToKeysym(dpy, ev->keycode, 0, 0);
    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (keysym == keys[i].keysym &&
            (ev->state & ~(Mod2Mask | LockMask)) == keys[i].mod &&
            keys[i].func) {
            keys[i].func(keys[i].arg);
        }
    }
}

static void manage(Window w) {
    XSetWindowBorderWidth(dpy, w, BORDER_WIDTH);
    XSetWindowBorder(dpy, w, BORDER_COLOR);
    XSelectInput(dpy, w, EnterWindowMask | FocusChangeMask | StructureNotifyMask);
    XGrabButton(dpy, Button1, MOD, w, False,
                ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                GrabModeAsync, GrabModeAsync, None, None);
    XGrabButton(dpy, Button3, MOD, w, False,
                ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                GrabModeAsync, GrabModeAsync, None, None);
    XMapWindow(dpy, w);
    XRaiseWindow(dpy, w);
    XSetInputFocus(dpy, w, RevertToPointerRoot, CurrentTime);
    focused_window = w;
}

static void buttonpress(XEvent *e) {
    XButtonPressedEvent *ev = &e->xbutton;
    if (ev->subwindow == None) return;
    drag_window = ev->subwindow;
    focused_window = ev->subwindow;
    XGetWindowAttributes(dpy, drag_window, &drag_attr);
    drag_start = *ev;
    clock_gettime(CLOCK_MONOTONIC, &last_frame_time);
    XRaiseWindow(dpy, drag_window);
    XSetInputFocus(dpy, drag_window, RevertToPointerRoot, CurrentTime);
}

static void motionnotify(XEvent *e) {
    XMotionEvent *ev = &e->xmotion;
    int xdiff, ydiff;
    struct timespec current_time, time_diff;
    long elapsed_ns;
    if (drag_window == None) return;
    while (XCheckTypedEvent(dpy, MotionNotify, e));
    clock_gettime(CLOCK_MONOTONIC, &current_time);
    elapsed_ns = (current_time.tv_sec - last_frame_time.tv_sec) * 1000000000L +
                 (current_time.tv_nsec - last_frame_time.tv_nsec);
    if (elapsed_ns < FPS_NS) return;
    last_frame_time = current_time;
    xdiff = ev->x_root - drag_start.x_root;
    ydiff = ev->y_root - drag_start.y_root;
    if (drag_start.button == Button1) {
        XMoveWindow(dpy, drag_window,
                    drag_attr.x + xdiff,
                    drag_attr.y + ydiff);
    } else if (drag_start.button == Button3) {
        int new_width = drag_attr.width + xdiff;
        int new_height = drag_attr.height + ydiff;
        if (new_width < 100) new_width = 100;
        if (new_height < 100) new_height = 100;
        XResizeWindow(dpy, drag_window, new_width, new_height);
    }
}

static void buttonrelease(XEvent *e) {
    drag_window = None;
}

static void enternotify(XEvent *e) {
    XCrossingEvent *ev = &e->xcrossing;
    if (ev->window != root && ev->mode == NotifyNormal) {
        XSetInputFocus(dpy, ev->window, RevertToPointerRoot, CurrentTime);
        focused_window = ev->window;
    }
}

static void destroynotify(XEvent *e) {
    if (e->xdestroywindow.window == focused_window)
        focused_window = None;
}

static void configurerequest(XEvent *e) {
    XConfigureRequestEvent *ev = &e->xconfigurerequest;
    XWindowChanges wc;
    wc.x = ev->x;
    wc.y = ev->y;
    wc.width = ev->width;
    wc.height = ev->height;
    wc.border_width = BORDER_WIDTH;
    wc.sibling = ev->above;
    wc.stack_mode = ev->detail;
    XConfigureWindow(dpy, ev->window, ev->value_mask, &wc);
}

int main(int argc, char *argv[]) {
    XEvent ev;
    if (argc > 1 && strcmp(argv[1], "-v") == 0) {
        printf("qwm (quartz window manager)\nversion 0.1\n(C) 2025 System44 / Licensed under GPLv3\n", VERSION);
        return 0;
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "cannot open display, is X running?\n");
        return 1;
    }
    root = DefaultRootWindow(dpy);
    XSelectInput(dpy, root,
        SubstructureRedirectMask |
        SubstructureNotifyMask |
        KeyPressMask);
    XGrabButton(dpy, Button1, MOD, root, True,
                ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                GrabModeAsync, GrabModeAsync, None, None);
    XGrabButton(dpy, Button3, MOD, root, True,
                ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
                GrabModeAsync, GrabModeAsync, None, None);
    grabkeys();
    XSync(dpy, False);
    for (;;) {
        XNextEvent(dpy, &ev);
        switch (ev.type) {
        case KeyPress:
            keypress(&ev);
            break;
        case MapRequest:
            manage(ev.xmaprequest.window);
            break;
        case ConfigureRequest:
            configurerequest(&ev);
            break;
        case ButtonPress:
            buttonpress(&ev);
            break;
        case MotionNotify:
            motionnotify(&ev);
            break;
        case ButtonRelease:
            buttonrelease(&ev);
            break;
        case EnterNotify:
            enternotify(&ev);
            break;
        case DestroyNotify:
            destroynotify(&ev);
            break;
        }
    }
}
