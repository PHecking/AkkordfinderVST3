// Fenster unter Linux: spielt eine DAW mit Zeitgeber und Dateideskriptoren sowie einen Dateimanager (Xdnd) nach.
//   xvfb-run test_clap_linux ./Akkordfinder.clap
// Mit -DAKF_VST3 dasselbe fuer das VST3-Plugin: test_vst3_linux .../x86_64-linux/Akkordfinder.so
#include "../src/model.h"
#ifdef AKF_VST3
#include "vst3_als_clap.h"
#endif
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <clap/clap.h>
#include <cairo/cairo-xlib.h>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <functional>
#include <map>
#include <poll.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>
#include <iterator>
#include <X11/keysym.h>
static int bad = 0; static void ck (const char* w, bool ok) { printf ("%s %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; fflush (stdout); }
static Display* d; static Window top, content; static const clap_plugin_t* P;
static int dirty = 0; static bool agree = true, timers = true, fds = true; static uint32_t askW, askH; static std::thread::id mainId; static bool threadOk = true;
static std::map<clap_id, uint32_t> tm; static std::map<int, int> fd; static clap_id nextId = 5;
#define MT threadOk = threadOk && std::this_thread::get_id () == mainId
static const clap_host_state_t hs {[] (const clap_host_t*) { MT; ++dirty; }};
static const clap_host_gui_t hg {[] (const clap_host_t*) {}, [] (const clap_host_t*, uint32_t w, uint32_t h) { MT; askW = w; askH = h; if (agree) { XResizeWindow (d, top, w, h); XResizeWindow (d, content, w, h); XSync (d, False); } return agree; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*, bool) {}};
static const clap_host_timer_support_t ht {[] (const clap_host_t*, uint32_t ms, clap_id* id) { MT; *id = nextId++; tm[*id] = ms; return true; }, [] (const clap_host_t*, clap_id id) { MT; return tm.erase (id) == 1; }};
static const clap_host_posix_fd_support_t hf {[] (const clap_host_t*, int f, clap_posix_fd_flags_t) { MT; fd[f] = 1; return true; }, [] (const clap_host_t*, int, clap_posix_fd_flags_t) { return true; }, [] (const clap_host_t*, int f) { MT; return fd.erase (f) == 1; }};
static const clap_host_t host {CLAP_VERSION_INIT, nullptr, "Testhost", "", "", "1", [] (const clap_host_t*, const char* n) -> const void* { return !strcmp (n, CLAP_EXT_STATE) ? (const void*)&hs : !strcmp (n, CLAP_EXT_GUI) ? (const void*)&hg : timers && !strcmp (n, CLAP_EXT_TIMER_SUPPORT) ? (const void*)&ht : fds && !strcmp (n, CLAP_EXT_POSIX_FD_SUPPORT) ? (const void*)&hf : nullptr; }, [] (const clap_host_t*) {}, [] (const clap_host_t*) {}, [] (const clap_host_t*) {}};
static std::function<void (XEvent&)> onEvent;
static void pump (int ms = 80)
{
	auto* t = (const clap_plugin_timer_support_t*)P->get_extension (P, CLAP_EXT_TIMER_SUPPORT); auto* f = (const clap_plugin_posix_fd_support_t*)P->get_extension (P, CLAP_EXT_POSIX_FD_SUPPORT);
	for (int i = 0; i < ms / 8; ++i) {
		std::vector<pollfd> p; for (auto& x : fd) p.push_back ({x.first, POLLIN, 0}); poll (p.data (), p.size (), 8); for (auto& x : p) if (x.revents && fd.count (x.fd)) f->on_fd (P, x.fd, CLAP_POSIX_FD_READ);
		if (i % 2) { auto c = tm; for (auto& x : c) if (tm.count (x.first)) t->on_timer (P, x.first); }
		while (XPending (d)) { XEvent e; XNextEvent (d, &e); if (onEvent) onEvent (e); }
	}
}
static Window child () { Window r, p, *k = nullptr; unsigned n = 0; XQueryTree (d, content, &r, &p, &k, &n); Window w = n ? k[0] : 0; if (k) XFree (k); return w; }
static Atom A (const char* n) { return XInternAtom (d, n, False); }
static void button (Window w, bool down, int b, int x, int y, unsigned st = 0, int rx = 0, int ry = 0) { XEvent e {}; e.xbutton.type = down ? ButtonPress : ButtonRelease; e.xbutton.display = d; e.xbutton.window = w; e.xbutton.root = DefaultRootWindow (d); e.xbutton.x = x; e.xbutton.y = y; e.xbutton.x_root = rx; e.xbutton.y_root = ry; e.xbutton.button = b; e.xbutton.state = st; e.xbutton.same_screen = True; XSendEvent (d, w, False, down ? ButtonPressMask : ButtonReleaseMask, &e); XSync (d, False); }
static void move (Window w, int x, int y, int rx, int ry) { XEvent e {}; e.xmotion.type = MotionNotify; e.xmotion.display = d; e.xmotion.window = w; e.xmotion.root = DefaultRootWindow (d); e.xmotion.x = x; e.xmotion.y = y; e.xmotion.x_root = rx; e.xmotion.y_root = ry; XSendEvent (d, w, False, PointerMotionMask, &e); XSync (d, False); }
static void click (Window w, int x, int y) { button (w, true, 1, x, y); button (w, false, 1, x, y); pump (60); }
static akf::Bytes save () { akf::Bytes b; clap_ostream_t s {&b, [] (const clap_ostream_t* s, const void* p, uint64_t n) { auto* v = (akf::Bytes*)s->ctx; v->insert (v->end (), (const uint8_t*)p, (const uint8_t*)p + n); return (int64_t)n; }}; ((const clap_plugin_state_t*)P->get_extension (P, CLAP_EXT_STATE))->save (P, &s); return b; }
static void with (const std::function<void (akf::Model&)>& f) { akf::Model m; auto b = save (); m.loadState (b.data (), b.size ()); f (m); }
static bool restore (const akf::Bytes& b) { struct C { const akf::Bytes* b; size_t at; } c {&b, 0}; clap_istream_t s {&c, [] (const clap_istream_t* s, void* p, uint64_t n) { auto* c = (C*)s->ctx; n = std::min<uint64_t> (n, c->b->size () - c->at); if (n) memcpy (p, c->b->data () + c->at, n); c->at += n; return (int64_t)n; }}; return ((const clap_plugin_state_t*)P->get_extension (P, CLAP_EXT_STATE))->load (P, &s); }
static size_t notes () { size_t n = 0; with ([&] (akf::Model& m) { n = m.song ().notes.size (); }); return n; }
static akf::Bytes chords () { akf::Bytes b; with ([&] (akf::Model& m) { b = m.midi (); }); return b; }
static std::string title () { std::string s; with ([&] (akf::Model& m) { s = m.exportName (); }); return s; }
static void shot (const char* f) { XWindowAttributes a; XGetWindowAttributes (d, content, &a); XImage* im = XGetImage (d, content, 0, 0, a.width, a.height, AllPlanes, ZPixmap); auto* s = cairo_image_surface_create_for_data ((unsigned char*)im->data, CAIRO_FORMAT_RGB24, a.width, a.height, im->bytes_per_line); cairo_surface_write_to_png (s, f); cairo_surface_destroy (s); XDestroyImage (im); }
static unsigned long pixel (int x, int y) { XImage* im = XGetImage (d, content, x, y, 1, 1, AllPlanes, ZPixmap); unsigned long v = XGetPixel (im, 0, 0) & 0xffffff; XDestroyImage (im); return v; }
// Hintergrund Anthrazit: oben links 1f232d, unten rechts 131418
static bool verlauf () { auto nah = [] (unsigned long a, unsigned long b) { for (int k = 0; k < 24; k += 8) if (std::abs (int (a >> k & 255) - int (b >> k & 255)) > 1) return false; return true; }; return nah (pixel (1, 1), 0x1f232d) && nah (pixel (838, 455), 0x131418); }
static void send (Window to, const char* what, long a, long b = 0, long c = 0, long e4 = 0, long e5 = 0) { XEvent m {}; m.xclient.type = ClientMessage; m.xclient.window = to; m.xclient.message_type = A (what); m.xclient.format = 32; long l[5] = {a, b, c, e4, e5}; std::copy (l, l + 5, m.xclient.data.l); XSendEvent (d, to, False, NoEventMask, &m); XSync (d, False); }
static void put (const std::string& p, const akf::Bytes& b) { std::ofstream (p, std::ios::binary).write ((const char*)b.data (), b.size ()); }
static akf::Bytes get (const std::string& p) { std::ifstream f (p, std::ios::binary); return akf::Bytes ((std::istreambuf_iterator<char> (f)), {}); }
int main (int argc, char** argv)
{
	mainId = std::this_thread::get_id (); char tmp[] = "/tmp/akf-test-XXXXXX"; const std::string T = mkdtemp (tmp); setenv ("HOME", T.c_str (), 1); unsetenv ("XDG_CONFIG_HOME"); setenv ("TMPDIR", T.c_str (), 1); unsetenv ("XDG_CURRENT_DESKTOP");
	// Nachgebildete Programme: der Dialog gibt aus, was in "antwort" steht, xdg-open schreibt die Adresse mit
	mkdir ((T + "/bin").c_str (), 0755); std::ofstream (T + "/bin/zenity") << "#!/bin/sh\necho \"$@\" > " << T << "/args\nwhile [ ! -f " << T << "/antwort ]; do sleep 0.02; done\ncat " << T << "/antwort\nrm " << T << "/antwort\n"; std::ofstream (T + "/bin/xdg-open") << "#!/bin/sh\necho \"$1\" > " << T << "/url\n"; chmod ((T + "/bin/zenity").c_str (), 0755); chmod ((T + "/bin/xdg-open").c_str (), 0755); const std::string oldPath = getenv ("PATH"); setenv ("PATH", (T + "/bin:" + oldPath).c_str (), 1);
	const char* path = argc > 1 ? argv[1] : "./Akkordfinder.clap"; void* lib = dlopen (path, RTLD_NOW | RTLD_LOCAL); if (!lib) { puts (dlerror ()); return 1; } 
#ifdef AKF_VST3
	const clap_plugin_entry_t* en = vst3::entry (lib); // dieselben Pruefungen fuer das VST3-Plugin
#else
	auto* en = (const clap_plugin_entry_t*)dlsym (lib, "clap_entry");
#endif
	 en->init (path); auto* f = (const clap_plugin_factory_t*)en->get_factory (CLAP_PLUGIN_FACTORY_ID);
	d = XOpenDisplay (nullptr); if (!d) { puts ("kein X-Server"); return 1; } const Window root = DefaultRootWindow (d);
	top = XCreateSimpleWindow (d, root, 40, 30, 840, 470, 0, 0, 0xff00ff); content = XCreateSimpleWindow (d, top, 0, 0, 840, 470, 0, 0, 0xff00ff); XSelectInput (d, content, KeyPressMask | FocusChangeMask); XMapWindow (d, content); XMapWindow (d, top); XSync (d, False);
	P = f->create_plugin (f, &host, "local.akkordfinder"); ck ("init", P->init (P)); auto* g = (const clap_plugin_gui_t*)P->get_extension (P, CLAP_EXT_GUI);
	const char* api; bool fl; uint32_t w = 0, h = 0; ck ("Fenstertyp", g->get_preferred_api (P, &api, &fl) && !strcmp (api, "x11") && !fl && g->is_api_supported (P, "x11", false) && !g->is_api_supported (P, "wayland", false));
	std::vector<akf::OutNote> o; for (int b = 0; b < 8; ++b) for (int p : {48, 52, 55, 59}) o.push_back ({b * 4., b * 4 + 4., p + b % 4 * 2, 90}); const auto mid = akf::writeMidi (akf::Song {}, o, {}, "x", true); const std::string file = T + "/M\xC3\xA4rz & 50%.mid"; put (file, mid);
	clap_window_t win {}; win.api = "x11"; win.x11 = content;
	ck ("create", g->create (P, "x11", false)); ck ("Skalierung 150 %", g->set_scale (P, 1.5) && g->get_size (P, &w, &h) && w == 1260 && h == 705); g->set_scale (P, 1); ck ("Groesse", g->get_size (P, &w, &h) && w == 840 && h == 470);
	{ clap_window_t no = win; no.x11 = 0x1ffffff; ck ("ungueltiges Elternfenster", !g->set_parent (P, &no) && tm.empty () && fd.empty ()); }
	ck ("set_parent", g->set_parent (P, &win)); pump (); Window c = child (); ck ("Kindfenster, Zeitgeber, Deskriptor", c && tm.size () == 1 && fd.size () == 1); shot ("/tmp/lx0.png"); ck ("gezeichnet", verlauf ());
	// Datei hineinziehen: der Test spielt den Dateimanager
	Window src = XCreateSimpleWindow (d, root, 0, 700, 10, 10, 0, 0, 0); std::string data; Atom offered = A ("text/uri-list"); int status = -1, finished = -1; bool incr = false; size_t sent = 0; Window rq = 0; Atom rp = 0;
	onEvent = [&] (XEvent& e) {
		if (e.type == ClientMessage && e.xclient.message_type == A ("XdndStatus")) status = (int)(e.xclient.data.l[1] & 1) * (e.xclient.data.l[4] == (long)A ("XdndActionCopy") ? 1 : 2);
		if (e.type == ClientMessage && e.xclient.message_type == A ("XdndFinished")) finished = (int)(e.xclient.data.l[1] & 1);
		if (e.type == SelectionRequest) { auto& r = e.xselectionrequest; if (incr) { long n = (long)data.size (); XSelectInput (d, r.requestor, PropertyChangeMask); XChangeProperty (d, r.requestor, r.property, A ("INCR"), 32, PropModeReplace, (unsigned char*)&n, 1); rq = r.requestor; rp = r.property; sent = 0; } else XChangeProperty (d, r.requestor, r.property, r.target, 8, PropModeReplace, (const unsigned char*)data.data (), (int)data.size ()); XEvent s {}; s.xselection.type = SelectionNotify; s.xselection.requestor = r.requestor; s.xselection.selection = r.selection; s.xselection.target = r.target; s.xselection.property = r.property; s.xselection.time = r.time; XSendEvent (d, r.requestor, False, 0, &s); }
		if (e.type == PropertyNotify && incr && e.xproperty.window == rq && e.xproperty.atom == rp && e.xproperty.state == PropertyDelete) { size_t n = std::min<size_t> (100, data.size () - sent); XChangeProperty (d, rq, rp, offered, 8, PropModeReplace, (const unsigned char*)data.data () + sent, (int)n); sent += n; if (!n) { XSelectInput (d, rq, 0); incr = false; } }
	};
	auto drop = [&] (Atom type, bool release = true) { status = finished = -1; offered = type; XSetSelectionOwner (d, A ("XdndSelection"), src, CurrentTime); send (c, "XdndEnter", src, 5l << 24, type); send (c, "XdndPosition", src, 0, 300l << 16 | 200, CurrentTime, A ("XdndActionMove")); pump (60); if (release) { send (c, "XdndDrop", src, 0, CurrentTime); pump (200); } else { send (c, "XdndLeave", src); pump (40); } };
	data = "file:///gibt/es/nicht.mid\r\n"; drop (A ("text/uri-list")); ck ("fehlende Datei abgelehnt", status == 1 && finished == 0 && notes () == 0);
	data = "# Kommentar\r\nfile://localhost" + T + "/M%C3%A4rz%20%26%2050%25.mid\r\n"; dirty = 0; drop (A ("text/uri-list")); ck ("Datei hineingezogen", status == 1 && finished == 1 && notes () == 32 && dirty > 0); ck ("Name mit Umlaut", title ().find ("M\xC3\xA4rz & 50%") == 0); shot ("/tmp/lx1.png");
	drop (A ("text/plain")); ck ("anderer Inhalt abgelehnt", status == 0 && notes () == 32); drop (A ("text/uri-list"), false); ck ("Abbruch ohne Wirkung", status == 1 && finished == -1);
	click (c, 680, 28); ck ("Loeschen", notes () == 0); data.assign (mid.begin (), mid.end ()); incr = true; drop (A ("audio/midi")); pump (200); ck ("MIDI-Rohdaten in Teilen", finished == 1 && notes () == 32);
	// Groesse
	ck ("set_size", g->set_size (P, 1200, 700)); XResizeWindow (d, top, 1200, 700); XResizeWindow (d, content, 1200, 700); pump (); XWindowAttributes a; XGetWindowAttributes (d, c, &a); ck ("Fenster folgt", a.width == 1200 && a.height == 700); shot ("/tmp/lx2.png"); { const double s = 1200 / 840.; const int x = (int)(680 * s), y = (int)(28 * s); click (c, x, y); ck ("Klick trifft bei anderer Groesse", notes () == 0); click (c, x, y); ck ("Wiederherstellen", notes () == 32); }
	button (c, true, 1, 1196, 696, 0, 1236, 726); move (c, 1096, 646, 1136, 676); button (c, false, 1, 1096, 646, 0, 1136, 676); pump (); XGetWindowAttributes (d, c, &a); ck ("Eckgriff ueber den Host", askW == 1100 && askH == 650 && a.width == 1100); agree = false; button (c, true, 1, 1096, 646, 0, 0, 0); move (c, 1146, 666, 50, 20); button (c, false, 1, 1146, 666, 0, 50, 20); pump (); XGetWindowAttributes (d, c, &a); ck ("Host lehnt ab", askW == 1150 && a.width == 1100); agree = true; g->set_size (P, 840, 470); XResizeWindow (d, top, 840, 470); XResizeWindow (d, content, 840, 470); pump ();
	w = h = 10; ck ("adjust_size", g->adjust_size (P, &w, &h) && w >= 400 && h >= 200);
	// Zeichnen haengt nicht vom Deskriptor ab, Zoom und Rad ohne Fehler
	button (c, true, 4, 300, 200, ControlMask); button (c, true, 5, 300, 200); button (c, true, 7, 300, 200); button (c, false, 2, 300, 200); pump ();
	// Tastatur: nur bei offenem Editor beim Plugin, sonst bei der DAW
	Window foc; int rv; XSetInputFocus (d, content, RevertToParent, CurrentTime); XSync (d, False); click (c, 120, 270); XGetInputFocus (d, &foc, &rv); ck ("Editor holt die Tastatur", foc == c); shot ("/tmp/lx3.png");
	{ int got = 0; auto old = onEvent; onEvent = [&] (XEvent& e) { if (e.type == KeyPress && e.xkey.window == content) ++got; }; auto key = [&] (KeySym k) { XEvent e {}; e.xkey.type = KeyPress; e.xkey.display = d; e.xkey.window = c; e.xkey.root = root; e.xkey.keycode = XKeysymToKeycode (d, k); e.xkey.same_screen = True; XSendEvent (d, c, False, KeyPressMask, &e); XSync (d, False); pump (50); }; key (XK_Right); ck ("Pfeiltaste bleibt", got == 0); key (XK_space); ck ("Leertaste geht an die DAW", got == 1); onEvent = old; }
	// Dialoge
	auto answer = [&] (const std::string& s) { { std::ofstream (T + "/tmp-a") << s << "\n"; } rename ((T + "/tmp-a").c_str (), (T + "/antwort").c_str ()); pump (300); }; auto args = [&] { auto b = get (T + "/args"); return std::string (b.begin (), b.end ()); };
	click (c, 680, 28); ck ("leer", notes () == 0); click (c, 780, 28); pump (100); ck ("Dialog offen, Plugin bedienbar", args ().find ("--file-selection") == 0 && args ().find ("--save") == std::string::npos); click (c, 680, 28); ck ("waehrenddessen klickbar", notes () == 32); click (c, 680, 28); answer (file); ck ("Datei geoeffnet", notes () == 32);
	click (c, 780, 28); answer (""); ck ("Abbrechen", notes () == 32);
	const int saveY = 470 - 158 + 85; click (c, 700, saveY); pump (60); ck ("Sichern-Dialog", args ().find ("--save") != std::string::npos && args ().find ("Akkorde.mid") != std::string::npos); answer (T + "/raus"); ck ("Datei gesichert, Endung ergaenzt", get (T + "/raus.mid") == chords () && chords ().size () > 200);
	put (T + "/raus.mid", {1}); click (c, 700, saveY); answer (T + "/raus"); ck ("nichts ungefragt ueberschrieben", get (T + "/raus.mid").size () == 1);
	click (c, 550, 28); shot ("/tmp/lx4.png"); click (c, 170, 247); ck ("Standard gespeichert", !access ((T + "/.config/Akkordfinder/Standard.akkordfinder").c_str (), F_OK)); click (c, 740, 247); pump (300); { auto b = get (T + "/url"); ck ("Update-Link", std::string (b.begin (), b.end ()) == "https://github.com/PHecking/AkkordfinderVST3\n"); }
	click (c, 410, 247); answer (T + "/e.akkordfinder"); ck ("Einstellungen gespeichert", get (T + "/e.akkordfinder").size () > 20); dirty = 0; click (c, 540, 247); answer (T + "/e.akkordfinder"); ck ("Einstellungen geladen", dirty > 0); setenv ("PATH", "/nirgends", 1); click (c, 540, 247); shot ("/tmp/lx5.png"); setenv ("PATH", (T + "/bin:" + oldPath).c_str (), 1); click (c, 550, 28);
	// Herausziehen: der Test spielt das Projektfenster der DAW (mit Fensterrahmen eines Fenstermanagers)
	Window frame = XCreateSimpleWindow (d, root, 900, 100, 300, 300, 0, 0, 0xffffff), tgt = XCreateSimpleWindow (d, frame, 5, 20, 290, 270, 0, 0, 0xffffff); unsigned long v5 = 5; XChangeProperty (d, tgt, A ("XdndAware"), XA_ATOM, 32, PropModeReplace, (unsigned char*)&v5, 1); XChangeProperty (d, top, A ("XdndAware"), XA_ATOM, 32, PropModeReplace, (unsigned char*)&v5, 1); XMapWindow (d, tgt); XMapWindow (d, frame); XSync (d, False);
	int enter = 0, pos = 0, leave = 0, other = 0; std::string got; bool take = true; Window from = 0;
	onEvent = [&] (XEvent& e) { if (e.type == ClientMessage) { auto& m = e.xclient; if (m.window != tgt) { ++other; return; } from = m.data.l[0]; if (m.message_type == A ("XdndEnter")) enter += (m.data.l[1] >> 24) == 5 && m.data.l[2] == (long)A ("text/uri-list"); if (m.message_type == A ("XdndLeave")) ++leave; if (m.message_type == A ("XdndPosition")) { ++pos; send (from, "XdndStatus", tgt, take, 0, 0, take ? A ("XdndActionCopy") : 0); } if (m.message_type == A ("XdndDrop")) XConvertSelection (d, A ("XdndSelection"), A ("text/uri-list"), A ("X"), tgt, m.data.l[2]); }
		if (e.type == SelectionNotify && e.xselection.property) { Atom t; int fm; unsigned long n, l; unsigned char* p; XGetWindowProperty (d, tgt, A ("X"), 0, 9999, True, AnyPropertyType, &t, &fm, &n, &l, &p); got.assign ((char*)p, n); XFree (p); send (from, "XdndFinished", tgt, 1, A ("XdndActionCopy")); } };
	auto dragOut = [&] (int tx, int ty, bool esc = false) { XWarpPointer (d, 0, root, 0, 0, 0, 0, 40 + 700, 30 + 330); pump (30); button (c, true, 1, 700, 330); move (c, 712, 334, 752, 364); pump (60); for (int i = 1; i <= 6; ++i) { XWarpPointer (d, 0, root, 0, 0, 0, 0, 740 + (tx - 740) * i / 6, 360 + (ty - 360) * i / 6); pump (30); } if (esc) { XEvent e {}; e.xkey.type = KeyPress; e.xkey.display = d; e.xkey.window = c; e.xkey.root = root; e.xkey.keycode = XKeysymToKeycode (d, XK_Escape); XSendEvent (d, c, False, KeyPressMask, &e); pump (40); } button (c, false, 1, 0, 0); pump (200); };
	dragOut (1050, 250); ck ("Enter und Position", enter == 1 && pos >= 1 && other == 0); std::string p; { if (got.compare (0, 7, "file://") == 0) for (size_t i = 7; i < got.size () && got[i] != '\r'; ++i) if (got[i] == '%') { p += (char)strtol (got.substr (i + 1, 2).c_str (), nullptr, 16); i += 2; } else p += got[i]; ck ("Akkorde herausgezogen", get (p) == chords ()); struct stat sb {}; stat (p.substr (0, p.rfind ('/')).c_str (), &sb); ck ("Ordner nur fuer den Benutzer", (sb.st_mode & 077) == 0); ck ("Dateiname", p.substr (p.rfind ('/') + 1) == title ()); }
	got.clear (); take = false; dragOut (1050, 250); ck ("Ziel lehnt ab", got.empty () && leave >= 1); take = true; got.clear (); dragOut (1050, 250, true); ck ("Esc bricht ab", got.empty ()); enter = 0; dragOut (400, 200); ck ("nicht auf sich selbst", enter == 0 && other == 0); got.clear (); dragOut (1050, 250); ck ("danach erneut moeglich", !got.empty ()); ck ("Zeiger wieder frei", XGrabPointer (d, root, False, 0, GrabModeAsync, GrabModeAsync, 0, 0, CurrentTime) == GrabSuccess); XUngrabPointer (d, CurrentTime);
	// Abbau
	const auto st = save (); click (c, 780, 28); pump (40); g->destroy (P); XSync (d, False); ck ("Abbau trotz offenem Dialog", !child () && tm.empty () && fd.empty ());
	fds = false; const clap_plugin_t* q = f->create_plugin (f, &host, "local.akkordfinder.midi"); q->init (q); std::swap (P, q); restore (st); ck ("ohne Deskriptoren", g->create (P, "x11", false) && g->set_parent (P, &win)); pump (); ck ("zeichnet", verlauf ()); dirty = 0; click (child (), 680, 28); ck ("bedienbar", dirty > 0 && notes () == 0);
	XDestroyWindow (d, content); XSync (d, False); pump (); click (top, 1, 1); P->destroy (P); ck ("Host zerstoert sein Fenster zuerst", tm.empty ()); P = q; fds = true;
	content = XCreateSimpleWindow (d, top, 0, 0, 840, 470, 0, 0, 0xff00ff); XMapWindow (d, content); XSync (d, False); win.x11 = content; bool all = true; for (int i = 0; i < 40; ++i) { all = all && g->create (P, "x11", false) && g->set_parent (P, &win); pump (16); g->destroy (P); } ck ("40-mal geoeffnet", all && tm.empty () && fd.empty ());
	timers = false; q = f->create_plugin (f, &host, "local.akkordfinder"); q->init (q); std::swap (P, q); ck ("ohne Zeitgeber sauber abgelehnt", g->create (P, "x11", false) && !g->set_parent (P, &win)); P->destroy (P); P = q; P->destroy (P); ck ("nur Hauptthread", threadOk);
	en->deinit (); XCloseDisplay (d); dlclose (lib); if (T.compare (0, 14, "/tmp/akf-test-") == 0 && system (("rm -r '" + T + "'").c_str ())) {}
	printf ("%s\n", bad ? "FEHLER" : "alles bestanden"); return bad;
}
