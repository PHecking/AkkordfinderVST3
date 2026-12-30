// Windows-Oberflaeche: Win32-Kindfenster, GDI+, OLE-Drag & Drop in beide Richtungen, Dateidialoge.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "platform.h"
#include "ui.h"
#include "version.h"
#include "pluginterfaces/base/keycodes.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/pluginview.h"
#include <windows.h>
#include <windowsx.h>
#include <ole2.h>
#include <shlobj.h>
#include <commdlg.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <unordered_map>
namespace Gdiplus { using std::max; using std::min; }
#include <gdiplus.h>

namespace akf {
namespace {

std::wstring wide (const std::string& s)
{
	int n = MultiByteToWideChar (CP_UTF8, 0, s.data (), (int)s.size (), nullptr, 0);
	std::wstring w ((size_t)n, 0);
	if (n) MultiByteToWideChar (CP_UTF8, 0, s.data (), (int)s.size (), &w[0], n);
	return w;
}
std::string utf8 (const std::wstring& w)
{
	int n = WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), nullptr, 0, nullptr, nullptr);
	std::string s ((size_t)n, 0);
	if (n) WideCharToMultiByte (CP_UTF8, 0, w.data (), (int)w.size (), &s[0], n, nullptr, nullptr);
	return s;
}
std::string stem (const std::wstring& path)
{
	size_t a = path.find_last_of (L"\\/"), b = path.find_last_of (L'.');
	a = a == std::wstring::npos ? 0 : a + 1;
	return utf8 (path.substr (a, b == std::wstring::npos || b <= a ? std::wstring::npos : b - a));
}

// --- Zeichnen --------------------------------------------------------------
struct Gdi { // GDI+ samt Schriften, eine Instanz je geoeffnetem Fenster
	// GDI+ wird genau EINMAL pro Modul gestartet und NIE heruntergefahren.
	// Grund (durch 4 Reaper-Minidumps bestätigter Use-After-Free, siehe CRASH_ANALYSE.md Session 5):
	// Die GDI+-Header (gdiplusheaders.h/gdipluscolor.h) cachen native GDI+-Objekte in Modul-statischen
	// Variablen, z.B. StringFormat::genericTypographic (benutzt GdiCanvas::fmt bei JEDEM Paint) und
	// FontFamily::GenericSansSerif. Diese Statics leben in unserem .data – ruft ~Gdi() GdiplusShutdown
	// auf, zerstoert GDI+ die nativen Objekte, der Static zeigt aber weiter auf den freigegebenen Block.
	// Naechstes GdiplusStartup + erster WM_PAINT klonen das dangling-Objekt -> Access Violation
	// (wndProc+0x24E, mov (%rax),%rcx vor GdipCloneStringFormat).
	// Da das Modul dauerhaft gepinnt ist (registerClass/attached, FIX #2), bleibt .data erhalten und
	// ein dauerhaft aktives GDI+ ist gefahrlos; Reaper-eigene Startups bleiben davon ungestoert
	// (GDI+ zaehlt pro Token).
	static ULONG_PTR token ()
	{
		static ULONG_PTR t = [] { ULONG_PTR x = 0; Gdiplus::GdiplusStartupInput in;
		                          Gdiplus::GdiplusStartup (&x, &in, nullptr); return x; } (); // Magic-Static: thread-sicher, genau einmal
		return t;
	}
	std::map<std::pair<int, bool>, std::unique_ptr<Gdiplus::Font>> fonts;
	std::unordered_map<std::string, double> widths;
	std::unique_ptr<Gdiplus::FontFamily> regular, semibold;
	bool realSemibold = false;
	Gdi ()
	{
		token (); // stellt GDI+ sicher (einmalig, siehe oben)
		regular = std::make_unique<Gdiplus::FontFamily> (L"Segoe UI");
		if (!regular->IsAvailable ()) regular.reset (Gdiplus::FontFamily::GenericSansSerif ()->Clone ());
		semibold = std::make_unique<Gdiplus::FontFamily> (L"Segoe UI Semibold");
		realSemibold = semibold->IsAvailable ();
	}
	// BEWUSST kein GdiplusShutdown: wuerde die in den Headern statisch gecachten nativen Objekte
	// (genericTypographic/GenericSansSerif) freigeben, waehrend die Caches in unserem dauerhaft
	// gepinnten .data weiter auf sie zeigen -> naechster Paint crasht. Nur eigene Objekte freigeben.
	~Gdi () { fonts.clear (); regular.reset (); semibold.reset (); }
	Gdiplus::Font& font (double size, bool bold)
	{
		auto& f = fonts[{(int)std::lround (size * 10), bold}];
		if (!f) {
			const bool semi = bold && realSemibold;
			f = std::make_unique<Gdiplus::Font> (semi ? semibold.get () : regular.get (), (Gdiplus::REAL)size,
			                                     bold && !semi ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
		}
		return *f;
	}
};

struct GdiCanvas final : Canvas {
	Gdiplus::Graphics& g;
	Gdi& r;
	Gdiplus::StringFormat fmt {Gdiplus::StringFormat::GenericTypographic ()};
	std::vector<Gdiplus::GraphicsState> states;
	GdiCanvas (Gdiplus::Graphics& gr, Gdi& res) : g (gr), r (res) { fmt.SetFormatFlags (fmt.GetFormatFlags () | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap); }
	static Gdiplus::Color col (uint32_t v) { return Gdiplus::Color ((BYTE)v, (BYTE)(v >> 24), (BYTE)(v >> 16), (BYTE)(v >> 8)); }
	static Gdiplus::REAL R (double v) { return (Gdiplus::REAL)v; }
	static void path (Gdiplus::GraphicsPath& p, Rect a, double q)
	{
		q = std::max (0.0, std::min ({q, a.w / 2, a.h / 2}));
		if (q < .1) { p.AddRectangle (Gdiplus::RectF (R (a.x), R (a.y), R (a.w), R (a.h))); return; }
		const double d = 2 * q;
		p.AddArc (R (a.x), R (a.y), R (d), R (d), 180, 90);
		p.AddArc (R (a.x + a.w - d), R (a.y), R (d), R (d), 270, 90);
		p.AddArc (R (a.x + a.w - d), R (a.y + a.h - d), R (d), R (d), 0, 90);
		p.AddArc (R (a.x), R (a.y + a.h - d), R (d), R (d), 90, 90);
		p.CloseFigure ();
	}
	void fill (Rect a, uint32_t v, double q) override
	{
		if (a.w <= 0 || a.h <= 0) return;
		Gdiplus::SolidBrush b (col (v));
		if (q <= 0) { g.FillRectangle (&b, R (a.x), R (a.y), R (a.w), R (a.h)); return; }
		Gdiplus::GraphicsPath p; path (p, a, q); g.FillPath (&b, &p);
	}
	void stroke (Rect a, uint32_t v, double q, double w, bool dashed) override
	{
		if (a.w <= 0 || a.h <= 0) return;
		Gdiplus::Pen pen (col (v), R (w));
		if (dashed) { const Gdiplus::REAL d[2] = {R (6 / w), R (5 / w)}; pen.SetDashPattern (d, 2); }
		Gdiplus::GraphicsPath p; path (p, a, q); g.DrawPath (&pen, &p);
	}
	void line (double x0, double y0, double x1, double y1, uint32_t v, double w) override { Gdiplus::Pen pen (col (v), R (w)); g.DrawLine (&pen, R (x0), R (y0), R (x1), R (y1)); }
	void circle (double x, double y, double q, uint32_t v) override { Gdiplus::SolidBrush b (col (v)); g.FillEllipse (&b, R (x - q), R (y - q), R (2 * q), R (2 * q)); }
	void text (const std::string& s, double x, double y, double size, bool bold, uint32_t v) override
	{
		if (s.empty ()) return;
		Gdiplus::Font& f = r.font (size, bold);
		Gdiplus::SolidBrush b (col (v));
		// Die Oberflaeche rechnet mit einer Zeilenhoehe von 1,2 x Schriftgroesse
		const double lh = f.GetHeight (96.f);
		std::wstring w = wide (s);
		g.DrawString (w.c_str (), (INT)w.size (), &f, Gdiplus::PointF (R (x), R (y + size * .6 - lh / 2)), &fmt, &b);
	}
	double textWidth (const std::string& s, double size, bool bold) override
	{
		if (s.empty ()) return 0;
		std::string key = s + (bold ? "\1" : "\2") + std::to_string ((int)std::lround (size * 10));
		auto it = r.widths.find (key);
		if (it != r.widths.end ()) return it->second;
		if (r.widths.size () > 4000) r.widths.clear ();
		std::wstring w = wide (s);
		Gdiplus::RectF box;
		g.MeasureString (w.c_str (), (INT)w.size (), &r.font (size, bold), Gdiplus::PointF (0, 0), &fmt, &box);
		return r.widths[key] = box.Width;
	}
	void pushClip (Rect a) override { states.push_back (g.Save ()); g.SetClip (Gdiplus::RectF (R (a.x), R (a.y), R (std::max (0.0, a.w)), R (std::max (0.0, a.h))), Gdiplus::CombineModeIntersect); }
	void popClip () override { g.Restore (states.back ()); states.pop_back (); }
};

// --- Fensterzustand ----------------------------------------------------------
HINSTANCE module ();
std::wstring className ();
// FIX #2: kein openViews-Zaehler, kein kMsgShutdown mehr. Das Fenster gehoert der DAW und ueberlebt
// bewusst das View-Release ("Zombie"). Aufraeumender Punkt ist ausschliesslich WM_NCDESTROY auf dem
// Fenster-Thread; die Fensterklasse wird nie deregistriert und die DLL ist pinned (siehe attached/registerClass).

struct ViewState : std::enable_shared_from_this<ViewState> {
	std::shared_ptr<Model> model;
	std::function<void ()> changed;
	Ui ui;
	std::atomic<HWND> hwnd {nullptr}; // nullptr, sobald das Fenster zerstört ist
	std::unique_ptr<Gdi> gdi;
	DWORD thread = 0;                 // Thread, der das Fenster erzeugt hat (Eigentuemer von OLE/Fenster)
	bool ole = false;                 // OleInitialize läuft auf diesem Thread
	std::shared_ptr<ViewState> self_; // Self-Zyklus: haelt ViewState, solange das Fenster lebt (USERDATA zeigt nie auf freien ViewState)
	std::atomic<bool> attachedFlag {false}; // View gegenueber der DAW noch lebendig: false ab removed()/Dto, bevor der Host uns freigibt
	std::atomic<bool> cleaned {false};     // WM_NCDESTROY darf nur einmal raeumen (Idempotenz-Schutz)
	std::function<void (int, int)> requestSize;
	bool resizing = false, tracking = false, dragging = false;
	POINT start {}; int w0 = 0, h0 = 0;
	LONG keyTime = 0; bool keySeen = false;
	ViewState (std::shared_ptr<Model> m, std::function<void ()> c) : model (std::move (m)), changed (std::move (c)), ui (*model) {}
	void redraw () { if (hwnd) InvalidateRect (hwnd, nullptr, FALSE); }
	// Raeumt GDI+/OLE ab; laeuft im Kontext des Fenster-Threads (WM_NCDESTROY) oder im Fehlerpfad von attached().
	// Ein bewusst in Kauf genommenes OleUninitialize-Leak (fremder Thread) ist kein Crash, ein Fremd-Call waere eines.
	void releaseResources ()
	{
		gdi.reset ();
		if (ole) {
			if (GetCurrentThreadId () == thread) OleUninitialize (); // ueber Threads ist das undefiniertes Verhalten
			ole = false;
		}
		// Kein UnregisterClassW: die registrierte Klasse pinnt die DLL, solange das Programm laeuft. Damit
		// kann kein Fenster mehr in entladenen Code zeigen, egal welche Reihenfolge die DAW wählt.
	}
};
using State = std::shared_ptr<ViewState>;

// --- Dateien -----------------------------------------------------------------
constexpr size_t kMaxFile = 32u << 20;

bool readFile (const std::wstring& p, Bytes& out)
{
	HANDLE h = CreateFileW (p.c_str (), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER n {};
	bool ok = GetFileSizeEx (h, &n) && n.QuadPart >= 14 && n.QuadPart <= (LONGLONG)kMaxFile;
	if (ok) { DWORD got = 0; out.resize ((size_t)n.QuadPart); ok = ReadFile (h, out.data (), (DWORD)out.size (), &got, nullptr) && got == out.size (); }
	CloseHandle (h);
	return ok;
}
bool writeFile (const std::wstring& p, const Bytes& b)
{
	HANDLE h = CreateFileW (p.c_str (), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (h == INVALID_HANDLE_VALUE) return false;
	DWORD n = 0;
	bool ok = WriteFile (h, b.data (), (DWORD)b.size (), &n, nullptr) && n == b.size ();
	return CloseHandle (h) && ok;
}
bool loadPath (ViewState& st, const std::wstring& p) { Bytes b; return readFile (p, b) && st.model->load (b.data (), b.size (), stem (p)); }

void loaded (ViewState& st, bool ok)
{
	if (ok) { st.ui.clearMessage (); st.changed (); } else st.ui.setMessage ("Darin sind keine MIDI-Noten enthalten", "No MIDI notes found");
	st.redraw ();
}

std::wstring askPath (ViewState& st, bool save, const std::wstring& name, const wchar_t* filter, const wchar_t* ext)
{
	std::vector<wchar_t> buf (32768, 0);
	std::copy_n (name.begin (), std::min (name.size (), buf.size () - 1), buf.begin ());
	OPENFILENAMEW o {};
	o.lStructSize = sizeof o;
	o.hwndOwner = GetAncestor (st.hwnd, GA_ROOT);
	o.lpstrFilter = filter; o.lpstrDefExt = ext;
	o.lpstrFile = buf.data (); o.nMaxFile = (DWORD)buf.size ();
	o.Flags = OFN_NOCHANGEDIR | OFN_HIDEREADONLY | (save ? OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST : OFN_FILEMUSTEXIST);
	return (save ? GetSaveFileNameW (&o) : GetOpenFileNameW (&o)) ? std::wstring (buf.data ()) : std::wstring ();
}
const wchar_t* midiFilter (ViewState& st)
{
	return st.model->settings ().lang ? L"MIDI files (*.mid)\0*.mid;*.midi;*.smf\0All files\0*.*\0" : L"MIDI-Dateien (*.mid)\0*.mid;*.midi;*.smf\0Alle Dateien\0*.*\0";
}
const wchar_t* setFilter (ViewState& st)
{
	return st.model->settings ().lang ? L"Akkordfinder settings\0*.akkordfinder\0All files\0*.*\0" : L"Akkordfinder-Einstellungen\0*.akkordfinder\0Alle Dateien\0*.*\0";
}

// --- Ziehen aus dem Plugin -------------------------------------------------------
template <class I> struct Com : I { // minimale COM-Basis fuer genau eine Schnittstelle
	LONG ref = 1;
	virtual ~Com () = default;
	STDMETHODIMP QueryInterface (REFIID id, void** p) override
	{
		if (!p) return E_POINTER;
		if (id == IID_IUnknown || id == __uuidof (I)) { *p = static_cast<I*> (this); this->AddRef (); return S_OK; }
		*p = nullptr;
		return E_NOINTERFACE;
	}
	STDMETHODIMP_(ULONG) AddRef () override { return (ULONG)InterlockedIncrement (&ref); }
	STDMETHODIMP_(ULONG) Release () override { LONG n = InterlockedDecrement (&ref); if (!n) delete this; return (ULONG)n; }
};

struct FileData final : Com<IDataObject> {
	std::wstring path;
	explicit FileData (std::wstring p) : path (std::move (p)) {}
	static FORMATETC format () { return {CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; }
	STDMETHODIMP QueryGetData (FORMATETC* f) override
	{
		if (!f) return E_POINTER;
		return f->cfFormat == CF_HDROP && (f->tymed & TYMED_HGLOBAL) && f->dwAspect == DVASPECT_CONTENT ? S_OK : DV_E_FORMATETC;
	}
	STDMETHODIMP GetData (FORMATETC* f, STGMEDIUM* m) override
	{
		if (!m) return E_POINTER;
		if (HRESULT hr = QueryGetData (f)) return hr;
		const size_t n = sizeof (DROPFILES) + (path.size () + 2) * sizeof (wchar_t);
		HGLOBAL h = GlobalAlloc (GMEM_MOVEABLE | GMEM_ZEROINIT, n);
		if (!h) return E_OUTOFMEMORY;
		auto* d = static_cast<DROPFILES*> (GlobalLock (h));
		d->pFiles = sizeof (DROPFILES); d->fWide = TRUE;
		memcpy (reinterpret_cast<char*> (d) + sizeof (DROPFILES), path.data (), path.size () * sizeof (wchar_t));
		GlobalUnlock (h);
		*m = STGMEDIUM {};
		m->tymed = TYMED_HGLOBAL; m->hGlobal = h;
		return S_OK;
	}
	STDMETHODIMP EnumFormatEtc (DWORD dir, IEnumFORMATETC** e) override
	{
		if (dir != DATADIR_GET) { if (e) *e = nullptr; return E_NOTIMPL; }
		FORMATETC f = format ();
		return SHCreateStdEnumFmtEtc (1, &f, e);
	}
	STDMETHODIMP GetDataHere (FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; }
	STDMETHODIMP GetCanonicalFormatEtc (FORMATETC*, FORMATETC* o) override { if (o) o->ptd = nullptr; return E_NOTIMPL; }
	STDMETHODIMP SetData (FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; }
	STDMETHODIMP DAdvise (FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return OLE_E_ADVISENOTSUPPORTED; }
	STDMETHODIMP DUnadvise (DWORD) override { return OLE_E_ADVISENOTSUPPORTED; }
	STDMETHODIMP EnumDAdvise (IEnumSTATDATA**) override { return OLE_E_ADVISENOTSUPPORTED; }
};
struct DropSource final : Com<IDropSource> {
	STDMETHODIMP QueryContinueDrag (BOOL esc, DWORD keys) override { return esc ? DRAGDROP_S_CANCEL : keys & MK_LBUTTON ? S_OK : DRAGDROP_S_DROP; }
	STDMETHODIMP GiveFeedback (DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }
};

std::wstring tempFile (const std::string& name) // eigener Ordner je Vorgang: die DAW darf auch verzoegert lesen
{
	wchar_t base[MAX_PATH + 2] = {}, id[64] = {};
	GetTempPathW (MAX_PATH + 1, base);
	GUID g; CoCreateGuid (&g);
	StringFromGUID2 (g, id, 64);
	std::wstring d = std::wstring (base) + L"Akkordfinder";
	CreateDirectoryW (d.c_str (), nullptr);
	d += L"\\" + std::wstring (id);
	CreateDirectoryW (d.c_str (), nullptr);
	return d + L"\\" + wide (name);
}

void beginDrag (const State& st)
{
	std::wstring p = tempFile (st->model->exportName ());
	if (!writeFile (p, st->model->midi ())) { st->ui.setMessage ("MIDI-Datei konnte nicht erzeugt werden", "Could not create the MIDI file"); st->redraw (); return; }
	ReleaseCapture ();
	auto* data = new FileData (p);
	auto* src = new DropSource;
	DWORD effect = 0;
	st->dragging = true;
	DoDragDrop (data, src, DROPEFFECT_COPY, &effect);
	st->dragging = false;
	src->Release ();
	data->Release ();
}

// --- Ziehen in das Plugin ----------------------------------------------------------
bool mediumBytes (STGMEDIUM& m, Bytes& out)
{
	out.clear ();
	if (m.tymed == TYMED_HGLOBAL && m.hGlobal) {
		size_t n = GlobalSize (m.hGlobal);
		if (n < 14 || n > kMaxFile) return false;
		if (auto* p = static_cast<const uint8_t*> (GlobalLock (m.hGlobal))) { out.assign (p, p + n); GlobalUnlock (m.hGlobal); }
	} else if (m.tymed == TYMED_ISTREAM && m.pstm) {
		LARGE_INTEGER zero {};
		m.pstm->Seek (zero, STREAM_SEEK_SET, nullptr);
		uint8_t buf[8192]; ULONG n = 0;
		while (SUCCEEDED (m.pstm->Read (buf, sizeof buf, &n)) && n && out.size () <= kMaxFile) out.insert (out.end (), buf, buf + n);
	}
	return out.size () >= 14 && out.size () <= kMaxFile;
}

bool loadFrom (ViewState& st, IDataObject* d)
{
	bool ok = false;
	// 1. Dateien
	FORMATETC f = FileData::format ();
	STGMEDIUM m {};
	if (SUCCEEDED (d->GetData (&f, &m))) {
		HDROP h = static_cast<HDROP> (m.hGlobal);
		for (UINT i = 0, n = DragQueryFileW (h, 0xffffffff, nullptr, 0); i < n && !ok; ++i) {
			std::wstring p (DragQueryFileW (h, i, nullptr, 0) + 1, 0);
			DragQueryFileW (h, i, &p[0], (UINT)p.size ());
			p.pop_back ();
			ok = loadPath (st, p);
		}
		ReleaseStgMedium (&m);
	}
	if (ok) return true;
	// 2. virtuelle Dateien: die DAW liefert den Inhalt erst beim Ablegen
	const auto cfDesc = (CLIPFORMAT)RegisterClipboardFormatW (L"FileGroupDescriptorW"), cfCont = (CLIPFORMAT)RegisterClipboardFormatW (L"FileContents");
	Bytes b;
	f = {cfDesc, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL}; m = STGMEDIUM {};
	if (SUCCEEDED (d->GetData (&f, &m))) {
		if (auto* g = static_cast<FILEGROUPDESCRIPTORW*> (GlobalLock (m.hGlobal))) {
			const size_t room = GlobalSize (m.hGlobal);
			for (UINT i = 0; i < g->cItems && i < 64 && !ok && offsetof (FILEGROUPDESCRIPTORW, fgd) + (i + 1) * sizeof (FILEDESCRIPTORW) <= room; ++i) {
				FORMATETC c {cfCont, nullptr, DVASPECT_CONTENT, (LONG)i, TYMED_ISTREAM | TYMED_HGLOBAL};
				STGMEDIUM cm {};
				if (FAILED (d->GetData (&c, &cm))) continue;
				if (mediumBytes (cm, b)) { std::wstring n (g->fgd[i].cFileName, wcsnlen (g->fgd[i].cFileName, MAX_PATH)); ok = st.model->load (b.data (), b.size (), stem (n)); }
				ReleaseStgMedium (&cm);
			}
			GlobalUnlock (m.hGlobal);
		}
		ReleaseStgMedium (&m);
	}
	if (ok) return true;
	// 3. MIDI-Rohdaten unter einem beliebigen Format
	IEnumFORMATETC* e = nullptr;
	if (SUCCEEDED (d->EnumFormatEtc (DATADIR_GET, &e)) && e) {
		FORMATETC x {};
		for (int i = 0; i < 64 && !ok && e->Next (1, &x, nullptr) == S_OK; ++i) {
			if (x.ptd) CoTaskMemFree (x.ptd);
			x.ptd = nullptr;
			if (!(x.tymed & (TYMED_HGLOBAL | TYMED_ISTREAM)) || x.cfFormat == CF_HDROP || x.cfFormat == cfDesc) continue;
			x.tymed &= TYMED_HGLOBAL | TYMED_ISTREAM;
			m = STGMEDIUM {};
			if (FAILED (d->GetData (&x, &m))) continue;
			if (mediumBytes (m, b)) ok = st.model->load (b.data (), b.size (), "MIDI-Clip");
			ReleaseStgMedium (&m);
		}
		e->Release ();
	}
	return ok;
}

struct DropTarget final : Com<IDropTarget> {
	std::weak_ptr<ViewState> ws;
	explicit DropTarget (const State& s) : ws (s) {}
	static DWORD pick (const State& s, DWORD allowed) // nie MOVE: das wuerde den Part im Projekt loeschen
	{
		if (!s || s->dragging || !s->attachedFlag) return DROPEFFECT_NONE; // abgekoppeltes Zombie-Fenster nimmt nichts mehr an
		return allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : allowed & DROPEFFECT_LINK ? DROPEFFECT_LINK : DROPEFFECT_NONE;
	}
	STDMETHODIMP DragEnter (IDataObject*, DWORD, POINTL, DWORD* fx) override
	{
		State s = ws.lock ();
		*fx = pick (s, *fx);
		if (s) { s->ui.setDropHover (*fx != 0); s->redraw (); }
		return S_OK;
	}
	STDMETHODIMP DragOver (DWORD, POINTL, DWORD* fx) override { *fx = pick (ws.lock (), *fx); return S_OK; }
	STDMETHODIMP DragLeave () override { if (State s = ws.lock ()) { s->ui.setDropHover (false); s->redraw (); } return S_OK; }
	STDMETHODIMP Drop (IDataObject* d, DWORD, POINTL, DWORD* fx) override
	{
		State s = ws.lock ();
		*fx = pick (s, *fx);
		if (!s) return S_OK;
		s->ui.setDropHover (false);
		if (*fx && d) loaded (*s, loadFrom (*s, d));
		s->redraw ();
		return S_OK;
	}
};

// --- Eingaben --------------------------------------------------------------------------
void updateFocus (ViewState& st, bool mayTake) // Tastatur nur bei offenem Akkord-Editor, sonst gehoert sie der DAW
{
	if (!st.hwnd) return;
	const bool have = GetFocus () == st.hwnd;
	if (st.ui.editing () && !have && mayTake) SetFocus (st.hwnd);
	else if (!st.ui.editing () && have) SetFocus (GetParent (st.hwnd));
}
bool arrowKey (ViewState& st, int dir) // dieselbe Taste kann ueber den Host und das Fenster kommen
{
	if (!st.ui.editing ()) return false;
	const LONG t = GetMessageTime ();
	if (st.keySeen && t == st.keyTime) return true;
	if (!st.ui.moveFocus (dir)) return false;
	st.keySeen = true; st.keyTime = t;
	st.redraw ();
	return true;
}

void perform (const State& st, Action a)
{
	// Nach removed()/View-Release sind plugFrame, requestSize und changed (Listener der DAW) nicht mehr
	// gueltig; das Zombie-Fenster darf dann keine Host-Rueckrufe und keine Dialoge mehr ausloesen.
	if (!st->attachedFlag) { st->redraw (); return; }
	st->redraw ();
	updateFocus (*st, true);
	switch (a) {
		case Action::OpenFile: {
			std::wstring p = askPath (*st, false, L"", midiFilter (*st), L"mid");
			if (!p.empty () && st->hwnd) loaded (*st, loadPath (*st, p));
			break;
		}
		case Action::SaveFile: {
			std::wstring p = askPath (*st, true, wide (st->model->exportName ()), midiFilter (*st), L"mid");
			if (p.empty () || !st->hwnd) break;
			if (writeFile (p, st->model->midi ())) st->ui.setMessage ("Datei gesichert", "File saved"); else st->ui.setMessage ("Datei konnte nicht gesichert werden", "Could not save the file");
			break;
		}
		case Action::SaveSettings: {
			std::wstring p = askPath (*st, true, wide (st->ui.tr ("Meine Einstellungen.akkordfinder", "My settings.akkordfinder")), setFilter (*st), L"akkordfinder");
			if (p.empty () || !st->hwnd) break;
			if (st->model->saveSettings (utf8 (p))) st->ui.setMessage ("Einstellungen gespeichert", "Settings saved"); else st->ui.setMessage ("Speichern fehlgeschlagen", "Could not save");
			break;
		}
		case Action::LoadSettings: {
			std::wstring p = askPath (*st, false, L"", setFilter (*st), L"akkordfinder");
			if (p.empty () || !st->hwnd) break;
			const int w0 = st->model->viewW, h0 = st->model->viewH;
			const bool ok = st->model->loadSettings (utf8 (p));
			if (ok) st->ui.setMessage ("Einstellungen geladen", "Settings loaded"); else st->ui.setMessage ("Keine Akkordfinder-Einstellungen", "Not an Akkordfinder settings file");
			const int w = st->model->viewW, h = st->model->viewH;
			st->model->viewW = w0; st->model->viewH = h0; // gilt erst, wenn der Host die Groesse annimmt
			if (ok) { st->changed (); st->requestSize (-w, -h); }
			break;
		}
		case Action::BeginDrag: beginDrag (st); break;
		case Action::OpenUpdates: ShellExecuteW (st->hwnd, L"open", L"" AKF_UPDATE_URL, nullptr, nullptr, SW_SHOWNORMAL); break;
		case Action::Changed: st->changed (); break;
		case Action::None: break;
	}
	st->redraw ();
}

void paint (ViewState& st, HWND h)
{
	PAINTSTRUCT ps;
	HDC dc = BeginPaint (h, &ps);
	RECT rc; GetClientRect (h, &rc);
	if (rc.right > 0 && rc.bottom > 0) {
		HDC mem = CreateCompatibleDC (dc);
		HBITMAP bmp = CreateCompatibleBitmap (dc, rc.right, rc.bottom);
		HGDIOBJ old = SelectObject (mem, bmp);
		{
			Gdiplus::Graphics g (mem);
			g.SetSmoothingMode (Gdiplus::SmoothingModeAntiAlias);
			g.SetPixelOffsetMode (Gdiplus::PixelOffsetModeHalf);
			g.SetTextRenderingHint (Gdiplus::TextRenderingHintClearTypeGridFit);
			g.ScaleTransform ((Gdiplus::REAL)st.ui.scale (), (Gdiplus::REAL)st.ui.scale ());
			GdiCanvas c (g, *st.gdi);
			st.ui.draw (c);
		}
		BitBlt (dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
		SelectObject (mem, old);
		DeleteObject (bmp);
		DeleteDC (mem);
	}
	EndPaint (h, &ps);
}

LRESULT CALLBACK wndProc (HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
	auto* raw = reinterpret_cast<ViewState*> (GetWindowLongPtrW (h, GWLP_USERDATA));
	if (!raw) return DefWindowProcW (h, msg, wp, lp);
	State st = raw->shared_from_this (); // Dialoge und Ziehen koennen das Fenster ueberleben
	Ui& ui = st->ui;
	const double s = ui.scale (), x = GET_X_LPARAM (lp) / s, y = GET_Y_LPARAM (lp) / s;
	switch (msg) {
		case WM_ERASEBKGND: return 1;
		case WM_NCDESTROY: { // einziger Raeumpunkt: laeuft garantiert auf dem Fenster-Thread, wenn es laeuft
			if (st->cleaned.exchange (true)) return DefWindowProcW (h, msg, wp, lp); // idempotent
			SetWindowLongPtrW (h, GWLP_USERDATA, 0); // keine Folgenachrichten mehr an einen ViewState
			RevokeDragDrop (h);
			st->attachedFlag = false;
			st->hwnd = nullptr;
			st->self_.reset (); // loest den Self-Zyklus: ViewState darf jetzt weg
			LRESULT r = DefWindowProcW (h, msg, wp, lp); // Fenster erst fertig zerstoeren
			st->releaseResources (); // haelt sich ueber das shared-Handle 'st' bis hierher lebendig; UnregisterClass entfaellt komplett
			return r;
		}
		case WM_PAINT: paint (*st, h); return 0;
		case WM_TIMER:
			if (ui.tick ()) st->redraw ();
			if (st->attachedFlag) updateFocus (*st, false); // Fokusarbeit ist Sache der DAW-Beziehung, nicht des Zombie-Fensters
			return 0;
		case WM_MOUSEACTIVATE: return MA_ACTIVATE;
		case WM_LBUTTONDOWN:
			SetCapture (h);
			st->resizing = st->attachedFlag && ui.gripRect ().has (x, y); // ohne anhaengiges View darf requestSize (faengt die View-This) nicht aufgerufen werden
			if (st->resizing) { RECT r; GetClientRect (h, &r); GetCursorPos (&st->start); st->w0 = r.right; st->h0 = r.bottom; }
			else perform (st, ui.mouseDown (x, y));
			return 0;
		case WM_LBUTTONUP:
			if (GetCapture () == h) ReleaseCapture ();
			if (st->resizing) st->resizing = false; else perform (st, ui.mouseUp (x, y));
			return 0;
		case WM_MOUSEMOVE:
			if (wp & MK_LBUTTON) {
				if (st->resizing) { POINT p; GetCursorPos (&p); st->requestSize (st->w0 + p.x - st->start.x, st->h0 + p.y - st->start.y); return 0; }
				if (Action a = ui.mouseDragged (x, y); a != Action::None) perform (st, a);
				return 0;
			}
			if (!st->tracking) { TRACKMOUSEEVENT t {sizeof t, TME_LEAVE, h, 0}; st->tracking = TrackMouseEvent (&t); }
			if (ui.mouseMoved (x, y)) st->redraw ();
			SetCursor (LoadCursor (nullptr, ui.overBorder () ? IDC_SIZEWE : ui.gripRect ().has (x, y) ? IDC_SIZENWSE : IDC_ARROW));
			return 0;
		case WM_MOUSELEAVE:
			st->tracking = false;
			if (ui.mouseMoved (-1, -1)) st->redraw ();
			return 0;
		case WM_SETCURSOR: if (LOWORD (lp) == HTCLIENT) return TRUE; break; // setzt WM_MOUSEMOVE
		case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: {
			POINT p {GET_X_LPARAM (lp), GET_Y_LPARAM (lp)};
			ScreenToClient (h, &p);
			const double d = GET_WHEEL_DELTA_WPARAM (wp) / 120.0;
			// Strg + Mausrad: so meldet Windows auch die Pinch-Geste von Touchpads
			bool re = msg == WM_MOUSEWHEEL && (GET_KEYSTATE_WPARAM (wp) & MK_CONTROL) ? ui.magnify (p.x / s, p.y / s, std::exp (d * .18) - 1)
			        : msg == WM_MOUSEWHEEL ? ui.wheel (0, d * 60) : ui.wheel (-d * 60, 0);
			if (re) st->redraw ();
			return 0;
		}
		case WM_MBUTTONUP: if (ui.resetZoom (x, y)) st->redraw (); return 0;
		case WM_GETDLGCODE: return ui.editing () ? DLGC_WANTARROWS : 0;
		case WM_KEYDOWN:
			if ((wp == VK_LEFT || wp == VK_RIGHT) && GetKeyState (VK_SHIFT) >= 0 && GetKeyState (VK_CONTROL) >= 0 && GetKeyState (VK_MENU) >= 0
			    && arrowKey (*st, wp == VK_LEFT ? -1 : 1)) return 0;
			[[fallthrough]];
		case WM_KEYUP: case WM_CHAR: case WM_SYSKEYDOWN: case WM_SYSKEYUP:
			if (HWND p = GetParent (h)) return SendMessageW (p, msg, wp, lp); // alles andere an die DAW
			break;
		default: break;
	}
	return DefWindowProcW (h, msg, wp, lp);
}

HINSTANCE module ()
{
	HMODULE m = nullptr;
	GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR> (&module), &m);
	return m;
}
std::wstring className () { wchar_t b[64]; swprintf (b, 64, L"AkkordfinderView_%p", (void*)module ()); return b; }

// Die Fensterklasse wird GENAU EINMAL registriert und niemals wieder deregistriert:
// Eine registrierte Klasse haelt die DLL laut Windows fest im Speicher. Zusammen mit dem
// expliziten Pin unten kann die DAW die DLL nie entladen, waehrend noch Fenster/Nachrichten
// unserer Klasse laufen - die klassische Zombie-Fenster->entladener-Code-Kaskade ist damit
// konstruktiv ausgeschlossen, unabhaengig von Thread und Aufruflage der DAW.
std::once_flag classOnce;
bool classOk = false;
void registerClass ()
{
	std::call_once (classOnce, [] {
		WNDCLASSW wc {};
		std::wstring n = className ();
		wc.lpfnWndProc = wndProc; wc.hInstance = module (); wc.lpszClassName = n.c_str ();
		classOk = RegisterClassW (&wc) != 0;
	});
}
// Zweite Pin-Sicherung: ohne UNCHANGED_REFCOUNT erhoeht GetModuleHandleExW den Ladezaehler der DLL
// dauerhaft (es gibt bewusst kein Gegenstueck per FreeLibrary). FreeLibrary der DAW schlaegt dann
// fehl, solange das Programm laeuft - das ist gewollt und kein Fehler.
void pinModule ()
{
	static std::once_flag once;
	std::call_once (once, [] {
		HMODULE m = nullptr;
		GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR> (&once), &m);
	});
}

class WinPlugView : public Steinberg::CPluginView, public Steinberg::IPlugViewContentScaleSupport {
public:
	WinPlugView (std::shared_ptr<Model> m, std::function<void ()> ch) : st_ (std::make_shared<ViewState> (std::move (m), std::move (ch)))
	{
		st_->requestSize = [this] (int w, int h) { // negativ: logische Groesse, sonst Pixel
			if (w < 0) { w = px (-w); h = px (-h); }
			clamp (w, h);
			Steinberg::ViewRect r (0, 0, w, h);
			if (plugFrame && (w != rect.getWidth () || h != rect.getHeight ())) plugFrame->resizeView (this, &r);
		};
		apply (px (st_->model->viewW), px (st_->model->viewH));
	}
	~WinPlugView () override { st_->attachedFlag = false; } // requestSize/changed faengt diese View-This - ab hier nichts damit mehr aufrufen

	Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString t) SMTG_OVERRIDE { return t && strcmp (t, Steinberg::kPlatformTypeHWND) == 0 ? Steinberg::kResultTrue : Steinberg::kResultFalse; }
	Steinberg::tresult PLUGIN_API canResize () SMTG_OVERRIDE { return Steinberg::kResultTrue; }
	Steinberg::tresult PLUGIN_API checkSizeConstraint (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		int w = r->getWidth (), h = r->getHeight ();
		clamp (w, h);
		r->right = r->left + w; r->bottom = r->top + h;
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API onSize (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		apply (r->getWidth (), r->getHeight ());
		return Steinberg::kResultTrue;
	}
	// Windows-Anzeigeskalierung (125 %, 150 % ...). Gespeichert wird immer die logische Groesse.
	Steinberg::tresult PLUGIN_API setContentScaleFactor (ScaleFactor f) SMTG_OVERRIDE
	{
		if (!(f >= .5f && f <= 8.f)) return Steinberg::kInvalidArgument;
		if (std::fabs (f - factor_) < 1e-3) return Steinberg::kResultTrue;
		const int w = st_->model->viewW, h = st_->model->viewH;
		factor_ = f;
		if (st_->hwnd && plugFrame) st_->requestSize (-w, -h);
		else apply (px (w), px (h));
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API attached (void* parent, Steinberg::FIDString type) SMTG_OVERRIDE
	{
		if (!parent || isPlatformTypeSupported (type) != Steinberg::kResultTrue) return Steinberg::kResultFalse;
		if (HWND old = st_->hwnd) { // Re-Attach derselben View (Editor erneut geoeffnet):
			if (IsWindow (old) && GetWindowThreadProcessId (old, nullptr) != GetCurrentThreadId ()) return Steinberg::kResultFalse; // altes Fenster gehoert einem anderen Thread: lieber ablehnen als zwei Fenster riskieren
			if (IsWindow (old)) DestroyWindow (old); // selber Thread: WM_NCDESTROY laeuft synchron und raeumt das alte Fenster vollstaendig
		}
		st_->ole = SUCCEEDED (OleInitialize (nullptr));
		st_->thread = GetCurrentThreadId ();
		pinModule ();     // DLL dauerhaft erhoht: Entladen mit offenen Fenstern/Klasse kann nicht mehr schiefgehen
		registerClass (); // genau einmal, wird nie deregistriert
		if (!classOk) { st_->releaseResources (); return Steinberg::kResultFalse; } // noch kein Fenster: hier direkt aufraeumen
		st_->cleaned = false; // derselbe ViewState kann nach einem Re-Attach ein neues Fenster bekommen
		st_->gdi = std::make_unique<Gdi> ();
		HWND h = CreateWindowExW (0, className ().c_str (), L"Akkordfinder", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, rect.getWidth (), rect.getHeight (),
		                          static_cast<HWND> (parent), nullptr, module (), nullptr);
		if (!h) { st_->releaseResources (); return Steinberg::kResultFalse; } // noch kein Fenster: hier direkt aufraeumen
		st_->hwnd = h;
		st_->self_ = st_;    // Self-Zyklus: ViewState ueberlebt das View-Release; USERDATA zeigt nie auf einen freigegebenen ViewState,
		st_->attachedFlag = true; // solange das Fenster lebt. Raeumen uebernimmt ausschliesslich WM_NCDESTROY.
		SetWindowLongPtrW (h, GWLP_USERDATA, reinterpret_cast<LONG_PTR> (st_.get ()));
		auto* t = new DropTarget (st_);
		RegisterDragDrop (h, t);
		t->Release ();
		SetTimer (h, 1, 1000 / Ui::kFps, nullptr);
		return CPluginView::attached (parent, type);
	}
	Steinberg::tresult PLUGIN_API removed () SMTG_OVERRIDE
	{
		st_->attachedFlag = false; // Zombie-Fenster darf keine Host-Rueckrufe/Dialoge mehr ausloesen
		return CPluginView::removed ();
	}
	Steinberg::tresult PLUGIN_API onKeyDown (Steinberg::char16, Steinberg::int16 code, Steinberg::int16 mods) SMTG_OVERRIDE
	{
		if (!st_->hwnd || !st_->attachedFlag || mods || (code != Steinberg::KEY_LEFT && code != Steinberg::KEY_RIGHT)) return Steinberg::kResultFalse;
		return arrowKey (*st_, code == Steinberg::KEY_LEFT ? -1 : 1) ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}
	Steinberg::tresult PLUGIN_API onKeyUp (Steinberg::char16, Steinberg::int16 code, Steinberg::int16 mods) SMTG_OVERRIDE
	{
		return st_->ui.editing () && !mods && (code == Steinberg::KEY_LEFT || code == Steinberg::KEY_RIGHT) ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}

	OBJ_METHODS (WinPlugView, CPluginView)
	DEFINE_INTERFACES
		DEF_INTERFACE (Steinberg::IPlugViewContentScaleSupport)
	END_DEFINE_INTERFACES (CPluginView)
	REFCOUNT_METHODS (CPluginView)
private:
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
		rect = Steinberg::ViewRect (0, 0, w, h);
		st_->model->viewW = (int)std::lround (w / factor_); st_->model->viewH = (int)std::lround (h / factor_);
		st_->ui.setSize (w, h);
		if (st_->hwnd) { SetWindowPos (st_->hwnd, nullptr, 0, 0, w, h, SWP_NOZORDER | SWP_NOACTIVATE); st_->redraw (); }
	}
	void detach ()
	{
		// FIX #2: bewusst leer. Das Fenster gehoert der DAW; es ueberlebt das View-Release ("Zombie"), und das
		// ist sicher, weil USERDATA per Self-Zyklus nie auf einen freigegebenen ViewState zeigt und attachedFlag
		// alle Host-seitigen Aktionen abschaltet. Ein DestroyWindow/PostMessage von hier schlaegt je nach
		// Aufrufer-Thread still fehl (fremder Thread) oder wird nie abgearbeitet (Thread ohne Nachrichten-
		// pumpe, z.B. Reaper-Scan-Worker) - beides fuehrte zu Haengern bzw. Zombie-Fenster in entladenem Code.
		// Aufraeumen passiert ausschliesslich in WM_NCDESTROY auf dem Fenster-Thread.
	}
	State st_;
	double factor_ = 1;
};

} // namespace

Steinberg::IPlugView* createPlugView (std::shared_ptr<Model> model, std::function<void ()> onChanged)
{
	return new WinPlugView (std::move (model), std::move (onChanged));
}

} // namespace akf
