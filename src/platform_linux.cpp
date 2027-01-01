// Linux-Oberflaeche: X11-Kindfenster, Cairo, Xdnd-Drag & Drop in beide Richtungen, Dateidialoge ueber zenity oder kdialog.
// Alles laeuft im Hauptthread der DAW: ihr IRunLoop meldet Ereignisse der X-Verbindung und ruft den Zeitgeber auf.
#include "platform.h"
#include "ui.h"
#include "version.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/cursorfont.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#undef None   // X11-Makros, stoeren Action::None
#undef Status // und die Aufzaehlung der Atome

extern char** environ;

namespace akf {
namespace {

using namespace Steinberg;
constexpr Atom kNoAtom = 0;
constexpr size_t kMaxFile = 32u << 20;

double seconds () { return std::chrono::duration<double> (std::chrono::steady_clock::now ().time_since_epoch ()).count (); }

// Ohne eigene Behandlung beendet Xlib bei einem Fehler das ganze Programm, also die DAW. Fehler auf unserer
// Verbindung (z. B. Fenster schon vom Host zerstoert) werden hier ignoriert, fremde weitergereicht.
class XGuard {
public:
	explicit XGuard (Display* d) : d_ (d) { if (depth_++ == 0) { ours_ = d; prev_ = XSetErrorHandler (handler); } }
	~XGuard () { if (d_) XSync (d_, False); if (--depth_ == 0) { XSetErrorHandler (prev_); ours_ = nullptr; } }
	XGuard (const XGuard&) = delete;
private:
	static int handler (Display* d, XErrorEvent* e) { return d == ours_ || !prev_ ? 0 : prev_ (d, e); }
	Display* d_;
	static inline int depth_ = 0;
	static inline Display* ours_ = nullptr;
	static inline XErrorHandler prev_ = nullptr;
};

// --- Zeichnen ----------------------------------------------------------------
std::string valid (const std::string& s) // ungueltiges UTF-8 wuerde Cairo fuer das ganze Bild anhalten
{
	std::string o;
	for (size_t i = 0; i < s.size ();) {
		const uint8_t c = (uint8_t)s[i];
		const size_t n = c < 0x80 ? 1 : c >= 0xc2 && c < 0xe0 ? 2 : c >= 0xe0 && c < 0xf0 ? 3 : c >= 0xf0 && c < 0xf5 ? 4 : 0;
		bool ok = n && i + n <= s.size () && c;
		uint32_t v = n == 1 ? c : n == 2 ? c & 31 : n == 3 ? c & 15 : c & 7;
		for (size_t k = 1; ok && k < n; ++k) { const uint8_t d = (uint8_t)s[i + k]; ok = (d & 0xc0) == 0x80; v = v << 6 | (d & 63); }
		ok = ok && !(n == 3 && (v < 0x800 || (v >= 0xd800 && v < 0xe000))) && !(n == 4 && (v < 0x10000 || v > 0x10ffff));
		if (ok) { o.append (s, i, n); i += n; } else { o += '?'; ++i; }
	}
	return o;
}

struct Backdrop { // fertig gezeichneter Hintergrund, Farbverlaeufe sind sonst der teuerste Teil des Bildes
	cairo_surface_t* s = nullptr; std::string key;
	void clear () { if (s) cairo_surface_destroy (s); s = nullptr; }
};

struct CairoCanvas final : Canvas {
	cairo_t* c;
	Backdrop* back;
	explicit CairoCanvas (cairo_t* x, Backdrop* b = nullptr) : c (x), back (b) {}
	void layer (double w, double h, const std::string& key, const std::function<void (Canvas&)>& paint) override
	{
		if (!back) { paint (*this); return; }
		if (!back->s || back->key != key) {
			back->clear (); back->key = key;
			back->s = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, (int)std::ceil (w * pixel - .01), (int)std::ceil (h * pixel - .01));
			cairo_t* t = cairo_create (back->s);
			cairo_scale (t, pixel, pixel);
			{ CairoCanvas k (t); k.pixel = pixel; paint (k); }
			cairo_destroy (t);
		}
		cairo_save (c); cairo_identity_matrix (c);
		cairo_set_source_surface (c, back->s, 0, 0); cairo_paint (c);
		cairo_restore (c);
	}
	void col (uint32_t v) { cairo_set_source_rgba (c, (v >> 24) / 255., (v >> 16 & 255) / 255., (v >> 8 & 255) / 255., (v & 255) / 255.); }
	void path (Rect r, double q)
	{
		q = std::max (0.0, std::min ({q, r.w / 2, r.h / 2}));
		cairo_new_path (c);
		if (q <= 0) { cairo_rectangle (c, r.x, r.y, r.w, r.h); return; }
		cairo_arc (c, r.x + r.w - q, r.y + q, q, -M_PI / 2, 0);
		cairo_arc (c, r.x + r.w - q, r.y + r.h - q, q, 0, M_PI / 2);
		cairo_arc (c, r.x + q, r.y + r.h - q, q, M_PI / 2, M_PI);
		cairo_arc (c, r.x + q, r.y + q, q, M_PI, M_PI * 1.5);
		cairo_close_path (c);
	}
	void fill (Rect r, uint32_t v, double q) override { if (r.w <= 0 || r.h <= 0) return; col (v); path (r, q); cairo_fill (c); }
	void stroke (Rect r, uint32_t v, double q, double w, bool dashed) override
	{
		if (r.w <= 0 || r.h <= 0) return;
		const double d[2] = {6, 5};
		col (v); path (r, q); cairo_set_line_width (c, w); cairo_set_dash (c, d, dashed ? 2 : 0, 0); cairo_stroke (c); cairo_set_dash (c, d, 0, 0);
	}
	void line (double x0, double y0, double x1, double y1, uint32_t v, double w) override { col (v); cairo_set_line_width (c, w); cairo_move_to (c, x0, y0); cairo_line_to (c, x1, y1); cairo_stroke (c); }
	void circle (double x, double y, double r, uint32_t v) override { col (v); cairo_new_path (c); cairo_arc (c, x, y, r, 0, 2 * M_PI); cairo_fill (c); }
	void font (double size, bool bold)
	{
		cairo_select_font_face (c, "Helvetica", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL); // Fontconfig waehlt die Entsprechung des Systems
		cairo_set_font_size (c, size);
	}
	void text (const std::string& s, double x, double y, double size, bool bold, uint32_t v) override
	{
		if (s.empty ()) return;
		font (size, bold); col (v);
		cairo_move_to (c, x, y + size * .95); // die Oberflaeche rechnet mit einer Zeilenhoehe von 1,2 x Schriftgroesse
		cairo_show_text (c, valid (s).c_str ());
	}
	double textWidth (const std::string& s, double size, bool bold) override
	{
		if (s.empty ()) return 0;
		font (size, bold);
		cairo_text_extents_t e;
		cairo_text_extents (c, valid (s).c_str (), &e);
		return e.x_advance;
	}
	void fillOutline (const Outline& o, uint32_t v) override
	{
		col (v); cairo_new_path (c);
		auto p = o.pts.begin ();
		for (char k : o.ops) {
			if (k == 'M') { cairo_move_to (c, p->first, p->second); ++p; }
			else if (k == 'L') { cairo_line_to (c, p->first, p->second); ++p; }
			else if (k == 'C') { cairo_curve_to (c, p[0].first, p[0].second, p[1].first, p[1].second, p[2].first, p[2].second); p += 3; }
			else cairo_close_path (c);
		}
		cairo_fill (c);
	}
	void gradient (Rect r, uint32_t a, uint32_t b, double q) override
	{
		if (r.w <= 0 || r.h <= 0) return;
		// Ecke zu Ecke; die Farblinien stehen senkrecht auf der Diagonalen wie bei Core Graphics
		cairo_pattern_t* g = cairo_pattern_create_linear (r.x, r.y, r.x + r.w, r.y + r.h);
		for (int i = 0; i < 2; ++i) { const uint32_t v = i ? b : a; cairo_pattern_add_color_stop_rgba (g, i, (v >> 24) / 255., (v >> 16 & 255) / 255., (v >> 8 & 255) / 255., (v & 255) / 255.); }
		cairo_set_source (c, g); path (r, q); cairo_fill (c);
		cairo_pattern_destroy (g);
	}
	void pushClip (Rect r) override { cairo_save (c); cairo_new_path (c); cairo_rectangle (c, r.x, r.y, std::max (0.0, r.w), std::max (0.0, r.h)); cairo_clip (c); }
	void popClip () override { cairo_restore (c); }
};

// --- Dateien -----------------------------------------------------------------
std::string stem (const std::string& p)
{
	const size_t a = p.find_last_of ('/') + 1, b = p.find_last_of ('.'); // npos + 1 = 0
	return p.substr (a, b == std::string::npos || b <= a ? std::string::npos : b - a);
}
bool readFile (const std::string& p, Bytes& out)
{
	struct stat st {};
	if (stat (p.c_str (), &st) || !S_ISREG (st.st_mode) || st.st_size < 14 || (size_t)st.st_size > kMaxFile) return false;
	FILE* f = fopen (p.c_str (), "rbe");
	if (!f) return false;
	out.resize ((size_t)st.st_size);
	const bool ok = fread (out.data (), 1, out.size (), f) == out.size ();
	fclose (f);
	return ok;
}
bool writeFile (const std::string& p, const Bytes& b)
{
	FILE* f = fopen (p.c_str (), "wbe");
	if (!f) return false;
	const bool ok = fwrite (b.data (), 1, b.size (), f) == b.size ();
	return fclose (f) == 0 && ok;
}
std::string tempFile (const std::string& name) // eigener Ordner je Vorgang (nur fuer den Benutzer lesbar): die DAW darf auch verzoegert lesen
{
	const char* t = getenv ("TMPDIR");
	std::string d = std::string (t && *t == '/' ? t : "/tmp") + "/akkordfinder-XXXXXX";
	return mkdtemp (&d[0]) ? d + "/" + name : std::string ();
}
std::string toUri (const std::string& p)
{
	std::string u = "file://";
	for (unsigned char c : p) {
		if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr ("/-._~", c)) { u += (char)c; continue; }
		char b[4]; snprintf (b, sizeof b, "%%%02X", c); u += b;
	}
	return u;
}
std::string fromUri (const std::string& u) // leer, wenn es keine lokale Datei ist
{
	if (u.compare (0, 5, "file:")) return {};
	size_t i = 5;
	if (!u.compare (i, 2, "//")) i = u.find ('/', i + 2); // Rechnername ueberspringen
	if (i == std::string::npos) return {};
	std::string p;
	for (; i < u.size (); ++i) {
		const auto hex = [] (char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
		if (u[i] == '%' && i + 2 < u.size () && hex (u[i + 1]) >= 0 && hex (u[i + 2]) >= 0) { p += (char)(hex (u[i + 1]) * 16 + hex (u[i + 2])); i += 2; }
		else p += u[i];
	}
	return p.find ('\0') == std::string::npos ? p : std::string ();
}

// --- Fremde Programme -----------------------------------------------------------
pid_t spawn (const std::vector<std::string>& args, int* out) // ohne Shell; out erhaelt die Standardausgabe
{
	int p[2] = {-1, -1};
	if (out && pipe2 (p, O_CLOEXEC)) return -1;
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init (&fa);
	posix_spawn_file_actions_addopen (&fa, 0, "/dev/null", O_RDONLY, 0);
	if (out) posix_spawn_file_actions_adddup2 (&fa, p[1], 1); else posix_spawn_file_actions_addopen (&fa, 1, "/dev/null", O_WRONLY, 0);
	posix_spawn_file_actions_addopen (&fa, 2, "/dev/null", O_WRONLY, 0);
	std::vector<char*> av;
	for (auto& a : args) av.push_back (const_cast<char*> (a.c_str ()));
	av.push_back (nullptr);
	pid_t pid = -1;
	const int e = posix_spawnp (&pid, av[0], &fa, nullptr, av.data (), environ);
	posix_spawn_file_actions_destroy (&fa);
	if (out) { close (p[1]); if (e) close (p[0]); else { fcntl (p[0], F_SETFL, O_NONBLOCK); *out = p[0]; } }
	return e ? -1 : pid;
}

struct Dialog { // laeuft als eigener Prozess, die DAW bleibt bedienbar
	Action what = Action::None;
	pid_t pid = -1;
	int fd = -1;
	std::string text;

	bool start (Action a, bool save, const std::string& title, const std::string& name, const std::string& label, const std::string& pattern)
	{
		if (pid > 0) return true; // einer ist schon offen
		std::vector<std::string> z {"zenity", "--file-selection", "--title=" + title, "--file-filter=" + label + " | " + pattern, "--file-filter=* | *"};
		if (save) { z.push_back ("--save"); z.push_back ("--confirm-overwrite"); z.push_back ("--filename=" + name); }
		const char* home = getenv ("HOME");
		const std::string dir = home && *home ? home : "/";
		std::vector<std::string> k {"kdialog", "--title", title, save ? "--getsavefilename" : "--getopenfilename", save ? dir + "/" + name : dir, pattern + "|" + label};
		const char* desk = getenv ("XDG_CURRENT_DESKTOP");
		const bool kde = desk && strstr (desk, "KDE");
		pid = spawn (kde ? k : z, &fd);
		if (pid < 0) pid = spawn (kde ? z : k, &fd);
		what = a; text.clear ();
		return pid > 0;
	}
	bool poll (std::string& path) // true, sobald der Dialog geschlossen ist; path leer = abgebrochen
	{
		if (pid <= 0) return false;
		char b[4096];
		for (;;) {
			const ssize_t n = read (fd, b, sizeof b);
			if (n > 0) { if (text.size () < 65536) text.append (b, (size_t)n); continue; }
			if (n < 0 && errno == EINTR) continue;
			if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return false;
			break;
		}
		close (fd); fd = -1;
		int st = 0;
		pid_t r;
		do r = waitpid (pid, &st, 0); while (r < 0 && errno == EINTR); // die Ausgabe ist zu, das Ende steht unmittelbar bevor
		pid = -1;
		while (!text.empty () && (text.back () == '\n' || text.back () == '\r')) text.pop_back ();
		path = text.size () && text[0] == '/' && (r < 0 || (WIFEXITED (st) && WEXITSTATUS (st) == 0)) ? text : std::string ();
		return true;
	}
	~Dialog ()
	{
		if (pid <= 0) return;
		kill (pid, SIGKILL);
		close (fd);
		while (waitpid (pid, nullptr, 0) < 0 && errno == EINTR) {}
	}
};

void openUrl (const char* url)
{
	// Die Shell startet xdg-open im Hintergrund und endet sofort, so bleibt kein Prozess an der DAW haengen
	const pid_t p = spawn ({"/bin/sh", "-c", "xdg-open \"$1\" &", "sh", url}, nullptr);
	if (p > 0) while (waitpid (p, nullptr, 0) < 0 && errno == EINTR) {}
}

// --- Fenster --------------------------------------------------------------------
class LinuxPlugView : public CPluginView, public IPlugViewContentScaleSupport, public Linux::IEventHandler, public Linux::ITimerHandler {
public:
	LinuxPlugView (std::shared_ptr<Model> m, std::function<void ()> ch) : model_ (std::move (m)), changed_ (std::move (ch)), ui_ (*model_) { apply (px (model_->viewW), px (model_->viewH)); }
	~LinuxPlugView () override { detach (); }

	tresult PLUGIN_API isPlatformTypeSupported (FIDString t) SMTG_OVERRIDE { return t && !strcmp (t, kPlatformTypeX11EmbedWindowID) ? kResultTrue : kResultFalse; }
	tresult PLUGIN_API canResize () SMTG_OVERRIDE { return kResultTrue; }
	tresult PLUGIN_API checkSizeConstraint (ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return kInvalidArgument;
		int w = r->getWidth (), h = r->getHeight ();
		clamp (w, h);
		r->right = r->left + w; r->bottom = r->top + h;
		return kResultTrue;
	}
	tresult PLUGIN_API onSize (ViewRect* r) SMTG_OVERRIDE { if (!r) return kInvalidArgument; apply (r->getWidth (), r->getHeight ()); return kResultTrue; }
	tresult PLUGIN_API setContentScaleFactor (ScaleFactor f) SMTG_OVERRIDE
	{
		if (!(f >= .5f && f <= 8.f)) return kInvalidArgument;
		if (std::fabs (f - factor_) < 1e-3) return kResultTrue;
		const int w = model_->viewW, h = model_->viewH;
		factor_ = f;
		if (win_ && plugFrame) requestSize (px (w), px (h)); else apply (px (w), px (h));
		return kResultTrue;
	}
	tresult PLUGIN_API attached (void* parent, FIDString type) SMTG_OVERRIDE
	{
		if (!parent || d_ || isPlatformTypeSupported (type) != kResultTrue) return kResultFalse;
		loop_ = nullptr;
		if (!plugFrame || plugFrame->queryInterface (Linux::IRunLoop::iid, (void**)&loop_) != kResultTrue || !loop_) return kResultFalse;
		d_ = XOpenDisplay (nullptr);
		if (!d_ || !open ((Window)(uintptr_t)parent)) { detach (); return kResultFalse; }
		if (loop_->registerTimer (this, 1000 / Ui::kFps) != kResultTrue) { detach (); return kResultFalse; }
		loop_->registerEventHandler (this, ConnectionNumber (d_)); // nur schneller; der Zeitgeber allein genuegt
		return CPluginView::attached (parent, type);
	}
	tresult PLUGIN_API removed () SMTG_OVERRIDE { detach (); return CPluginView::removed (); }
	void PLUGIN_API onFDIsSet (Linux::FileDescriptor) SMTG_OVERRIDE { pump (); }
	void PLUGIN_API onTimer () SMTG_OVERRIDE { tick (); }

	OBJ_METHODS (LinuxPlugView, CPluginView)
	DEFINE_INTERFACES
		DEF_INTERFACE (IPlugViewContentScaleSupport)
		DEF_INTERFACE (Linux::IEventHandler)
		DEF_INTERFACE (Linux::ITimerHandler)
	END_DEFINE_INTERFACES (CPluginView)
	REFCOUNT_METHODS (CPluginView)

private:
	std::shared_ptr<Model> model_;
	std::function<void ()> changed_;
	Ui ui_;
	double factor_ = 1; // Anzeigeskalierung; gespeichert wird immer die logische Groesse
	Linux::IRunLoop* loop_ = nullptr;
	Display* d_ = nullptr;
	Window win_ = 0, parent_ = 0;
	cairo_surface_t *image_ = nullptr, *screen_ = nullptr;
	Cursor cursors_[4] = {}; int cursor_ = 0;
	bool dirty_ = true, focus_ = false, held_ = false, resizing_ = false;
	int x0_ = 0, y0_ = 0, w0_ = 0, h0_ = 0;
	Dialog dialog_;

	enum { Aware, Proxy, Enter, Position, Status, Leave, Drop, Finished, Selection, ActionCopy, TypeList, UriList, Midi, MidiX, Transfer, Incr, EmbedInfo, NumAtoms };
	Atom a_[NumAtoms] = {};
	// Ziehen in das Plugin
	Window src_ = 0; int srcVersion_ = 0; Atom offer_ = 0; bool incr_ = false; Bytes in_;
	// Ziehen aus dem Plugin
	struct Target { Window win = 0, dest = 0; int version = 0; };
	bool drag_ = false, accepted_ = false, waiting_ = false, moved_ = false, dropped_ = false;
	Target to_; std::string uri_; Time time_ = CurrentTime; double dropAt_ = 0; int rootX_ = 0, rootY_ = 0;

	int px (int v) const { return (int)std::lround (v * factor_); }
	void clamp (int& w, int& h) const
	{
		int a = (int)std::lround (w / factor_), b = (int)std::lround (h / factor_), a0 = a, b0 = b;
		Ui::clampSize (a, b);
		if (a != a0) w = px (a);
		if (b != b0) h = px (b);
	}
	void apply (int w, int h)
	{
		clamp (w, h);
		rect = ViewRect (0, 0, w, h);
		model_->viewW = (int)std::lround (w / factor_); model_->viewH = (int)std::lround (h / factor_);
		ui_.setSize (w, h);
		dirty_ = true;
		if (!win_) return;
		XGuard g (d_);
		XResizeWindow (d_, win_, (unsigned)w, (unsigned)h);
		if (screen_) cairo_xlib_surface_set_size (screen_, w, h);
	}
	void requestSize (int w, int h)
	{
		clamp (w, h);
		ViewRect r (0, 0, w, h);
		if (plugFrame && (w != rect.getWidth () || h != rect.getHeight ())) plugFrame->resizeView (this, &r);
	}

	bool open (Window parent)
	{
		XGuard g (d_);
		static const char* const names[NumAtoms] = {"XdndAware", "XdndProxy", "XdndEnter", "XdndPosition", "XdndStatus", "XdndLeave", "XdndDrop", "XdndFinished", "XdndSelection", "XdndActionCopy",
			"XdndTypeList", "text/uri-list", "audio/midi", "audio/x-midi", "AKKORDFINDER_DROP", "INCR", "_XEMBED_INFO"};
		if (!XInternAtoms (d_, const_cast<char**> (names), NumAtoms, False, a_)) return false;
		XWindowAttributes wa {};
		if (!XGetWindowAttributes (d_, parent, &wa)) return false; // Fenster gehoert zu keinem oder einem anderen X-Server
		parent_ = parent;
		XSetWindowAttributes at {};
		at.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | LeaveWindowMask | KeyPressMask | FocusChangeMask | StructureNotifyMask | PropertyChangeMask;
		at.background_pixmap = 0; // kein Hintergrund: verhindert Flackern
		win_ = XCreateWindow (d_, parent, 0, 0, (unsigned)rect.getWidth (), (unsigned)rect.getHeight (), 0, CopyFromParent, InputOutput, CopyFromParent, CWEventMask | CWBackPixmap, &at);
		XSync (d_, False);
		if (!win_ || !XGetWindowAttributes (d_, win_, &wa)) { win_ = 0; return false; }
		const unsigned long version = 5, embed[2] = {0, 1}; // XEMBED_MAPPED
		XChangeProperty (d_, win_, a_[Aware], XA_ATOM, 32, PropModeReplace, (const unsigned char*)&version, 1);
		XChangeProperty (d_, win_, a_[EmbedInfo], a_[EmbedInfo], 32, PropModeReplace, (const unsigned char*)embed, 2);
		screen_ = cairo_xlib_surface_create (d_, win_, wa.visual, rect.getWidth (), rect.getHeight ());
		const unsigned shapes[4] = {XC_left_ptr, XC_sb_h_double_arrow, XC_bottom_right_corner, XC_hand2};
		for (int i = 0; i < 4; ++i) cursors_[i] = XCreateFontCursor (d_, shapes[i]);
		cursor_ = -1; setCursor (0);
		XMapWindow (d_, win_);
		dirty_ = true;
		return true;
	}
	void detach ()
	{
		if (loop_) {
			if (d_) loop_->unregisterEventHandler (this);
			loop_->unregisterTimer (this);
			loop_->release (); loop_ = nullptr;
		}
		if (d_) {
			{
				XGuard g (d_);
				endDrag ();
				if (screen_) cairo_surface_destroy (screen_);
				if (win_) XDestroyWindow (d_, win_);
				for (Cursor& c : cursors_) if (c) { XFreeCursor (d_, c); c = 0; }
			}
			XGuard g (nullptr);
			XCloseDisplay (d_);
		}
		if (image_) cairo_surface_destroy (image_);
		back_.clear ();
		d_ = nullptr; win_ = 0; image_ = screen_ = nullptr;
		focus_ = held_ = resizing_ = false; src_ = 0; incr_ = false;
	}

	Backdrop back_;
	void draw ()
	{
		dirty_ = false;
		const int w = rect.getWidth (), h = rect.getHeight ();
		if (!win_ || !screen_ || w < 1 || h < 1) return;
		if (image_ && (cairo_image_surface_get_width (image_) != w || cairo_image_surface_get_height (image_) != h)) { cairo_surface_destroy (image_); image_ = nullptr; }
		if (!image_) image_ = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, w, h);
		// Erst im Speicher zeichnen, dann in einem Stueck uebertragen: flackerfrei und auch ueber Fernzugriff fluessig
		cairo_t* c = cairo_create (image_);
		cairo_set_source_rgb (c, 0, 0, 0); cairo_paint (c);
		cairo_scale (c, ui_.scale (), ui_.scale ());
		{ CairoCanvas k (c, &back_); ui_.draw (k); }
		cairo_destroy (c);
		c = cairo_create (screen_);
		cairo_set_operator (c, CAIRO_OPERATOR_SOURCE);
		cairo_set_source_surface (c, image_, 0, 0); cairo_paint (c);
		cairo_destroy (c);
		cairo_surface_flush (screen_);
	}
	void setCursor (int i) { if (i != cursor_ && win_) { cursor_ = i; XDefineCursor (d_, win_, cursors_[i]); } }

	// --- Ablauf ---
	void tick ()
	{
		if (!d_) return;
		XGuard g (d_);
		pump ();
		std::string p;
		if (dialog_.poll (p)) finishDialog (p);
		if (dropped_ && seconds () - dropAt_ > 10) { endDrag (); ui_.setMessage ("Die Datei wurde nicht angenommen", "The file was not accepted"); dirty_ = true; }
		if (ui_.tick ()) dirty_ = true;
		if (focus_ && !ui_.editing ()) giveFocus ();
		if (dirty_) draw ();
	}
	void pump ()
	{
		if (!d_) return;
		XGuard g (d_);
		while (d_ && XPending (d_)) {
			XEvent e;
			XNextEvent (d_, &e);
			if (e.type == MotionNotify) while (XCheckTypedWindowEvent (d_, e.xmotion.window, MotionNotify, &e)) {} // nur die letzte Bewegung zaehlt
			handle (e);
		}
		if (d_ && dirty_) draw ();
	}
	void giveFocus () { focus_ = false; XSetInputFocus (d_, parent_, RevertToParent, CurrentTime); } // Tastatur gehoert sonst der DAW

	void handle (XEvent& e)
	{
		const double s = ui_.scale ();
		switch (e.type) {
			case Expose: if (!e.xexpose.count) dirty_ = true; break;
			case DestroyNotify: // der Host hat sein Fenster samt unserem zerstoert
				if (e.xdestroywindow.window == win_) { if (screen_) cairo_surface_destroy (screen_); screen_ = nullptr; win_ = 0; drag_ = dropped_ = false; }
				break;
			case FocusIn: if (e.xfocus.detail != NotifyPointer) focus_ = true; break;
			case FocusOut: if (e.xfocus.detail != NotifyPointer) focus_ = false; break;
			case ButtonPress: press (e.xbutton, s); break;
			case ButtonRelease:
				time_ = e.xbutton.time;
				if (e.xbutton.button == Button2) { if (ui_.resetZoom (e.xbutton.x / s, e.xbutton.y / s)) dirty_ = true; }
				if (e.xbutton.button != Button1) break;
				held_ = false;
				if (drag_) letGo (); else if (resizing_) resizing_ = false; else perform (ui_.mouseUp (e.xbutton.x / s, e.xbutton.y / s));
				break;
			case MotionNotify: motion (e.xmotion, s); break;
			case LeaveNotify: if (!held_ && ui_.mouseMoved (-1, -1)) dirty_ = true; break;
			case KeyPress: key (e.xkey); break;
			case ClientMessage: message (e.xclient); break;
			case SelectionRequest: provide (e.xselectionrequest); break;
			case SelectionNotify: received (e.xselection); break;
			case PropertyNotify: if (incr_ && e.xproperty.atom == a_[Transfer] && e.xproperty.state == PropertyNewValue) nextPart (); break;
			default: break;
		}
	}
	void press (const XButtonEvent& b, double s)
	{
		time_ = b.time;
		const double x = b.x / s, y = b.y / s;
		if (b.button == Button4 || b.button == Button5) {
			const double d = b.button == Button4 ? 1 : -1;
			if (b.state & ControlMask ? ui_.magnify (x, y, std::exp (d * .18) - 1) : ui_.wheel (0, d * 60)) dirty_ = true;
		}
		else if (b.button == 6 || b.button == 7) { if (ui_.wheel (b.button == 6 ? 60 : -60, 0)) dirty_ = true; }
		else if (b.button == Button1 && !drag_) {
			held_ = true;
			resizing_ = ui_.gripRect ().has (x, y);
			if (resizing_) { x0_ = b.x_root; y0_ = b.y_root; w0_ = rect.getWidth (); h0_ = rect.getHeight (); }
			else perform (ui_.mouseDown (x, y));
		}
	}
	void motion (const XMotionEvent& m, double s)
	{
		time_ = m.time;
		const double x = m.x / s, y = m.y / s;
		if (drag_) { rootX_ = m.x_root; rootY_ = m.y_root; moveDrag (); return; }
		if (resizing_) { requestSize (w0_ + m.x_root - x0_, h0_ + m.y_root - y0_); return; }
		if (held_) { rootX_ = m.x_root; rootY_ = m.y_root; if (Action a = ui_.mouseDragged (x, y); a != Action::None) perform (a); return; }
		if (ui_.mouseMoved (x, y)) dirty_ = true;
		setCursor (ui_.overBorder () ? 1 : ui_.gripRect ().has (x, y) ? 2 : 0);
	}
	void key (XKeyEvent& k)
	{
		time_ = k.time;
		const KeySym sym = XLookupKeysym (&k, 0);
		if (drag_ && sym == XK_Escape) { if (!dropped_) { tell (Leave); endDrag (); } return; }
		if (ui_.editing () && !(k.state & (ShiftMask | ControlMask | Mod1Mask | Mod4Mask)) && (sym == XK_Left || sym == XK_Right) && ui_.moveFocus (sym == XK_Left ? -1 : 1)) { dirty_ = true; return; }
		XEvent e {}; // alles andere an die DAW
		e.xkey = k; e.xkey.window = parent_;
		XSendEvent (d_, parent_, True, KeyPressMask, &e);
	}

	void perform (Action a)
	{
		dirty_ = true;
		if (ui_.editing () && !focus_ && win_) { XSetInputFocus (d_, win_, RevertToParent, time_); focus_ = true; }
		const bool en = ui_.tr ("0", "1") == std::string ("1");
		const std::string midi = en ? "MIDI files" : "MIDI-Dateien", sets = en ? "Akkordfinder settings" : "Akkordfinder-Einstellungen", mp = "*.mid *.midi *.smf *.MID", sp = "*.akkordfinder";
		bool ok = true;
		switch (a) {
			case Action::OpenFile: ok = dialog_.start (a, false, en ? "Open MIDI file" : "MIDI-Datei \xC3\xB6" "ffnen", "", midi, mp); break;
			case Action::SaveFile: ok = dialog_.start (a, true, en ? "Save chords" : "Akkorde sichern", model_->exportName (), midi, mp); break;
			case Action::SaveSettings: ok = dialog_.start (a, true, en ? "Save settings" : "Einstellungen speichern", ui_.tr ("Meine Einstellungen.akkordfinder", "My settings.akkordfinder"), sets, sp); break;
			case Action::LoadSettings: ok = dialog_.start (a, false, en ? "Load settings" : "Einstellungen laden", "", sets, sp); break;
			case Action::BeginDrag: beginDrag (); break;
			case Action::OpenUpdates: openUrl (AKF_UPDATE_URL); break;
			case Action::Changed: changed_ (); break;
			case Action::None: break;
		}
		if (!ok) ui_.setMessage ("Bitte zenity oder kdialog installieren", "Please install zenity or kdialog");
	}
	void finishDialog (std::string p)
	{
		if (p.empty ()) return;
		dirty_ = true;
		const bool save = dialog_.what == Action::SaveFile || dialog_.what == Action::SaveSettings;
		const std::string ext = dialog_.what == Action::SaveFile ? ".mid" : ".akkordfinder";
		if (save && (p.size () <= ext.size () || p.compare (p.size () - ext.size (), ext.size (), ext))) {
			p += ext;
			if (!access (p.c_str (), F_OK)) { ui_.setMessage ("Datei gibt es schon, nicht \xC3\xBC" "berschrieben", "File exists, not overwritten"); return; } // danach hat der Dialog nicht gefragt
		}
		switch (dialog_.what) {
			case Action::OpenFile: { Bytes b; loaded (readFile (p, b) && model_->load (b.data (), b.size (), stem (p))); break; }
			case Action::SaveFile: if (writeFile (p, model_->midi ())) ui_.setMessage ("Datei gesichert", "File saved"); else ui_.setMessage ("Datei konnte nicht gesichert werden", "Could not save the file"); break;
			case Action::SaveSettings: if (model_->saveSettings (p)) ui_.setMessage ("Einstellungen gespeichert", "Settings saved"); else ui_.setMessage ("Speichern fehlgeschlagen", "Could not save"); break;
			case Action::LoadSettings: {
				const int w0 = model_->viewW, h0 = model_->viewH;
				const bool ok = model_->loadSettings (p);
				if (ok) ui_.setMessage ("Einstellungen geladen", "Settings loaded"); else ui_.setMessage ("Keine Akkordfinder-Einstellungen", "Not an Akkordfinder settings file");
				const int w = model_->viewW, h = model_->viewH;
				model_->viewW = w0; model_->viewH = h0; // gilt erst, wenn der Host die Groesse annimmt
				if (ok) { changed_ (); requestSize (px (w), px (h)); }
				break;
			}
			default: break;
		}
	}
	void loaded (bool ok) { if (ok) { ui_.clearMessage (); changed_ (); } else ui_.setMessage ("Darin sind keine MIDI-Noten enthalten", "No MIDI notes found"); dirty_ = true; }

	// --- Xdnd, siehe freedesktop.org/wiki/Specifications/XDND --------------------------
	void post (Window dest, Window win, int what, long b = 0, long c = 0, long d = 0, long e = 0)
	{
		XEvent m {};
		m.xclient.type = ClientMessage; m.xclient.display = d_; m.xclient.window = win; m.xclient.message_type = a_[what]; m.xclient.format = 32;
		const long l[5] = {(long)win_, b, c, d, e};
		std::copy (l, l + 5, m.xclient.data.l);
		XSendEvent (d_, dest, False, NoEventMask, &m);
	}
	bool property (Window w, Atom p, Bytes& out, Atom* type = nullptr, bool remove = false) // 32-Bit-Werte kommen als long
	{
		out.clear ();
		for (long at = 0;;) {
			Atom t = 0; int f = 0; unsigned long n = 0, left = 0; unsigned char* v = nullptr;
			if (XGetWindowProperty (d_, w, p, at, 65536, False, AnyPropertyType, &t, &f, &n, &left, &v) != Success) return false;
			if (type) *type = t;
			const size_t bytes = n * (f == 32 ? sizeof (long) : (size_t)f / 8);
			if (v) { out.insert (out.end (), v, v + bytes); XFree (v); }
			at += (long)(n * (size_t)f / 32);
			if (t == kNoAtom || !left || out.size () > kMaxFile) { if (remove) XDeleteProperty (d_, w, p); return t != kNoAtom; }
		}
	}
	std::vector<unsigned long> longs (Window w, Atom p) { Bytes b; property (w, p, b); std::vector<unsigned long> v (b.size () / sizeof (long)); if (!v.empty ()) memcpy (v.data (), b.data (), v.size () * sizeof (long)); return v; }

	void message (const XClientMessageEvent& m)
	{
		const long* l = m.data.l;
		if (m.message_type == a_[Status] && drag_ && (Window)l[0] == to_.win) {
			waiting_ = false; accepted_ = l[1] & 1;
			XChangeActivePointerGrab (d_, ButtonReleaseMask | PointerMotionMask, cursors_[accepted_ ? 3 : 0], CurrentTime);
			if (moved_ && !dropped_) moveDrag ();
		}
		else if (m.message_type == a_[Finished] && dropped_) endDrag ();
		else if (drag_) return; // eigene Datei nicht selbst annehmen
		else if (m.message_type == a_[Enter]) {
			src_ = (Window)l[0]; srcVersion_ = (int)((unsigned long)l[1] >> 24 & 255); offer_ = 0; incr_ = false;
			std::vector<unsigned long> t {(unsigned long)l[2], (unsigned long)l[3], (unsigned long)l[4]};
			if (l[1] & 1) t = longs (src_, a_[TypeList]);
			for (int want : {UriList, Midi, MidiX}) if (!offer_ && std::find (t.begin (), t.end (), a_[want]) != t.end ()) offer_ = a_[want];
			ui_.setDropHover (offer_ != 0); dirty_ = true;
		}
		else if (!src_ || (Window)l[0] != src_) return;
		else if (m.message_type == a_[Position]) post (src_, src_, Status, offer_ ? 3 : 2, 0, 0, offer_ ? (long)a_[ActionCopy] : 0); // immer kopieren, nie verschieben
		else if (m.message_type == a_[Leave]) { src_ = 0; ui_.setDropHover (false); dirty_ = true; }
		else if (m.message_type == a_[Drop]) {
			ui_.setDropHover (false); dirty_ = true;
			if (offer_) XConvertSelection (d_, a_[Selection], offer_, a_[Transfer], win_, srcVersion_ >= 1 ? (Time)l[2] : CurrentTime);
			else finishDrop (false);
		}
	}
	void received (const XSelectionEvent& s)
	{
		if (s.selection != a_[Selection] || !src_) return;
		Atom type = 0;
		if (s.property == kNoAtom || !property (win_, a_[Transfer], in_, &type, true)) { loaded (false); finishDrop (false); return; }
		if (type == a_[Incr]) { incr_ = true; in_.clear (); return; } // grosse Daten in Teilen; das Loeschen hat den ersten angefordert
		takeData ();
	}
	void nextPart ()
	{
		Bytes b;
		if (!property (win_, a_[Transfer], b, nullptr, true) || b.empty () || in_.size () + b.size () > kMaxFile) { incr_ = false; takeData (); return; }
		in_.insert (in_.end (), b.begin (), b.end ());
	}
	void takeData ()
	{
		bool ok = false;
		if (offer_ == a_[UriList]) {
			const std::string all (in_.begin (), in_.end ());
			for (size_t i = 0; i < all.size () && !ok;) {
				size_t e = all.find_first_of ("\r\n", i);
				if (e == std::string::npos) e = all.size ();
				const std::string p = fromUri (all.substr (i, e - i));
				Bytes b;
				ok = !p.empty () && readFile (p, b) && model_->load (b.data (), b.size (), stem (p));
				i = e + 1;
			}
		}
		else ok = in_.size () >= 14 && model_->load (in_.data (), in_.size (), "MIDI-Clip");
		in_.clear ();
		loaded (ok);
		finishDrop (ok);
	}
	void finishDrop (bool ok) { if (src_) post (src_, src_, Finished, ok, ok ? (long)a_[ActionCopy] : 0); src_ = 0; offer_ = 0; }

	Target find (int x, int y) // oberstes Xdnd-Fenster unter dem Zeiger; ueber dem Plugin selbst: keines
	{
		Target t;
		const Window root = DefaultRootWindow (d_);
		Window at = root, child = 0;
		int wx, wy;
		while (XTranslateCoordinates (d_, root, at, x, y, &wx, &wy, &child) && child) {
			if (child == win_) return {};
			if (!t.win) {
				Window dest = child;
				if (auto p = longs (child, a_[Proxy]); !p.empty ()) if (auto q = longs (p[0], a_[Proxy]); !q.empty () && q[0] == p[0]) dest = p[0];
				if (auto v = longs (dest, a_[Aware]); !v.empty () && v[0] >= 3) t = {child, dest, (int)std::min (5ul, v[0])};
			}
			at = child;
		}
		return t;
	}
	void tell (int what, long c = 0, long d = 0, long e = 0) { if (to_.win) post (to_.dest, to_.win, what, what == Enter ? (long)to_.version << 24 : 0, c, d, e); }
	void beginDrag ()
	{
		const std::string p = tempFile (model_->exportName ());
		if (p.empty () || !writeFile (p, model_->midi ())) { ui_.setMessage ("MIDI-Datei konnte nicht erzeugt werden", "Could not create the MIDI file"); return; }
		uri_ = toUri (p) + "\r\n";
		held_ = false;
		XSetSelectionOwner (d_, a_[Selection], win_, time_);
		if (XGrabPointer (d_, win_, False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync, GrabModeAsync, 0, cursors_[0], time_) != GrabSuccess) return;
		XGrabKeyboard (d_, win_, False, GrabModeAsync, GrabModeAsync, time_); // fuer Esc
		drag_ = true; accepted_ = waiting_ = moved_ = dropped_ = false; to_ = {};
		moveDrag ();
	}
	void moveDrag ()
	{
		if (dropped_) return;
		const Target t = find (rootX_, rootY_);
		if (t.win != to_.win) {
			tell (Leave);
			to_ = t; accepted_ = waiting_ = false;
			tell (Enter, (long)a_[UriList]);
			XChangeActivePointerGrab (d_, ButtonReleaseMask | PointerMotionMask, cursors_[0], CurrentTime);
		}
		moved_ = waiting_; // erst die Antwort abwarten, dann die neue Position melden
		if (to_.win && !waiting_) { waiting_ = true; tell (Position, (long)rootX_ << 16 | (rootY_ & 0xffff), (long)time_, (long)a_[ActionCopy]); }
	}
	void letGo ()
	{
		if (dropped_) return;
		XUngrabPointer (d_, CurrentTime); XUngrabKeyboard (d_, CurrentTime);
		if (to_.win && accepted_) { dropped_ = true; dropAt_ = seconds (); tell (Drop, (long)time_); }
		else { tell (Leave); endDrag (); }
	}
	void endDrag () // die Datei bleibt liegen: die DAW darf sie auch spaeter noch lesen
	{
		if (!drag_) return;
		drag_ = dropped_ = accepted_ = waiting_ = false; to_ = {};
		XUngrabPointer (d_, CurrentTime); XUngrabKeyboard (d_, CurrentTime);
		if (XGetSelectionOwner (d_, a_[Selection]) == win_) XSetSelectionOwner (d_, a_[Selection], 0, CurrentTime);
	}
	void provide (const XSelectionRequestEvent& r)
	{
		XEvent n {};
		n.xselection.type = SelectionNotify; n.xselection.requestor = r.requestor; n.xselection.selection = r.selection; n.xselection.target = r.target; n.xselection.time = r.time;
		if (r.selection == a_[Selection] && r.target == a_[UriList] && drag_) {
			n.xselection.property = r.property ? r.property : r.target;
			XChangeProperty (d_, r.requestor, n.xselection.property, r.target, 8, PropModeReplace, (const unsigned char*)uri_.data (), (int)uri_.size ());
		}
		XSendEvent (d_, r.requestor, False, NoEventMask, &n);
	}
};

} // namespace

Steinberg::IPlugView* createPlugView (std::shared_ptr<Model> model, std::function<void ()> onChanged)
{
	return new LinuxPlugView (std::move (model), std::move (onChanged));
}

} // namespace akf
