// Kleiner CLAP-Host fuer Linux und Windows (auch Wine): Noten-Ausgang, Transport, Durchleiten, Projektdaten; unter Windows auch das Fenster.
//   test_clap <Pfad zu Akkordfinder.clap>
#define NOMINMAX
#include "../src/model.h"
#include <clap/clap.h>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <ole2.h>
#else
#include <dlfcn.h>
#endif
static int bad = 0; static void ck (const char* w, bool ok) { printf ("%s %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; fflush (stdout); }
static int dirty = 0; static bool agree = true; static uint32_t askW = 0, askH = 0;
#ifdef _WIN32
static HWND top;
#endif
static const clap_host_state_t hs = {[] (const clap_host_t*) { ++dirty; }};
static const clap_host_gui_t hg = {[] (const clap_host_t*) {}, [] (const clap_host_t*, uint32_t w, uint32_t h) {
	askW = w; askH = h;
#ifdef _WIN32
	if (agree) SetWindowPos (top, nullptr, 0, 0, (int)w, (int)h, SWP_NOMOVE | SWP_NOZORDER);
#endif
	return agree; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*, bool) {}};
static const clap_host_t host = {CLAP_VERSION_INIT, nullptr, "Testhost", "", "", "1", [] (const clap_host_t*, const char* n) -> const void* { return !strcmp (n, CLAP_EXT_STATE) ? (const void*)&hs : !strcmp (n, CLAP_EXT_GUI) ? (const void*)&hg : nullptr; }, [] (const clap_host_t*) {}, [] (const clap_host_t*) {}, [] (const clap_host_t*) {}};
static double beat = 0, tempo = 100; static bool play = false; static uint32_t frames = 512; static bool sane = true; static int act[128]; static std::string lg; static double segBeat = 0; static uint32_t segTime = 0;
static int sounding () { int n = 0; for (int a : act) n += a; return n; }
using Block = std::vector<std::vector<uint64_t>>; // ausgerichtete Ereignisse
template <class T> static void add (Block& b, T e, uint32_t time, uint16_t type) { e.header = {sizeof e, time, CLAP_CORE_EVENT_SPACE_ID, type, 0}; b.emplace_back ((sizeof e + 7) / 8); memcpy (b.back ().data (), &e, sizeof e); }
static void note (Block& b, uint32_t t, bool on, int ch, int key) { clap_event_note_t n {}; n.note_id = 7; n.channel = ch; n.key = key; n.velocity = .6; add (b, n, t, on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF); }
static void midi (Block& b, uint32_t t, int a, int c, int d) { clap_event_midi_t m {}; m.data[0] = a; m.data[1] = c; m.data[2] = d; add (b, m, t, CLAP_EVENT_MIDI); }
static clap_event_transport_t transport () { clap_event_transport_t t {}; t.header = {sizeof t, 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0}; t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | (play ? CLAP_TRANSPORT_IS_PLAYING : 0); t.tempo = tempo; t.song_pos_beats = (clap_beattime)std::llround (beat * CLAP_BEATTIME_FACTOR); return t; }
struct Inst {
	const clap_plugin_t* p; uint32_t last = 0;
	Inst (const clap_plugin_factory_t* f, const char* id) { p = f->create_plugin (f, &host, id); ck (id, p && p->init (p)); p->activate (p, 48000, 1, 4096); p->start_processing (p); }
	~Inst () { p->stop_processing (p); p->deactivate (p); p->destroy (p); }
	template <class T> const T* ext (const char* n) { return (const T*)p->get_extension (p, n); }
	void run (const Block& in = {}, bool noTransport = false)
	{
		static float mem[2][4096]; for (auto& c : mem) for (float& x : c) x = 1; float* ch[2] = {mem[0], mem[1]}; clap_audio_buffer_t a {}; a.data32 = ch; a.channel_count = 2;
		auto t = transport (); clap_process_t d {}; d.frames_count = frames; d.transport = noTransport ? nullptr : &t; last = 0; segBeat = beat; segTime = 0;
		const bool fx = !ext<clap_plugin_audio_ports_t> (CLAP_EXT_AUDIO_PORTS)->count (p, false); if (!fx) { d.audio_outputs = &a; d.audio_outputs_count = 1; }
		clap_input_events_t ie {(void*)&in, [] (const clap_input_events_t* l) { return (uint32_t)((const Block*)l->ctx)->size (); }, [] (const clap_input_events_t* l, uint32_t i) { return (const clap_event_header_t*)(*(const Block*)l->ctx)[i].data (); }};
		clap_output_events_t oe {this, [] (const clap_output_events_t* l, const clap_event_header_t* h) {
			auto* me = (Inst*)l->ctx; if (h->time < me->last || h->time >= frames) sane = false; me->last = h->time; char s[48];
			auto count = [&] (int key, bool on) { act[key] += on ? 1 : -1; if (act[key] < 0 || act[key] > 1) sane = false; snprintf (s, 48, "%c%d@%.2f ", on ? '+' : '-', key, segBeat + ((double)h->time - segTime) * tempo / 60 / 48000); lg += s; };
			if (h->type == CLAP_EVENT_NOTE_ON || h->type == CLAP_EVENT_NOTE_OFF) count (((const clap_event_note_t*)h)->key, h->type == CLAP_EVENT_NOTE_ON);
			else if (h->type == CLAP_EVENT_MIDI) { auto* m = (const clap_event_midi_t*)h; const int k = m->data[0] & 0xf0; if (k == 0x90 || k == 0x80) count (m->data[1], k == 0x90 && m->data[2]); else { snprintf (s, 48, "%02x.%d.%d ", m->data[0], m->data[1], m->data[2]); lg += s; } }
			else { snprintf (s, 48, "typ%d ", h->type); lg += s; }
			return true; }};
		d.in_events = &ie; d.out_events = &oe; if (p->process (p, &d) != CLAP_PROCESS_CONTINUE) sane = false;
		if (!fx) for (auto& c : mem) for (uint32_t i = 0; i < frames; ++i) if (c[i] != 0) sane = false;
	}
	void playTo (double from, double to) { beat = from; play = true; while (beat < to) { run (); beat += frames * tempo / 60 / 48000; } }
	akf::Bytes save (size_t step = 1 << 20) { struct C { akf::Bytes b; size_t step; } c {{}, step}; clap_ostream_t s {&c, [] (const clap_ostream_t* s, const void* d, uint64_t n) { auto* c = (C*)s->ctx; n = std::min<uint64_t> (n, c->step); c->b.insert (c->b.end (), (const uint8_t*)d, (const uint8_t*)d + n); return (int64_t)n; }}; return ext<clap_plugin_state_t> (CLAP_EXT_STATE)->save (p, &s) ? c.b : akf::Bytes {}; }
	bool load (const akf::Bytes& b, size_t step = 1 << 20) { struct C { const akf::Bytes* b; size_t at, step; } c {&b, 0, step}; clap_istream_t s {&c, [] (const clap_istream_t* s, void* d, uint64_t n) { auto* c = (C*)s->ctx; n = std::min<uint64_t> ({n, c->step, c->b->size () - c->at}); if (n) memcpy (d, c->b->data () + c->at, n); c->at += n; return (int64_t)n; }}; return ext<clap_plugin_state_t> (CLAP_EXT_STATE)->load (p, &s); }
};
int main (int argc, char** argv)
{
	const char* path = argc > 1 ? argv[1] : "./Akkordfinder.clap";
#ifdef _WIN32
	OleInitialize (nullptr); HMODULE lib = LoadLibraryA (path); auto* entry = lib ? (const clap_plugin_entry_t*)GetProcAddress (lib, "clap_entry") : nullptr;
#else
	void* lib = dlopen (path, RTLD_NOW | RTLD_LOCAL); auto* entry = lib ? (const clap_plugin_entry_t*)dlsym (lib, "clap_entry") : nullptr;
#endif
	ck ("Datei geladen", entry && entry->init (path)); if (!entry) return 1;
	auto* f = (const clap_plugin_factory_t*)entry->get_factory (CLAP_PLUGIN_FACTORY_ID); ck ("zwei Plugins", f && f->get_plugin_count (f) == 2 && !entry->get_factory ("x") && !f->create_plugin (f, &host, "x"));
	// Projektdaten: C Am F G ab Takt 17
	std::vector<akf::OutNote> o; int cs[4][4] = {{48,60,64,67},{45,60,64,69},{41,60,65,69},{43,59,62,67}}; for (int b = 0; b < 4; ++b) for (int p : cs[b]) o.push_back ({b * 4., b * 4 + 4., p, 90});
	akf::Bytes mid = akf::writeMidi (akf::Song {}, o, {}, "x", true), st; { akf::Model m; akf::Settings s; s.bass = 0; s.depth = 0; m.setSettings (s); m.load (mid.data (), mid.size (), "x"); m.setStartBar (17); st = m.saveState (); }
	std::string first;
	for (const char* id : {"local.akkordfinder", "local.akkordfinder.midi"}) {
		Inst x (f, id); lg.clear (); sane = true; ck ("Projektdaten laden", x.load (st, 13) && x.save (7) == st); ck ("leere und kaputte Daten", !x.load ({}) && !x.load ({1, 2, 3}) && x.save () == st);
		x.playTo (62, 81); if (first.empty ()) { first = lg; printf ("     %s\n", lg.c_str ()); } ck ("Akkorde ab Takt 17", lg.find ("+48@64.00 ") != std::string::npos && lg.find ("-62@80.00") != std::string::npos && lg == first); ck ("Reihenfolge und Paare", sane && !sounding ());
		x.playTo (64, 65); ck ("klingt", sounding () == 3); play = false; x.run (); ck ("Stopp", !sounding ()); x.playTo (64, 65); x.p->reset (x.p); x.run (); ck ("reset ohne Haenger", sane && sounding () == 3); x.run ({}, true); ck ("ohne Transport still", !sounding ());
		// Loop: mitten im Block von Takt 18 (Am) zurueck nach Takt 17 (C)
		x.playTo (68, 71.99); lg.clear (); beat = 71.99; Block b; const double keep = beat; beat = 64; auto t = transport (); beat = keep; add (b, t, 200, CLAP_EVENT_TRANSPORT); x.run (b); ck ("Loop-Sprung im Block", sane && act[48] && act[52] && act[55] && sounding () == 3); play = false; x.run (); ck ("danach still", !sounding ());
	}
	{ // Durchleiten nur im Noten-Effekt
		Inst i (f, "local.akkordfinder"); Block b; note (b, 3, true, 0, 50); lg.clear (); i.run (b); ck ("Instrument leitet nichts durch", lg.empty ());
		Inst x (f, "local.akkordfinder.midi"); sane = true; midi (b, 4, 0xb0, 64, 127); midi (b, 5, 0x91, 51, 90); clap_event_param_value_t pv {}; add (b, pv, 6, CLAP_EVENT_PARAM_VALUE); clap_event_note_expression_t ne {}; add (b, ne, 7, CLAP_EVENT_NOTE_EXPRESSION); play = false; x.run (b); ck ("ohne Akkorde laeuft alles durch", sounding () == 2 && lg.find ("b0.64.127") != std::string::npos && lg.find ("typ4") != std::string::npos && lg.find ("typ5") == std::string::npos);
		x.load (st); lg.clear (); beat = 65; play = true; b.clear (); note (b, 0, true, 0, 72); note (b, 9, false, 0, 50); midi (b, 10, 0x81, 51, 0); x.run (b); ck ("Wiedergabe ersetzt Eingang, alte Noten enden", lg.find ("b0.64.0") != std::string::npos && !act[50] && !act[51] && !act[72] && sounding () == 3);
		b.clear (); note (b, 0, false, 0, 72); play = false; x.run (b); ck ("Stopp", !sounding () && sane); b.clear (); note (b, 0, true, 2, 80); note (b, 9, true, 3, 81); x.run (b); ck ("im Stopp spielbar", sounding () == 2); b.clear (); clap_event_note_t n {}; n.note_id = n.port_index = n.channel = n.key = -1; add (b, n, 0, CLAP_EVENT_NOTE_CHOKE); lg.clear (); x.run (b); ck ("Choke fuer alle weitergegeben", lg == "typ2 "); act[80] = act[81] = 0;
	}
#ifdef _WIN32
	{
		WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"Host"; RegisterClassW (&wc); top = CreateWindowExW (0, L"Host", L"Host", WS_POPUP | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 840, 470, nullptr, nullptr, wc.hInstance, nullptr);
		auto pump = [] (int ms) { DWORD t = GetTickCount (); MSG m; do { while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); } Sleep (2); } while ((int)(GetTickCount () - t) < ms); };
		Inst x (f, "local.akkordfinder"); x.load (st); auto* g = x.ext<clap_plugin_gui_t> (CLAP_EXT_GUI); const char* api = nullptr; bool fl = true; uint32_t w = 0, h = 0; ck ("Fenstertyp", g && g->get_preferred_api (x.p, &api, &fl) && !strcmp (api, "win32") && !fl && g->is_api_supported (x.p, "win32", false) && !g->is_api_supported (x.p, "win32", true) && !g->is_api_supported (x.p, "x11", false));
		ck ("vor create", !g->get_size (x.p, &w, &h) && !g->set_size (x.p, 900, 500)); ck ("create", g->create (x.p, "win32", false) && !g->create (x.p, "win32", false)); ck ("Skalierung 150 %", g->set_scale (x.p, 1.5) && g->get_size (x.p, &w, &h) && w == 1260 && h == 705); g->set_scale (x.p, 1); g->get_size (x.p, &w, &h); ck ("Groesse", w == 840 && h == 470);
		clap_window_t win {}; win.api = "win32"; win.win32 = top; ck ("set_parent", g->set_parent (x.p, &win) && g->show (x.p)); HWND c = GetWindow (top, GW_CHILD); ck ("Kindfenster", c != nullptr); pump (100); RECT r;
		w = h = 10; ck ("adjust_size", g->adjust_size (x.p, &w, &h) && w >= 400 && h >= 200); ck ("set_size", g->set_size (x.p, 1000, 560) && GetClientRect (c, &r) && r.right == 1000 && r.bottom == 560); clap_gui_resize_hints_t rh; ck ("frei skalierbar", g->can_resize (x.p) && g->get_resize_hints (x.p, &rh) && rh.can_resize_horizontally && rh.can_resize_vertically && !rh.preserve_aspect_ratio);
		auto drag = [&] (int dx, int dy) { GetClientRect (c, &r); POINT a {r.right - 4, r.bottom - 4}, s = a; ClientToScreen (c, &s); SetCursorPos (s.x, s.y); SendMessageW (c, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM (a.x, a.y)); SetCursorPos (s.x + dx, s.y + dy); SendMessageW (c, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM (a.x + dx, a.y + dy)); GetClientRect (c, &r); SendMessageW (c, WM_LBUTTONUP, 0, MAKELPARAM (r.right - 4, r.bottom - 4)); GetClientRect (c, &r); };
		drag (60, 30); ck ("Eckgriff ueber den Host", askW == 1060 && askH == 590 && r.right == 1060 && r.bottom == 590); agree = false; drag (50, 20); ck ("Host lehnt ab", askW == 1110 && r.right == 1060); agree = true; g->set_size (x.p, 840, 470);
		dirty = 0; auto click = [&] (int a, int b) { SendMessageW (c, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM (a, b)); SendMessageW (c, WM_LBUTTONUP, 0, MAKELPARAM (a, b)); pump (40); }; click (660, 28); ck ("Aenderung an den Host gemeldet", dirty > 0 && x.save () != st);
		play = true; beat = 64; for (int k = 0; k < 20; ++k) { x.run (); beat += .1; pump (10); } play = false; x.run (); g->hide (x.p); g->destroy (x.p);
		// Vertraertes Design (CRASH_ANALYSE.md FIX #2): destroy gibt die View frei, aber das Kindfenster
		// gehoert dem Host und ueberlebt als inaktives Zombie-Fenster, bis DER es abraeumt (WM_NCDESTROY).
		w = h = 0; ck ("View nach destroy zu, Fenster bleibt beim Host", !g->get_size (x.p, &w, &h) && IsWindow (c));
		ck ("erneut oeffnen", g->create (x.p, "win32", false) && g->set_parent (x.p, &win)); pump (50);
		HWND c2 = GetWindow (top, GW_CHILD); ck ("neues Kindfenster", c2 != nullptr);
		g->hide (x.p); g->destroy (x.p); DestroyWindow (top); pump (100); // Host raeumt sein Fenster ab: Zombie raeumt sich selbst
		ck ("keine eigenen Fenster mehr", !IsWindow (c) && !IsWindow (c2));
		entry->deinit (); FreeLibrary (lib);
		// DLL-Pinning (Klasse nie deregistriert + pinModule) ist ABSICHTT: die DLL bleibt im Prozess,
		// damit Zombie-Fenster-Nachrichten nie in entladenen Code springen (vgl. host_win/test_teardown "DLL gepinnt").
		ck ("DLL gepinnt (gewollt)", GetModuleHandleA ("Akkordfinder.clap") != nullptr);
	}
#else
	entry->deinit (); dlclose (lib);
#endif
	printf ("%s\n", bad ? "FEHLER" : "alles bestanden"); return bad;
}
