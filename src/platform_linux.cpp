// Linux-Oberflaeche: X11-Kindfenster (XEmbed-Parent der DAW), Cairo-Frontend, eigener Event-Thread.
// Stufe 1: Fenster, Zeichnen, Maus (Klick/Drag/Rad), Pfeiltasten. Noch offen: Drag&Drop (Xdnd),
// Datei-/Einstellungen-Dialoge, ContentScaleFactor, Wayland.
//
// Zwei wichtige Sicherheitsregeln (beide wurden verletzt, was unter xrdp den ganzen
// Desktop-/Xorg-Kreis zum Absturz bringen konnte):
// 1. XInitThreads() VOR dem ersten Xlib-Aufruf aufrufen. XLockDisplay/XUnlockDisplay sind
//    ohne XInitThreads-Noops; zwei Threads, die gleichzeitig an derselben Display-
//    Verbindung schreiben, schicken dem X-Server Protocol-Muell (machmal: totgerittener
//    X-Server/Remote-Desktop). Deshalb zusaetzlich: unsere Display-Verwendung wird von
//    genau EINEM Thread (dem Event-Thread) benutzt; Groessen-Aenderungen des Hosts
//    (main thread) werden nur als atomare Anfrage abgelegt und im Loop ausgefuehrt.
// 2. Pro Frame genau EIN XPutImage statt Tausender Einzelrequests: cairo-xlib sendet
//    jede Zeichenoperation als eigenen X-Request - bei 60 fps ist das auf Remote-X
//    (xrdp/x2go) kaum ertragbar. Wir zeichnen zuerst in ein Image-Surface im RAM und
//    blitten es komplett.
// Ausserdem: XEmbed-Handshake (Some hosts warten auf _XEMBED/EMBEDDED_NOTIFY, sonst
// bleibt das Fenster "hangen") und _XEMBED_INFO-Property am Kindfenster.
#include "platform.h"
#include "ui.h"
#include "public.sdk/source/common/pluginview.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <cairo/cairo.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>
#include <sys/select.h>

namespace akf {
namespace {
constexpr int kButton6 = 6, kButton7 = 7; // seitwaertes Rad (X11 nur bis Button5 definiert)

// XEmbed-Protokoll (Minimalteil), siehe https://www.freedesktop.org/wiki/Specifications/xembed-spec/
constexpr long kXembedVersion = 0;
constexpr long kXembedEmbeddedNotify = 0;
constexpr long kXembedWindowActivate = 1;
constexpr long kXembedWindowDeactivate = 2;
constexpr long kXembedRequestFocus = 3;
constexpr long kXembedFocusIn = 4;
constexpr long kXembedFocusOut = 5;
constexpr long kXembedMapped = 1 << 0;

class CairoCanvas final : public Canvas {
public:
	explicit CairoCanvas (cairo_t* c) : c_ (c) {}
	void fill (Rect r, uint32_t rgba, double radius) override
	{
		col (rgba); roundRect (r, radius); cairo_fill (c_);
	}
	void stroke (Rect r, uint32_t rgba, double radius, double width, bool dashed) override
	{
		col (rgba);
		const double d = dashed ? width * 3 : 0;
		cairo_set_dash (c_, &d, dashed ? 1 : 0, 0);
		roundRect (r, radius);
		cairo_set_line_width (c_, width);
		cairo_stroke (c_);
		cairo_set_dash (c_, nullptr, 0, 0);
	}
	void line (double x0, double y0, double x1, double y1, uint32_t rgba, double width) override
	{
		col (rgba); cairo_set_line_width (c_, width);
		cairo_move_to (c_, x0, y0); cairo_line_to (c_, x1, y1); cairo_stroke (c_);
	}
	void circle (double cx, double cy, double r, uint32_t rgba) override
	{
		col (rgba); cairo_arc (c_, cx, cy, r, 0, 2 * kPi); cairo_fill (c_);
	}
	void text (const std::string& s, double x, double y, double size, bool bold, uint32_t rgba) override
	{
		font (size, bold); col (rgba);
		cairo_font_extents_t fe; cairo_font_extents (c_, &fe);
		cairo_move_to (c_, x, y + fe.ascent);
		cairo_show_text (c_, s.c_str ());
	}
	double textWidth (const std::string& s, double size, bool bold) override
	{
		font (size, bold);
		cairo_text_extents_t te; cairo_text_extents (c_, s.c_str (), &te);
		return te.x_advance;
	}
	void pushClip (Rect r) override { cairo_save (c_); cairo_rectangle (c_, r.x, r.y, r.w, r.h); cairo_clip (c_); }
	void popClip () override { cairo_restore (c_); }
private:
	static constexpr double kPi = 3.14159265358979323846;
	void font (double size, bool bold)
	{
		cairo_select_font_face (c_, "sans-serif", CAIRO_FONT_SLANT_NORMAL, bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
		cairo_set_font_size (c_, size);
	}
	void col (uint32_t v) { cairo_set_source_rgba (c_, ((v >> 24) & 0xff) / 255., ((v >> 16) & 0xff) / 255., ((v >> 8) & 0xff) / 255., (v & 0xff) / 255.); }
	void roundRect (Rect r, double rad)
	{
		const double x = r.x, y = r.y, w = r.w, h = r.h, a = std::min (rad, std::min (w, h) / 2);
		cairo_new_path (c_);
		if (a <= 0) { cairo_rectangle (c_, x, y, w, h); return; }
		cairo_arc (c_, x + w - a, y + a, a, -kPi / 2, 0);
		cairo_arc (c_, x + w - a, y + h - a, a, 0, kPi / 2);
		cairo_arc (c_, x + a, y + h - a, a, kPi / 2, kPi);
		cairo_arc (c_, x + a, y + a, a, kPi, 3 * kPi / 2);
		cairo_close_path (c_);
	}
	cairo_t* c_;
};

class LinuxPlugView final : public Steinberg::CPluginView {
public:
	LinuxPlugView (std::shared_ptr<Model> m, std::function<void ()> ch)
	{
		st_.model = std::move (m);
		st_.ui = std::make_unique<Ui> (*st_.model);
		st_.changed = std::move (ch);
		st_.ui->clock = [] {
			return std::chrono::duration<double> (std::chrono::steady_clock::now ().time_since_epoch ()).count ();
		};
		st_.ui->setSize (st_.model->viewW, st_.model->viewH);
		apply (st_.model->viewW, st_.model->viewH); // hier noch ohne Display: nur rect/model/ui
	}
	~LinuxPlugView () override { stopThread (); }

	Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString t) SMTG_OVERRIDE
	{
		return t && std::strcmp (t, Steinberg::kPlatformTypeX11EmbedWindowID) == 0 ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}
	Steinberg::tresult PLUGIN_API canResize () SMTG_OVERRIDE { return Steinberg::kResultTrue; }
	Steinberg::tresult PLUGIN_API checkSizeConstraint (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		int w = r->getWidth (), h = r->getHeight ();
		Ui::clampSize (w, h);
		r->right = r->left + w; r->bottom = r->top + h;
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API onSize (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		apply (r->getWidth (), r->getHeight ());
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API attached (void* parent, Steinberg::FIDString type) SMTG_OVERRIDE
	{
		if (!parent || isPlatformTypeSupported (type) != Steinberg::kResultTrue) return Steinberg::kResultFalse;
		static std::once_flag xinitOnce;
		std::call_once (xinitOnce, [] { XInitThreads (); }); // muss vor allen Xlib-Aufrufen dieser Verbindung liegen
		disp_ = XOpenDisplay (nullptr);
		if (!disp_) return Steinberg::kResultFalse;
		parent_ = (Window) (uintptr_t) parent;
		visual_ = DefaultVisual (disp_, DefaultScreen (disp_));
		depth_ = DefaultDepth (disp_, DefaultScreen (disp_));
		{ // Visual/Tiefe des Parent-Fensters uebernehmen (nicht blind Default):
			XWindowAttributes pa {};
			if (XGetWindowAttributes (disp_, parent_, &pa) && pa.visual) { visual_ = pa.visual; depth_ = pa.depth; }
		}
		XSetWindowAttributes at {};
		at.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | ButtonMotionMask
			| KeyPressMask | KeyReleaseMask | StructureNotifyMask | SubstructureNotifyMask;
		at.background_pixmap = None; // Wir zeichnen selbst (vollflaechiges XPutImage pro Frame)
		win_ = XCreateWindow (disp_, parent_, 0, 0, std::max (1, rect.getWidth ()), std::max (1, rect.getHeight ()), 0,
		                      depth_, InputOutput, visual_, CWEventMask | CWBackPixmap, &at);
		if (!win_) { XCloseDisplay (disp_); disp_ = nullptr; return Steinberg::kResultFalse; }
		gc_ = XCreateGC (disp_, win_, 0, nullptr);
		setEmbedInfo (true);
		XMapWindow (disp_, win_);
		sendXembed (parent_, kXembedEmbeddedNotify); // Hosts, die auf den XEmbed-Handshake warten, sehen uns erst jetzt
		XSync (disp_, False);
		mapped_ = true;
		run_ = true;
		thread_ = new std::thread ([this] { loop (); });
		return CPluginView::attached (parent, type);
	}
	Steinberg::tresult PLUGIN_API removed () SMTG_OVERRIDE { stopThread (); return CPluginView::removed (); }

	OBJ_METHODS (LinuxPlugView, CPluginView)
	REFCOUNT_METHODS (CPluginView)
private:
	struct State {
		std::shared_ptr<Model> model;
		std::unique_ptr<Ui> ui;
		std::function<void ()> changed;
	};
	State st_;
	Display* disp_ = nullptr;
	Window parent_ = 0, win_ = 0;
	Visual* visual_ = nullptr;
	int depth_ = 0;
	GC gc_ = 0;
	cairo_surface_t* surf_ = nullptr; // Ziel im RAM; pro Frame ein einziges XPutImage
	std::atomic<bool> run_ {false}, inLoop_ {false}, mapped_ {false};
	std::atomic<bool> mapReq_ {false}, unmapReq_ {false};
	std::atomic<uint64_t> pending_ {0}; // angeforderte Groesse (w<<32|h), 0 = keine; nur Event-Thread arbeitet sie ab
	std::thread* thread_ = nullptr;
	std::mutex draw_;
	bool held_ = false;

	void stopThread ()
	{
		if (!thread_) return;
		run_ = false;
		thread_->join ();
		delete thread_;
		thread_ = nullptr;
		std::lock_guard<std::mutex> l (draw_);
		if (surf_) { cairo_surface_destroy (surf_); surf_ = nullptr; }
		if (disp_ && gc_) { XFreeGC (disp_, gc_); gc_ = 0; }
		if (disp_ && win_) { XDestroyWindow (disp_, win_); win_ = 0; }
		if (disp_) { XCloseDisplay (disp_); disp_ = nullptr; }
	}
	void apply (int w, int h)
	{
		Ui::clampSize (w, h);
		rect = Steinberg::ViewRect (0, 0, w, h);
		st_.model->viewW = w; st_.model->viewH = h;
		st_.ui->setSize (w, h);
		if (!disp_ || !win_) return;
		if (thread_ && !inLoop_) pending_ = ((uint64_t) (uint32_t) w << 32) | (uint32_t) h; // Host-Thread -> Loop erledigt XResizeWindow
		else resizeNow (w, h);
	}
	void resizeNow (int w, int h) // nur aus dem Event-Thread (oder vor Thread-Start) aufrufen!
	{
		XResizeWindow (disp_, win_, w, h);
		XFlush (disp_);
	}
	void requestSize (int w, int h)
	{
		Ui::clampSize (w, h);
		Steinberg::ViewRect r (0, 0, w, h);
		if (plugFrame && (w != rect.getWidth () || h != rect.getHeight ())) plugFrame->resizeView (this, &r);
	}
	void setEmbedInfo (bool mapped)
	{
		const Atom info = XInternAtom (disp_, "_XEMBED_INFO", False);
		long data[2] = { kXembedVersion, mapped ? kXembedMapped : 0 };
		XChangeProperty (disp_, win_, info, info, 32, PropModeReplace, (unsigned char*) data, 2);
	}
	void sendXembed (Window to, long message)
	{
		const Atom xv = XInternAtom (disp_, "_XEMBED", False);
		XEvent m {};
		m.type = ClientMessage;
		m.xclient.display = disp_;
		m.xclient.window = win_;
		m.xclient.message_type = xv;
		m.xclient.format = 32;
		m.xclient.data.l[0] = (long) win_;
		m.xclient.data.l[1] = kXembedVersion;
		m.xclient.data.l[2] = message;
		m.xclient.data.l[3] = 0;
		m.xclient.data.l[4] = 0;
		XSendEvent (disp_, to, False, NoEventMask, &m);
	}
	void redraw ()
	{
		std::lock_guard<std::mutex> l (draw_);
		if (!disp_ || !win_ || !gc_ || !mapped_) return;
		const int w = rect.getWidth (), h = rect.getHeight ();
		if (w < 1 || h < 1) return;
		if (surf_ && (cairo_image_surface_get_width (surf_) != w || cairo_image_surface_get_height (surf_) != h))
		{ cairo_surface_destroy (surf_); surf_ = nullptr; }
		if (!surf_) surf_ = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, w, h);
		if (!surf_ || cairo_surface_status (surf_) != CAIRO_STATUS_SUCCESS) return;
		{
			cairo_t* c = cairo_create (surf_);
			CairoCanvas cc (c);
			st_.ui->draw (cc);
			cairo_destroy (c);
			cairo_surface_flush (surf_);
		}
		XImage* im = XCreateImage (disp_, visual_, depth_, ZPixmap, 0,
		                           (char*) cairo_image_surface_get_data (surf_), w, h, 32,
		                           cairo_image_surface_get_stride (surf_));
		if (im)
		{
			XPutImage (disp_, win_, gc_, im, 0, 0, 0, 0, w, h);
			im->data = nullptr; // Daten gehören zum Cairo-Surface, nicht XImage
			XDestroyImage (im);
		}
		XFlush (disp_);
	}
	void action (Action a)
	{
		redraw ();
		switch (a) {
			case Action::Changed: st_.changed (); break;
			case Action::OpenFile:
			case Action::SaveFile:
			case Action::SaveSettings:
			case Action::LoadSettings: // TODO Stufe 2: Datei- und Einstellungsdialoge
				st_.ui->setMessage ("Dateidialog folgt in einer spaeteren Version", "File dialog comes in a later version");
				st_.changed ();
				break;
			case Action::BeginDrag: break; // TODO Stufe 2: Xdnd
			default: break; // Action::None (X11-Macro "None" verbietet case Action::None)
		}
		redraw ();
	}
	void loop ()
	{
		inLoop_ = true;
		const int fd = ConnectionNumber (disp_);
		while (run_) {
			// Groessen-/Sichtbarkeits-Anfragen vom Host-Thread abarbeiten (Xlib nur in diesem Thread):
			if (uint64_t p = pending_.exchange (0))
				resizeNow ((int) (uint32_t) (p >> 32), (int) (uint32_t) p);
			if (mapReq_.exchange (false)) { XMapWindow (disp_, win_); setEmbedInfo (true); mapped_ = true; XFlush (disp_); }
			if (unmapReq_.exchange (false)) { XUnmapWindow (disp_, win_); setEmbedInfo (false); mapped_ = false; XFlush (disp_); }
			fd_set fds; FD_ZERO (&fds); FD_SET (fd, &fds);
			timeval tv {0, 1000000 / Ui::kFps};
			select (fd + 1, &fds, nullptr, nullptr, &tv);
			if (st_.ui->tick ()) redraw ();
			while (run_ && XPending (disp_)) {
				XEvent e;
				XNextEvent (disp_, &e);
				switch (e.type) {
					case Expose:
						if (e.xexpose.count == 0) redraw ();
						break;
					case MapNotify:
						mapped_ = true;
						redraw ();
						break;
					case UnmapNotify:
						mapped_ = false;
						break;
					case ConfigureNotify:
						if (e.xconfigure.width != rect.getWidth () || e.xconfigure.height != rect.getHeight ()) {
							int w = e.xconfigure.width, h = e.xconfigure.height;
							Ui::clampSize (w, h);
							if (w != e.xconfigure.width || h != e.xconfigure.height) requestSize (w, h);
							else apply (w, h); // inLoop_ -> resizeNow direkt
						}
						break;
					case ButtonPress:
						if (e.xbutton.button == Button1) { held_ = true; action (st_.ui->mouseDown (e.xbutton.x, e.xbutton.y)); }
						else if (e.xbutton.button == Button4) { if (st_.ui->wheel (0, 1)) action (Action::Changed); }
						else if (e.xbutton.button == Button5) { if (st_.ui->wheel (0, -1)) action (Action::Changed); }
						else if (e.xbutton.button == kButton6) { if (st_.ui->wheel (1, 0)) action (Action::Changed); }
						else if (e.xbutton.button == kButton7) { if (st_.ui->wheel (-1, 0)) action (Action::Changed); }
						break;
					case ButtonRelease:
						if (e.xbutton.button == Button1) { held_ = false; action (st_.ui->mouseUp (e.xbutton.x, e.xbutton.y)); }
						break;
					case MotionNotify:
						st_.ui->mouseMoved (e.xmotion.x, e.xmotion.y);
						if (held_) action (st_.ui->mouseDragged (e.xmotion.x, e.xmotion.y));
						break;
					case KeyPress: {
						KeySym k = XLookupKeysym (&e.xkey, 0);
						if (k == XK_Left || k == XK_Right) { if (st_.ui->moveFocus (k == XK_Left ? -1 : 1)) action (Action::Changed); }
						break;
					}
					case ClientMessage: { // XEmbed-Nachrichten des Hosts (und spaeter Xdnd)
						const Atom xv = XInternAtom (disp_, "_XEMBED", False);
						if (e.xclient.message_type == xv) {
							const long what = e.xclient.data.l[2];
							if (what == kXembedFocusIn || what == kXembedFocusOut) { /* Stufe 2: Textfelder */ }
							else if (what == kXembedRequestFocus) sendXembed (parent_, kXembedFocusIn);
						}
						break;
					}
				}
			}
		}
		inLoop_ = false;
	}
};

} // namespace

Steinberg::IPlugView* createPlugView (std::shared_ptr<Model> model, std::function<void ()> onChanged)
{
	return new LinuxPlugView (std::move (model), std::move (onChanged));
}

} // namespace akf
