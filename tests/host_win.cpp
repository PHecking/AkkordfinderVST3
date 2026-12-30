// Kleiner VST3-Host fuer Windows (auch unter Wine): laedt das Plugin, bedient Fenster, Tastatur und Drag & Drop.
#define NOMINMAX
#include "../src/model.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/base/keycodes.h"
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <cstdio>
#include <thread>
using namespace Steinberg; using namespace Steinberg::Vst;
int bad = 0;
void ck (const char* n, const std::string& g, const std::string& e) { bool ok = g == e; bad += !ok; printf ("%s %s: %s%s%s\n", ok ? "ok  " : "FAIL", n, g.c_str (), ok ? "" : "   erwartet ", ok ? "" : e.c_str ()); fflush (stdout); }
std::string to_string8 (const std::wstring& w) { std::string s (w.size () * 4, 0); int n = WideCharToMultiByte (CP_UTF8, 0, w.c_str (), -1, s.data (), (int)s.size (), 0, 0); s.resize (n > 0 ? n - 1 : 0); return s; }
void pump (int ms = 60) { DWORD t = GetTickCount (); MSG m; do { while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); } Sleep (2); } while ((int)(GetTickCount () - t) < ms); }
void shot (HWND h, const char* f)
{
	pump (); RECT r; GetClientRect (h, &r); HDC d = GetDC (h), m = CreateCompatibleDC (d); BITMAPINFO bi {}; bi.bmiHeader = {sizeof (BITMAPINFOHEADER), r.right, r.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0}; void* px; HBITMAP b = CreateDIBSection (d, &bi, DIB_RGB_COLORS, &px, nullptr, 0); SelectObject (m, b); BitBlt (m, 0, 0, r.right, r.bottom, d, 0, 0, SRCCOPY); GdiFlush ();
	BITMAPFILEHEADER fh {0x4d42, (DWORD)(54 + r.right * r.bottom * 4), 0, 0, 54}; FILE* o = fopen (f, "wb"); fwrite (&fh, 14, 1, o); fwrite (&bi.bmiHeader, 40, 1, o); fwrite (px, 4, (size_t)(r.right * r.bottom), o); fclose (o); DeleteDC (m); DeleteObject (b); ReleaseDC (h, d);
}
struct Frame : IPlugFrame {
	HWND top; tresult PLUGIN_API resizeView (IPlugView* v, ViewRect* r) override { SetWindowPos (top, nullptr, 0, 0, r->getWidth (), r->getHeight (), SWP_NOMOVE | SWP_NOZORDER); return v->onSize (r); }
	tresult PLUGIN_API queryInterface (const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef () override { return 1; } uint32 PLUGIN_API release () override { return 1; }
};
struct Data : IDataObject { // liefert MIDI als Datei, virtuelle Datei oder Rohdaten
	LONG ref = 1; int mode; akf::Bytes b; std::wstring path; CLIPFORMAT cd = (CLIPFORMAT)RegisterClipboardFormatW (L"FileGroupDescriptorW"), cc = (CLIPFORMAT)RegisterClipboardFormatW (L"FileContents"), cr = (CLIPFORMAT)RegisterClipboardFormatW (L"DAW MIDI");
	Data (int m, akf::Bytes d, std::wstring p) : mode (m), b (std::move (d)), path (std::move (p)) {}
	static HGLOBAL mem (const void* p, size_t n) { HGLOBAL h = GlobalAlloc (GMEM_MOVEABLE | GMEM_ZEROINIT, n); memcpy (GlobalLock (h), p, n); GlobalUnlock (h); return h; }
	STDMETHODIMP QueryInterface (REFIID, void** o) override { *o = nullptr; return E_NOINTERFACE; } STDMETHODIMP_(ULONG) AddRef () override { return (ULONG)++ref; } STDMETHODIMP_(ULONG) Release () override { return (ULONG)--ref; }
	STDMETHODIMP GetData (FORMATETC* f, STGMEDIUM* m) override
	{
		*m = STGMEDIUM {}; m->tymed = TYMED_HGLOBAL;
		if (mode == 0 && f->cfFormat == CF_HDROP) { std::vector<char> v (sizeof (DROPFILES) + (path.size () + 2) * 2); auto* d = (DROPFILES*)v.data (); d->pFiles = sizeof (DROPFILES); d->fWide = TRUE; memcpy (v.data () + sizeof (DROPFILES), path.data (), path.size () * 2); m->hGlobal = mem (v.data (), v.size ()); return S_OK; }
		if (mode == 1 && f->cfFormat == cd) { FILEGROUPDESCRIPTORW g {}; g.cItems = 1; wcscpy (g.fgd[0].cFileName, L"Klavier.mid"); m->hGlobal = mem (&g, sizeof g); return S_OK; }
		if (mode == 1 && f->cfFormat == cc && f->lindex == 0) { m->tymed = TYMED_ISTREAM; CreateStreamOnHGlobal (mem (b.data (), b.size ()), TRUE, &m->pstm); return S_OK; }
		if (mode == 2 && f->cfFormat == cr) { m->hGlobal = mem (b.data (), b.size ()); return S_OK; }
		return DV_E_FORMATETC;
	}
	STDMETHODIMP EnumFormatEtc (DWORD, IEnumFORMATETC** e) override { FORMATETC f[2] = {{mode == 0 ? (CLIPFORMAT)CF_HDROP : mode == 1 ? cd : cr, nullptr, 1, -1, TYMED_HGLOBAL}, {cc, nullptr, 1, 0, TYMED_ISTREAM}}; return SHCreateStdEnumFmtEtc (mode == 1 ? 2 : 1, f, e); }
	STDMETHODIMP GetDataHere (FORMATETC*, STGMEDIUM*) override { return E_NOTIMPL; } STDMETHODIMP QueryGetData (FORMATETC*) override { return S_OK; } STDMETHODIMP GetCanonicalFormatEtc (FORMATETC*, FORMATETC*) override { return E_NOTIMPL; } STDMETHODIMP SetData (FORMATETC*, STGMEDIUM*, BOOL) override { return E_NOTIMPL; } STDMETHODIMP DAdvise (FORMATETC*, DWORD, IAdviseSink*, DWORD*) override { return E_NOTIMPL; } STDMETHODIMP DUnadvise (DWORD) override { return E_NOTIMPL; } STDMETHODIMP EnumDAdvise (IEnumSTATDATA**) override { return E_NOTIMPL; }
};
struct Target : IDropTarget { // spielt das DAW-Projektfenster
	std::wstring got; STDMETHODIMP QueryInterface (REFIID i, void** o) override { *o = (i == IID_IUnknown || i == IID_IDropTarget) ? this : nullptr; return *o ? S_OK : E_NOINTERFACE; } STDMETHODIMP_(ULONG) AddRef () override { return 1; } STDMETHODIMP_(ULONG) Release () override { return 1; }
	STDMETHODIMP DragEnter (IDataObject*, DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; return S_OK; } STDMETHODIMP DragOver (DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; return S_OK; } STDMETHODIMP DragLeave () override { return S_OK; }
	STDMETHODIMP Drop (IDataObject* d, DWORD, POINTL, DWORD* e) override { *e = DROPEFFECT_COPY; FORMATETC f {CF_HDROP, nullptr, 1, -1, TYMED_HGLOBAL}; STGMEDIUM m; if (d->GetData (&f, &m) == S_OK) { wchar_t p[1024]; DragQueryFileW ((HDROP)m.hGlobal, 0, p, 1024); got = p; ReleaseStgMedium (&m); } return S_OK; }
};
int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0); OleInitialize (nullptr);
	// Idempotenz: der Vorlauf speichert am Ende Einstellungen (inkl. Sprache) in %APPDATA%\Akkordfinder -
	// ohne Putz waere der naechste Run nicht mehr beim Default ("Dateiname"-Check waer sprachabhaengig FAIL).
	{ std::wstring d = std::wstring (_wgetenv (L"APPDATA")) + L"\\Akkordfinder\\Standard.akkordfinder"; DeleteFileW (d.c_str ()); }
	HMODULE dll = LoadLibraryA (argc > 1 ? argv[1] : "Akkordfinder.vst3"); if (!dll) { printf ("LoadLibrary %lu\n", GetLastError ()); return 1; }
	((bool (*) ())GetProcAddress (dll, "InitDll")) (); auto* fac = ((IPluginFactory * (PLUGIN_API*)())GetProcAddress (dll, "GetPluginFactory")) (); PClassInfo ci; fac->getClassInfo (0, &ci);
	IComponent* c = nullptr; fac->createInstance (ci.cid, IComponent::iid, (void**)&c); c->initialize (nullptr); FUnknownPtr<IEditController> ec (c);
	auto state = [&] { MemoryStream ms; c->getState (&ms); akf::Model* m = new akf::Model; if (!m->loadState ((const uint8_t*)ms.getData (), (size_t)ms.getSize ())) printf ("Zustand defekt\n"); return m; };
	auto names = [&] { std::string r; auto* m = state (); for (auto& x : m->analysis ().chords) r += x.name + "@" + std::to_string ((int)x.on) + " "; delete m; return r; };
	WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"Host"; RegisterClassW (&wc);
	HWND top = CreateWindowExW (0, L"Host", L"Host", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 840, 470, nullptr, nullptr, wc.hInstance, nullptr);
	HWND daw = CreateWindowExW (0, L"Host", L"DAW", WS_POPUP | WS_VISIBLE, 0, 760, 400, 200, nullptr, nullptr, wc.hInstance, nullptr); Target tg; RegisterDragDrop (daw, &tg);
	IPlugView* v = ec->createView ("editor"); Frame fr; fr.top = top; v->setFrame (&fr); ck ("HWND", v->isPlatformTypeSupported ("HWND") == kResultTrue ? "ok" : "?", "ok");
	ck ("attached", v->attached (top, "HWND") == kResultTrue ? "ok" : "?", "ok"); HWND h = GetWindow (top, GW_CHILD); shot (h, "w1.bmp");
	// MIDI vorbereiten
	std::vector<akf::OutNote> on; int cs[4][4] = {{48,60,64,67},{45,60,64,69},{41,60,65,69},{44,60,63,68}}; for (int b = 0; b < 8; ++b) for (int p : cs[b % 4]) on.push_back ({b * 4., b * 4 + 3.9, p, 90}); akf::Bytes mid = akf::writeMidi (akf::Song {}, on, {}, "x", true);
	wchar_t tmp[MAX_PATH]; GetTempPathW (MAX_PATH, tmp); std::wstring file = std::wstring (tmp) + L"Tür & Stück.mid"; FILE* f = _wfopen (file.c_str (), L"wb"); fwrite (mid.data (), 1, mid.size (), f); fclose (f);
	auto* dt = (IDropTarget*)GetPropW (h, L"OleDropTargetInterface"); ck ("Drop-Ziel registriert", dt ? "ok" : "?", "ok");
	const char* all = "C@0 Am@4 F@8 As@12 C@16 Am@20 F@24 As@28 "; const char* what[] = {"Datei hineinziehen", "virtuelle Datei", "Rohdaten"};
	auto click = [&] (int x, int y) { SendMessageW (h, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM (x, y)); SendMessageW (h, WM_LBUTTONUP, 0, MAKELPARAM (x, y)); pump (40); };
	if (dt) for (int i = 0; i < 3; ++i) { click (660, 28); ck ("leer", names (), ""); Data d (i, mid, file); DWORD e = DROPEFFECT_COPY | DROPEFFECT_MOVE; dt->DragEnter (&d, MK_LBUTTON, {300, 150}, &e); if (i == 0) shot (h, "w2.bmp"); ck ("nur Kopieren", std::to_string (e), "1"); e = 3; dt->Drop (&d, 0, {300, 150}, &e); pump (40); ck (what[i], names (), all); auto* m = state (); if (i < 2) ck ("Name", m->song ().name, i ? "Klavier" : "T\xC3\xBCr & St\xC3\xBC" "ck"); delete m; ck ("Datenobjekt freigegeben", std::to_string (d.ref), "1"); }
	shot (h, "w3.bmp");
	{ LARGE_INTEGER f0, a0, b0; QueryPerformanceFrequency (&f0); QueryPerformanceCounter (&a0); for (int i = 0; i < 60; ++i) { InvalidateRect (h, nullptr, FALSE); UpdateWindow (h); } QueryPerformanceCounter (&b0); printf ("     Zeichenzeit je Bild: %.1f ms\n", 1000. * (double)(b0.QuadPart - a0.QuadPart) / (double)f0.QuadPart / 60); }
	// Editor, Pfeiltasten, Grenze ziehen
	click (70 + 6 * 23, 265); pump (); ck ("Tastaturfokus im Editor", GetFocus () == h ? "ok" : "?", "ok"); SendMessageW (h, WM_KEYDOWN, VK_RIGHT, 0); pump (40); shot (h, "w4.bmp"); click (110, 122); ck ("Pfeiltaste + Grundton", names (), "C@0 Am@4 C@8 As@12 C@16 Am@20 F@24 As@28 ");
	ck ("onKeyDown", v->onKeyDown (0, KEY_LEFT, 0) == kResultTrue && v->onKeyDown ('a', 0, 0) == kResultFalse ? "ok" : "?", "ok"); click (760, 97); pump (); ck ("Fokus zurueckgegeben", GetFocus () == h ? "?" : "ok", "ok"); ck ("Tasten gehoeren wieder der DAW", v->onKeyDown (0, KEY_LEFT, 0) == kResultFalse ? "ok" : "?", "ok");
	auto L = [] (int x, int y) { return MAKELPARAM (x, y); }; SendMessageW (h, WM_MOUSEMOVE, 0, L (70 + 93, 265)); SendMessageW (h, WM_LBUTTONDOWN, MK_LBUTTON, L (70 + 93, 265)); for (int i = 0; i <= 48; i += 4) SendMessageW (h, WM_MOUSEMOVE, MK_LBUTTON, L (70 + 93 + i, 265)); shot (h, "w5.bmp"); SendMessageW (h, WM_LBUTTONUP, 0, L (70 + 141, 265)); ck ("Grenze ziehen", names (), "C@0 Am@6 C@8 As@12 C@16 Am@20 F@24 As@28 ");
	// Zoom, Groesse, Skalierung
	POINT p {300, 150}; ClientToScreen (h, &p); for (int i = 0; i < 4; ++i) SendMessageW (h, WM_MOUSEWHEEL, MAKEWPARAM (MK_CONTROL, 120), MAKELPARAM (p.x, p.y)); shot (h, "w6.bmp"); SendMessageW (h, WM_MBUTTONUP, 0, L (300, 150));
	ViewRect r (0, 0, 1000, 560); v->onSize (&r); RECT rc; GetClientRect (h, &rc); ck ("onSize", std::to_string (rc.right) + "x" + std::to_string (rc.bottom), "1000x560"); r = ViewRect (0, 0, 100, 100); v->checkSizeConstraint (&r); ck ("Mindestgroesse", std::to_string (r.right) + "x" + std::to_string (r.bottom), "630x353");
	r = ViewRect (0, 0, 840, 470); v->onSize (&r); FUnknownPtr<IPlugViewContentScaleSupport> sc (v); ck ("Skalierung unterstuetzt", sc ? "ok" : "?", "ok"); if (sc) sc->setContentScaleFactor (1.5f); v->getSize (&r); GetClientRect (h, &rc); ck ("150 %", std::to_string (r.right) + "x" + std::to_string (rc.bottom), "1260x705"); shot (h, "w7.bmp"); { auto* m = state (); ck ("logische Groesse gespeichert", std::to_string (m->viewW), "840"); delete m; } if (sc) sc->setContentScaleFactor (1.f); pump ();
	// Herausziehen mit echten Mauseingaben
	auto mouse = [] (int x, int y, DWORD fl) { INPUT i {}; i.type = INPUT_MOUSE; i.mi.dx = (x * 65536 + GetSystemMetrics (SM_CXSCREEN) / 2) / GetSystemMetrics (SM_CXSCREEN); i.mi.dy = (y * 65536 + GetSystemMetrics (SM_CYSCREEN) / 2) / GetSystemMetrics (SM_CYSCREEN); i.mi.dwFlags = MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_MOVE | fl; SendInput (1, &i, sizeof i); Sleep (60); };
	std::thread mt ([&] { Sleep (200); mouse (700, 340, 0); mouse (700, 340, MOUSEEVENTF_LEFTDOWN); for (int i = 1; i <= 10; ++i) mouse (700 - 50 * i, 340 + 50 * i, 0); mouse (200, 860, 0); mouse (200, 860, 0); mouse (200, 860, MOUSEEVENTF_LEFTUP); }); pump (2500); mt.join (); pump (300);
	{ akf::Bytes b (100000); size_t n = 0; if (FILE* q = _wfopen (tg.got.c_str (), L"rb")) { n = fread (b.data (), 1, b.size (), q); fclose (q); } akf::Song s; bool ok = akf::parseMidi (b.data (), n, s); size_t sl = tg.got.find_last_of (L'\\'); ck ("Herausziehen: Datei mit Noten", ok && s.notes.size () == 32 ? "ok" : "? " + std::to_string (n), "ok"); ck ("Dateiname", tg.got.substr (sl + 1) == L"MIDI-Clip Akkorde.mid" ? "ok" : "? " + to_string8 (tg.got), "ok"); }
	// Einstellungen: Standard speichern
	click (550, 28); click (747, 73); shot (h, "w8.bmp"); { auto* m = state (); ck ("Sprache umgeschaltet", std::to_string (m->settings ().lang), "1"); delete m; } click (170, 247); shot (h, "w9.bmp"); { std::wstring d = std::wstring (_wgetenv (L"APPDATA")) + L"\\Akkordfinder\\Standard.akkordfinder"; ck ("Standard gespeichert", GetFileAttributesW (d.c_str ()) != INVALID_FILE_ATTRIBUTES ? "ok" : "?", "ok"); }
	v->removed (); ck ("Fenster ueberlebt removed (Zombie, gewollt)", IsWindow (h) ? "ok" : "?", "ok"); ck ("mehrfach oeffnen", v->attached (top, "HWND") == kResultTrue ? "ok" : "?", "ok"); pump (); v->removed ();
	sc = nullptr; ck ("Ansicht freigegeben", std::to_string (v->release ()), "0"); for (int i = 0; i < 30; ++i) { IPlugView* a = ec->createView ("editor"); IPlugView* b = ec->createView ("editor"); a->attached (top, "HWND"); b->attached (top, "HWND"); pump (5); a->removed (); a->release (); pump (5); b->removed (); b->release (); } ck ("60 Fenster geoeffnet", "ok", "ok");
	ec = nullptr; c->terminate (); c->release (); fac->release (); ((bool (*) ())GetProcAddress (dll, "ExitDll")) (); ck ("DLL gepinnt (entlaedt nicht, gewollt)", FreeLibrary (dll) && GetModuleHandleA ("Akkordfinder.vst3") ? "ok" : "?", "ok"); // FreeLibrary dekrementiert nur (Pin bleibt), Modul-Handle bleibt gueltig
	printf (bad ? "%d Fehler\n" : "alles bestanden\n", bad); return bad;
}
