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
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>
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

// --- kleine Datei-/Dialog-Helfer (OS-Dateiexplorer via zenity/kdialog) ---
// Diagnose: AKF_DEBUG=1 im Host-Umfeld schreiben -> Meldungen auf stderr
// (erscheinen z.B. bei 'reaper -v'); hilft wenn Dialoge scheinbar nicht starten.
bool dbgOn () { static const int v = getenv ("AKF_DEBUG") ? 1 : 0; return v != 0; }
std::string runCmd (const std::string& cmd)
{
	std::string out;
	FILE* p = popen (cmd.c_str (), "r");
	if (!p) { if (dbgOn ()) fprintf (stderr, "[akf] popen FEHLGESCHLAGEN: %s\n", cmd.c_str ()); return out; }
	char buf[4096];
	size_t n;
	while ((n = std::fread (buf, 1, sizeof buf, p))) out.append (buf, n);
	pclose (p);
	while (!out.empty () && (out.back () == '\n' || out.back () == '\r')) out.pop_back ();
	return out;
}
bool haveTool (const char* t) { return runCmd (std::string ("command -v ") + t).size () > 0; } // Pfad auf stdout != leer = installiert (friher mit >/dev/null wegleitet -> immer false!)
bool readFile (const std::string& p, std::vector<uint8_t>& out)
{
	std::ifstream f (p, std::ios::binary);
	if (!f) return false;
	out.assign (std::istreambuf_iterator<char> (f), std::istreambuf_iterator<char> ());
	return !out.empty ();
}
bool writeFile (const std::string& p, const Bytes& b)
{
	std::ofstream f (p, std::ios::binary | std::ios::trunc);
	if (!f) return false;
	f.write ((const char*) b.data (), (std::streamsize) b.size ());
	return f.good ();
}
std::string baseName (std::string p) // Pfad ohne Verzeichnis, ohne Endung
{
	const size_t s = p.find_last_of ('/');
	if (s != std::string::npos) p.erase (0, s + 1);
	const size_t d = p.find_last_of ('.');
	if (d != std::string::npos && d > 0) p.erase (d);
	return p;
}
// Oeffnet den Dateiauswahldialog des Betriebssystems; "" = abgebrochen.
// Reihenfolge: python3+Tk (zuverlaessig auch auf einfachen X11/xrdp-Systemen; hier installiert),
// dann zenity, dann kdialog. Achtung: zenity 4 (GTK4) bleibt auf manchen Systemen
// unsichtbar (nur 1x1-X-Fenster) und wuerde hier endlos blockieren - darum erst an zweiter Stelle.
// found=false wenn kein Dialog-Werkzeug vorhanden ist (UI zeigt dann eine Meldung statt still zu schweigen)
bool haveTk ()
{
	static const int v = runCmd ("python3 -c 'import tkinter' 2>/dev/null && echo tk").find ("tk") != std::string::npos ? 1 : 0;
	return v != 0;
}
std::string tkCmd (bool save)
{
	const std::string dlg = save
		? "filedialog.asksaveasfilename(title=\"MIDI-Datei speichern\",defaultextension=\".mid\",filetypes=[(\"MIDI-Dateien\",\"*.mid *.midi\")])"
		: "filedialog.askopenfilename(title=\"MIDI-Datei laden\",filetypes=[(\"MIDI-Dateien\",\"*.mid *.midi\"),(\"Alle Dateien\",\"*\")])";
	return "python3 -c '"
	       "import sys\n"
	       "import tkinter as tk\n"
	       "from tkinter import filedialog\n"
	       "r=tk.Tk();r.withdraw();r.attributes(\"-topmost\",True)\n"
	       "p=" + dlg + "\n"
	       "sys.stdout.write(p)\n'";
}
std::string askPath (bool save, bool* found = nullptr)
{
	if (haveTk ())
	{ if (found) *found = true;
		if (dbgOn ()) fprintf (stderr, "[akf] askPath: python3+Tk\n");
		return runCmd (tkCmd (save)); }
	if (haveTool ("zenity"))
	{ if (found) *found = true;
		if (dbgOn ()) fprintf (stderr, "[akf] askPath: zenity\n");
		return runCmd (save ? "zenity --file-selection --title='MIDI-Datei speichern' --save --confirm-overwrite"
		                   " --file-filter='MIDI-Dateien | *.mid *.midi' 2>/dev/null"
		                 : "zenity --file-selection --title='MIDI-Datei laden'"
		                   " --file-filter='MIDI-Dateien | *.mid *.midi' --file-filter='Alle Dateien | *' 2>/dev/null"); }
	if (haveTool ("kdialog"))
	{ if (found) *found = true;
		if (dbgOn ()) fprintf (stderr, "[akf] askPath: kdialog\n");
		return runCmd (save ? "kdialog --title 'MIDI-Datei speichern' --getSaveFileName *.mid 2>/dev/null"
		                    : "kdialog --title 'MIDI-Datei laden' --getOpenFileName *.mid *.midi 2>/dev/null"); }
	if (dbgOn ()) fprintf (stderr, "[akf] askPath: kein Tk, kein zenity, kein kdialog\n");
	return {};
}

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
			| KeyPressMask | KeyReleaseMask | StructureNotifyMask | SubstructureNotifyMask | PropertyChangeMask;
		at.background_pixmap = None; // Wir zeichnen selbst (vollflaechiges XPutImage pro Frame)
		win_ = XCreateWindow (disp_, parent_, 0, 0, std::max (1, rect.getWidth ()), std::max (1, rect.getHeight ()), 0,
		                      depth_, InputOutput, visual_, CWEventMask | CWBackPixmap, &at);
		if (!win_) { XCloseDisplay (disp_); disp_ = nullptr; return Steinberg::kResultFalse; }
		internXdnd ();
		const long xdndVersion = 5;
		XChangeProperty (disp_, win_, aXdndAware_, XA_ATOM, 32, PropModeReplace, (const unsigned char*) &xdndVersion, 1); // Dateimanager droppen MIDI-Dateien jetzt direkt hierher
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
	// X-Geometrie (curW_/curH_) kennen wir nur aus ConfigureNotify: XResizeWindow rufen wir nur
	// bei echter Aenderung auf. Das unterbindet Resize-Echos zwischen uns und Reaper (Zittern).
	int curW_ = 0, curH_ = 0;
	// Xdnd-5-Empfaenger: Ziel fuer Drag&Drop von MIDI-Dateien aus dem Dateimanager
	Atom aXdndAware_ {0}, aXdndEnter_ {0}, aXdndPosition_ {0}, aXdndStatus_ {0}, aXdndDrop_ {0},
	     aXdndFinished_ {0}, aXdndLeave_ {0}, aXdndActionCopy_ {0}, aXdndSelection_ {0},
	     aXdndTypeList_ {0}, aXdndXfer_ {0}, aIncr_ {0}, aTextUriList_ {0}, aUTF8String_ {0};
	Window xdndSrc_ = 0;
	int xdndVer_ = 0;
	Atom xdndType_ = None;
	bool xdndWilling_ = false, xdndIncr_ = false;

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
		if (w == curW_ && h == curH_) return; // Echo vermeiden: die Groesse ist laengst da
		curW_ = w; curH_ = h;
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
		if (dbgOn ()) fprintf (stderr, "[akf] action=%d\n", (int) a);
		redraw ();
		switch (a) {
			case Action::Changed: st_.changed (); break;
			case Action::OpenFile: {
				bool tool = true;
				const std::string p = askPath (false, &tool);
				if (dbgOn ()) fprintf (stderr, "[akf] OpenFile pfad='%s'\n", p.c_str ());
				if (!p.empty ())
				{
					std::vector<uint8_t> b;
					const bool ok = readFile (p, b) && st_.model->load (b.data (), b.size (), baseName (p));
					if (dbgOn ()) fprintf (stderr, "[akf] geladen=%d bytes=%zu\n", (int) ok, b.size ());
					if (ok) st_.ui->clearMessage (); else st_.ui->setMessage ("Darin sind keine MIDI-Noten enthalten", "No MIDI notes found");
					st_.changed ();
				}
				else if (!tool) st_.ui->setMessage ("Kein Dateidialog gefunden: python3+Tk, zenity oder kdialog installieren", "No file dialog: install python3-tk, zenity or kdialog");
				break;
			}
			case Action::SaveFile: {
				bool tool = true;
				std::string p = askPath (true, &tool);
				if (!p.empty ())
				{
					if (p.size () < 5 || p.compare (p.size () - 4, 4, ".mid") != 0) p += ".mid";
					if (writeFile (p, st_.model->midi ())) st_.ui->setMessage ("Datei gesichert", "File saved");
					else st_.ui->setMessage ("Datei konnte nicht gesichert werden", "Could not save the file");
				}
				else if (!tool) st_.ui->setMessage ("Kein Dateidialog gefunden: python3+Tk, zenity oder kdialog installieren", "No file dialog: install python3-tk, zenity or kdialog");
				break;
			}
			case Action::SaveSettings: {
				bool tool = true;
				const std::string p = askPath (true, &tool);
				if (!p.empty ())
				{
					if (st_.model->saveSettings (p)) st_.ui->setMessage ("Einstellungen gespeichert", "Settings saved");
					else st_.ui->setMessage ("Speichern fehlgeschlagen", "Could not save");
				}
				else if (!tool) st_.ui->setMessage ("Kein Dateidialog gefunden: python3+Tk, zenity oder kdialog installieren", "No file dialog: install python3-tk, zenity or kdialog");
				break;
			}
			case Action::LoadSettings: {
				bool tool = true;
				const std::string p = askPath (false, &tool);
				if (!p.empty ())
				{
					if (st_.model->loadSettings (p)) st_.ui->setMessage ("Einstellungen geladen", "Settings loaded");
					else st_.ui->setMessage ("Keine Akkordfinder-Einstellungen", "Not an Akkordfinder settings file");
					st_.changed ();
				}
				else if (!tool) st_.ui->setMessage ("Kein Dateidialog gefunden: python3+Tk, zenity oder kdialog installieren", "No file dialog: install python3-tk, zenity or kdialog");
				break;
			}
			case Action::BeginDrag: break; // TODO Stufe 3: Xdnd-Sendeseite (MIDI raus per Drag)
			default: break; // Action::None (X11-Macro "None" verbietet case Action::None)
		}
		redraw ();
	}
	// ---------------- Xdnd-5: MIDI-Dateien aus dem Dateimanager herdroppen ----------------
	void internXdnd ()
	{
		aXdndAware_ = XInternAtom (disp_, "XdndAware", False);
		aXdndEnter_ = XInternAtom (disp_, "XdndEnter", False);
		aXdndPosition_ = XInternAtom (disp_, "XdndPosition", False);
		aXdndStatus_ = XInternAtom (disp_, "XdndStatus", False);
		aXdndDrop_ = XInternAtom (disp_, "XdndDrop", False);
		aXdndFinished_ = XInternAtom (disp_, "XdndFinished", False);
		aXdndLeave_ = XInternAtom (disp_, "XdndLeave", False);
		aXdndActionCopy_ = XInternAtom (disp_, "XdndActionCopy", False);
		aXdndSelection_ = XInternAtom (disp_, "XdndSelection", False);
		aXdndTypeList_ = XInternAtom (disp_, "XdndTypeList", False);
		aXdndXfer_ = XInternAtom (disp_, "_AKF_XDND_XFER", False);
		aIncr_ = XInternAtom (disp_, "INCR", False);
		aTextUriList_ = XInternAtom (disp_, "text/uri-list", False);
		aUTF8String_ = XInternAtom (disp_, "UTF8_STRING", False);
	}
	static bool midiName (const std::string& s)
	{
		std::string t = s;
		std::transform (t.begin (), t.end (), t.begin (), [] (unsigned char c) { return (char) std::tolower (c); });
		return t.size () > 4 && (t.compare (t.size () - 4, 4, ".mid") == 0 || t.compare (t.size () - 4, 4, ".midi") == 0);
	}
	void xdndSendStatus () // Antwort an die ziehende Anwendung: annehmen/ablehnen + Zielrechteck (Root-Koordinaten)
	{
		int ox = 0, oy = 0;
		Window child {};
		XTranslateCoordinates (disp_, win_, DefaultRootWindow (disp_), 0, 0, &ox, &oy, &child); // Ursprung unseres Fensters auf dem Root
		XEvent m {};
		m.type = ClientMessage;
		m.xclient.window = xdndSrc_;
		m.xclient.message_type = aXdndStatus_;
		m.xclient.format = 32;
		m.xclient.data.l[0] = (long) win_;
		m.xclient.data.l[1] = xdndWilling_ ? (xdndVer_ >= 1 ? 3 : 1) : 0; // Bit0 annehmen, Bit1: Rechteck folgt
		m.xclient.data.l[2] = ox; m.xclient.data.l[3] = oy;
		m.xclient.data.l[4] = curW_; m.xclient.data.l[5] = curH_;
		m.xclient.data.l[6] = xdndWilling_ ? (long) aXdndActionCopy_ : (long) None;
		XSendEvent (disp_, xdndSrc_, False, NoEventMask, &m);
		XFlush (disp_);
	}
	void xdndFinish (bool ok)
	{
		XEvent m {};
		m.type = ClientMessage;
		m.xclient.window = xdndSrc_;
		m.xclient.message_type = aXdndFinished_;
		m.xclient.format = 32;
		m.xclient.data.l[0] = (long) win_;
		m.xclient.data.l[1] = xdndVer_ >= 1 ? 1 : 0;
		m.xclient.data.l[2] = ok ? 1 : 0;
		m.xclient.data.l[3] = ok ? (long) aXdndActionCopy_ : (long) None;
		XSendEvent (disp_, xdndSrc_, False, NoEventMask, &m);
		XFlush (disp_);
		xdndSrc_ = 0; xdndType_ = None; xdndWilling_ = false; xdndIncr_ = false;
	}
	void xdndEnter (const XEvent& e)
	{
		xdndSrc_ = (Window) ((unsigned long long) e.xclient.data.l[0] >> 32);
		xdndVer_ = (int) (((unsigned long long) e.xclient.data.l[0] >> 24) & 0xf8);
		std::vector<Atom> types;
		if (e.xclient.data.l[0] & 1) types = {(Atom) (unsigned long) e.xclient.data.l[1], (Atom) (unsigned long) e.xclient.data.l[2], (Atom) (unsigned long) e.xclient.data.l[3]};
		else {
			Atom actual {}; int fmt {}; unsigned long n = 0, left = 0; unsigned char* data = nullptr;
			if (XGetWindowProperty (disp_, xdndSrc_, aXdndTypeList_, 0, 64, False, XA_ATOM, &actual, &fmt, &n, &left, &data) == Success && data)
			{
				const Atom* list = (const Atom*) data;
				for (unsigned long i = 0; i < n; ++i) types.push_back (list[i]);
				XFree (data);
			}
		}
		xdndType_ = None;
		for (const Atom t : types) if (t == aTextUriList_) xdndType_ = t;
		if (xdndType_ == None) for (const Atom t : types) if (t == aUTF8String_ || t == (Atom) XA_STRING) xdndType_ = t;
		xdndWilling_ = xdndType_ != None;
	}
	void xdndPosition (const XEvent& e)
	{
		const int rx = (int) e.xclient.data.l[4], ry = (int) e.xclient.data.l[5]; // Zeiger auf dem Root
		int wx = 0, wy = 0;
		Window child {};
		XTranslateCoordinates (disp_, DefaultRootWindow (disp_), win_, rx, ry, &wx, &wy, &child);
		if (xdndWilling_ && (wx < 0 || wy < 0 || wx >= curW_ || wy >= curH_)) xdndWilling_ = false; // Zeiger neben unserem Fenster
		xdndSendStatus ();
	}
	void xdndDropMsg (const XEvent& e)
	{
		const Time t = xdndVer_ >= 1 ? (Time) e.xclient.data.l[1] : CurrentTime;
		if (!xdndWilling_ || xdndType_ == None) { xdndFinish (false); return; }
		XConvertSelection (disp_, aXdndSelection_, xdndType_, aXdndXfer_, win_, t); // URI-Liste vom Quellefenster anfordern
		XFlush (disp_);
	}
	void xdndData (const XEvent& e) // SelectionNotify: URI-Liste liegt bereit (oder kommt in Portionen)
	{
		if (e.xselection.property == None) { xdndFinish (false); return; }
		if (e.xselection.property == aIncr_) // grosse Listen: INCR-Haeppchen
		{
			xdndIncr_ = true;
			XDeleteProperty (disp_, win_, aIncr_); // Start: loeschen -> PropertyNotify -> Bestaetigung senden
			XFlush (disp_);
			return;
		}
		const bool done = xdndApplyData ();
		xdndFinish (done);
	}
	void xdndProperty (const XEvent& e) // INCR-Takt: Quelle liefert mehr, sobald wir die INCR-Property loeschen
	{
		if (!xdndIncr_ || e.xproperty.atom != aIncr_ || e.xproperty.state != PropertyDelete) return;
		long left = 0;
		Atom actual {}; int fmt {}; unsigned long n = 0, more = 0; unsigned char* data = nullptr;
		if (XGetWindowProperty (disp_, win_, aIncr_, 0, 1, False, XA_INTEGER, &actual, &fmt, &n, &more, &data) == Success && data)
		{ left = *(const long*) data; XFree (data); }
		if (left <= 0) { xdndIncr_ = false; const bool done = xdndApplyData (); xdndFinish (done); return; }
		XEvent r {};
		r.type = SelectionNotify;
		r.xselection.requestor = win_;
		r.xselection.selection = aXdndSelection_;
		r.xselection.target = xdndType_;
		r.xselection.property = aIncr_;
		r.xselection.time = CurrentTime;
		XSendEvent (disp_, xdndSrc_, False, NoEventMask, &r);
		XFlush (disp_);
	}
	bool xdndApplyData () // Xfer-Property -> URIs -> erste MIDI-Datei -> model->load
	{
		Atom actual {}; int fmt {}; unsigned long n = 0, left = 0; unsigned char* data = nullptr;
		bool loadedAny = false;
		if (XGetWindowProperty (disp_, win_, aXdndXfer_, 0, 16384, True, AnyPropertyType, &actual, &fmt, &n, &left, &data) == Success && data)
		{
			const std::string all ((const char*) data, (const char*) data + n);
			XFree (data);
			size_t pos = 0;
			while (pos < all.size () && !loadedAny)
			{
				size_t nl = all.find ('\n', pos);
				if (nl == std::string::npos) nl = all.size ();
				std::string line = all.substr (pos, nl - pos);
				pos = nl + 1;
				while (!line.empty () && (line.back () == '\r' || line.back () == '\n')) line.pop_back ();
				if (line.compare (0, 7, "file://") != 0) continue; // nur lokale Dateien
				std::string path;
				const std::string u = line.substr (7);
				for (size_t i = 0; i < u.size (); )
					if (u[i] == '%' && i + 2 < u.size ())
					{ path.push_back ((char) std::strtol (u.substr (i + 1, 2).c_str (), nullptr, 16)); i += 3; }
					else path.push_back (u[i++]);
				std::vector<uint8_t> b;
				if (midiName (path) && readFile (path, b) && st_.model->load (b.data (), b.size (), baseName (path)))
				{ loadedAny = true; st_.ui->clearMessage (); st_.changed (); }
			}
			if (!loadedAny) { st_.ui->setMessage ("Darin sind keine MIDI-Noten enthalten", "No MIDI notes found"); st_.changed (); }
		}
		XDeleteProperty (disp_, win_, aXdndXfer_);
		XFlush (disp_);
		return loadedAny;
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
						curW_ = e.xconfigure.width; curH_ = e.xconfigure.height; // was X uns gerade wirklich gibt
						if (e.xconfigure.width != rect.getWidth () || e.xconfigure.height != rect.getHeight ()) {
							int w = e.xconfigure.width, h = e.xconfigure.height;
							Ui::clampSize (w, h);
							if (w != e.xconfigure.width || h != e.xconfigure.height) requestSize (w, h); // ausserhalb: Host um Resize bitten, nicht selbst skalieren
							else apply (w, h); // inLoop_ -> resizeNow ueberspringt, da curW_/curH_ schon passen
						}
						break;
					case ButtonPress:
						if (dbgOn ()) fprintf (stderr, "[akf] press button=%d xy=%d,%d\n", e.xbutton.button, e.xbutton.x, e.xbutton.y);
						if (e.xbutton.button == Button1) { held_ = true; action (st_.ui->mouseDown (e.xbutton.x, e.xbutton.y)); }
						else if (e.xbutton.button == Button4) { if (st_.ui->wheel (0, 1)) action (Action::Changed); }
						else if (e.xbutton.button == Button5) { if (st_.ui->wheel (0, -1)) action (Action::Changed); }
						else if (e.xbutton.button == kButton6) { if (st_.ui->wheel (1, 0)) action (Action::Changed); }
						else if (e.xbutton.button == kButton7) { if (st_.ui->wheel (-1, 0)) action (Action::Changed); }
						break;
					case ButtonRelease:
						if (dbgOn ()) fprintf (stderr, "[akf] release button=%d xy=%d,%d\n", e.xbutton.button, e.xbutton.x, e.xbutton.y);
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
					case ClientMessage: { // XEmbed-Nachrichten des Hosts und Xdnd-5 des Dateimanagers
						const Atom xv = XInternAtom (disp_, "_XEMBED", False);
						if (e.xclient.message_type == xv) {
							const long what = e.xclient.data.l[2];
							if (what == kXembedFocusIn || what == kXembedFocusOut) { /* Stufe 2: Textfelder */ }
							else if (what == kXembedRequestFocus) sendXembed (parent_, kXembedFocusIn);
						}
						else if (e.xclient.message_type == aXdndEnter_) xdndEnter (e);
						else if (e.xclient.message_type == aXdndPosition_) xdndPosition (e);
						else if (e.xclient.message_type == aXdndDrop_) xdndDropMsg (e);
						else if (e.xclient.message_type == aXdndLeave_) { xdndWilling_ = false; xdndIncr_ = false; }
						break;
					}
					case SelectionNotify:
						if (e.xselection.selection == aXdndSelection_) xdndData (e);
						break;
					case PropertyNotify:
						xdndProperty (e);
						break;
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
