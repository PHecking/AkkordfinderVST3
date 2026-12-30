// CLAP-Huelle mit zwei Plugins in einer Datei:
//   Akkordfinder       Instrument mit stummem Ausgang und Noten-Ausgang, entspricht dem VST3-Plugin
//   Akkordfinder MIDI  Noten-Effekt vor einem Instrument, entspricht dem MIDI-Effekt der Audio Unit
#include "platform.h"
#include "version.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include <clap/clap.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace akf {
namespace {

using namespace Steinberg;

const char* const kInstrument[] = {CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_UTILITY, CLAP_PLUGIN_FEATURE_STEREO, nullptr};
const char* const kNoteEffect[] = {CLAP_PLUGIN_FEATURE_NOTE_EFFECT, CLAP_PLUGIN_FEATURE_UTILITY, nullptr};
constexpr const char* kUrl = "https://github.com/PHecking/AkkordfinderVST3";
const clap_plugin_descriptor_t kDesc[2] = {
	{CLAP_VERSION_INIT, "local.akkordfinder", "Akkordfinder", "Akkordfinder", kUrl, "", "", AKF_VERSION, "Chord recognition for MIDI parts (instrument)", kInstrument},
	{CLAP_VERSION_INIT, "local.akkordfinder.midi", "Akkordfinder MIDI", "Akkordfinder", kUrl, "", "", AKF_VERSION, "Chord recognition for MIDI parts (note effect)", kNoteEffect},
};
#if defined(__APPLE__) || defined(_WIN32) || defined(__linux__)
#define AKF_GUI 1
#endif
#if defined(__APPLE__)
constexpr const char* kApi = CLAP_WINDOW_API_COCOA; const FIDString kViewType = kPlatformTypeNSView;
#elif defined(_WIN32)
constexpr const char* kApi = CLAP_WINDOW_API_WIN32; const FIDString kViewType = kPlatformTypeHWND;
#elif defined(__linux__)
constexpr const char* kApi = CLAP_WINDOW_API_X11; const FIDString kViewType = kPlatformTypeX11EmbedWindowID;
#endif

struct Plugin {
	clap_plugin_t api {};
	const clap_host_t* host;
	const bool effect;
	std::shared_ptr<Model> model = std::make_shared<Model> ();
	const clap_host_state_t* hostState = nullptr;
	const clap_host_gui_t* hostGui = nullptr;
#ifdef __linux__
	const clap_host_timer_support_t* hostTimer = nullptr;
	const clap_host_posix_fd_support_t* hostFd = nullptr;
#endif
	double sampleRate = 48000;

	Plugin (const clap_host_t* h, bool fx) : host (h), effect (fx) {}

	// --- Audio-Thread ------------------------------------------------------
	ChordOut chords;
	std::atomic<bool> silence {false}; // nach reset(): klingende Noten beenden
	const clap_output_events_t* out = nullptr;
	bool held[16][128] = {}, pedal[16] = {};
	struct Note { uint32_t time; bool on; int16_t pitch; double vel; int32_t id; };
	Note queue[1200]; int queued = 0, sent = 0;

	void push (const clap_event_header_t* h) { if (out) out->try_push (out, h); }
	void sendUntil (uint32_t time) // Akkordnoten bis einschliesslich time ausgeben
	{
		for (; sent < queued && queue[sent].time <= time; ++sent) {
			const Note& n = queue[sent];
			clap_event_note_t e {};
			e.header = {sizeof e, n.time, CLAP_CORE_EVENT_SPACE_ID, uint16_t (n.on ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_OFF), 0};
			e.note_id = n.id; e.port_index = 0; e.channel = 0; e.key = n.pitch; e.velocity = n.vel;
			push (&e.header);
		}
	}
	// Noten-Effekt: Eingehendes laeuft durch, ausser wenn gerade Akkorde ausgegeben werden.
	// Begonnene Noten und ein getretenes Pedal werden immer zu Ende gefuehrt.
	bool endsHeld (int channel, int key) // -1 = alle
	{
		bool any = false;
		for (int c = 0; c < 16; ++c) for (int k = 0; k < 128; ++k)
			if (held[c][k] && (channel < 0 || c == channel) && (key < 0 || k == key)) { held[c][k] = false; any = true; }
		return any;
	}
	void releasePedals (uint32_t time)
	{
		for (int c = 0; c < 16; ++c) if (pedal[c]) {
			clap_event_midi_t e {};
			e.header = {sizeof e, time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_MIDI, 0};
			e.data[0] = uint8_t (0xb0 | c); e.data[1] = 64;
			push (&e.header); pedal[c] = false;
		}
	}
	void passThrough (const clap_event_header_t* h, bool replace)
	{
		if (h->space_id != CLAP_CORE_EVENT_SPACE_ID) return;
		switch (h->type) {
			case CLAP_EVENT_NOTE_ON: {
				auto* n = reinterpret_cast<const clap_event_note_t*> (h);
				if (replace || n->channel < 0 || n->channel > 15 || n->key < 0 || n->key > 127) return;
				held[n->channel][n->key] = true; break;
			}
			case CLAP_EVENT_NOTE_OFF:
			case CLAP_EVENT_NOTE_CHOKE: {
				auto* n = reinterpret_cast<const clap_event_note_t*> (h);
				if (!endsHeld (n->channel, n->key)) return;
				break;
			}
			case CLAP_EVENT_MIDI: {
				const uint8_t* d = reinterpret_cast<const clap_event_midi_t*> (h)->data;
				const int c = d[0] & 15, kind = d[0] & 0xf0;
				if (kind == 0x90 && d[2]) { if (replace) return; held[c][d[1] & 127] = true; }
				else if (kind == 0x90 || kind == 0x80) { if (!endsHeld (c, d[1] & 127)) return; }
				else { if (replace) return; if (kind == 0xb0 && d[1] == 64) pedal[c] = d[2] >= 64; }
				break;
			}
			case CLAP_EVENT_NOTE_EXPRESSION:
			case CLAP_EVENT_MIDI_SYSEX:
			case CLAP_EVENT_MIDI2: if (replace) return; break;
			default: return;
		}
		push (h);
	}

	clap_process_status process (const clap_process_t* p)
	{
		for (uint32_t b = 0; b < p->audio_outputs_count; ++b) {
			clap_audio_buffer_t& a = p->audio_outputs[b];
			for (uint32_t c = 0; c < a.channel_count; ++c) {
				if (a.data32 && a.data32[c]) memset (a.data32[c], 0, p->frames_count * sizeof (float));
				else if (a.data64 && a.data64[c]) memset (a.data64[c], 0, p->frames_count * sizeof (double));
			}
			a.constant_mask = a.channel_count >= 64 ? ~0ull : (1ull << a.channel_count) - 1;
		}
		out = p->out_events;
		// Transportwechsel mitten im Block (Loop, Tempo): in Abschnitte teilen
		const uint32_t count = p->in_events ? p->in_events->size (p->in_events) : 0;
		const clap_event_transport_t* t = p->transport;
		for (uint32_t from = 0, i = 0;;) {
			const clap_event_transport_t* next = nullptr;
			uint32_t to = p->frames_count, end = i;
			for (; end < count; ++end) {
				auto* h = p->in_events->get (p->in_events, end);
				if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_TRANSPORT) continue;
				next = reinterpret_cast<const clap_event_transport_t*> (h);
				to = std::clamp (h->time, from, p->frames_count);
				break;
			}
			segment (p->in_events, i, end, t, from, to);
			if (!next) break;
			t = next; from = to; i = end + 1;
		}
		out = nullptr;
		return CLAP_PROCESS_CONTINUE; // nie schlafen legen, sonst blieben Playhead und Noten-Ausgang stehen
	}
	void segment (const clap_input_events_t* in, uint32_t i, uint32_t end, const clap_event_transport_t* t, uint32_t from, uint32_t to)
	{
		const bool hasBeat = t && (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE);
		const double beat = hasBeat ? (double)t->song_pos_beats / CLAP_BEATTIME_FACTOR : 0;
		const double tempo = t && (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && t->tempo > 0 ? t->tempo : 120;
		const bool playing = hasBeat && (t->flags & CLAP_TRANSPORT_IS_PLAYING);
		if (hasBeat) {
			model->hostTempo.store (tempo, std::memory_order_relaxed);
			model->hostPos.store (beat, std::memory_order_relaxed);
			model->hostValid.store (true, std::memory_order_relaxed);
		}
		model->hostPlaying.store (playing, std::memory_order_relaxed);

		queued = sent = 0;
		bool replace = false;
		if (to > from) {
			bool fresh = false;
			const Schedule* s = model->schedule.acquire (fresh);
			const double per = tempo / 60 / sampleRate;
			auto add = [&] (const ChordOut::Ev& e) { if (queued < (int)std::size (queue)) queue[queued++] = {from + (uint32_t)e.offset, e.on, (int16_t)e.pitch, e.on ? e.vel / 127. : 0, e.id}; };
			if (silence.exchange (false)) chords.process (s, false, false, beat, (int)(to - from), per, add);
			chords.process (s, fresh, playing, beat, (int)(to - from), per, add);
			replace = playing && s && s->enabled && !s->notes.empty ();
		}
		if (effect) {
			if (replace) releasePedals (from);
			for (; i < end; ++i) { auto* h = in->get (in, i); if (h->time) sendUntil (h->time - 1); passThrough (h, replace); }
		}
		sendUntil (UINT32_MAX);
	}
	void stopped () { chords.reset (); memset (held, 0, sizeof held); memset (pedal, 0, sizeof pedal); }

	// --- Fenster (Hauptthread) ---------------------------------------------
#if AKF_GUI
	struct Frame final : IPlugFrame
#ifdef __linux__
		, Linux::IRunLoop
#endif
	{
		Plugin* p = nullptr;
#ifdef __linux__
		// Uebersetzt den IRunLoop der Ansicht in die CLAP-Erweiterungen fuer Zeitgeber und Dateideskriptoren
		Linux::ITimerHandler* timer = nullptr; clap_id timerId = CLAP_INVALID_ID;
		Linux::IEventHandler* events = nullptr; int fd = -1;
		tresult PLUGIN_API registerTimer (Linux::ITimerHandler* h, Linux::TimerInterval ms) SMTG_OVERRIDE
		{
			if (!h || timer || !p->hostTimer || !p->hostTimer->register_timer (p->host, (uint32_t)ms, &timerId)) return kResultFalse;
			timer = h; return kResultTrue;
		}
		tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler* h) SMTG_OVERRIDE
		{
			if (!h || h != timer) return kResultFalse;
			timer = nullptr; p->hostTimer->unregister_timer (p->host, timerId); return kResultTrue;
		}
		tresult PLUGIN_API registerEventHandler (Linux::IEventHandler* h, Linux::FileDescriptor f) SMTG_OVERRIDE
		{
			if (!h || events || !p->hostFd || !p->hostFd->register_fd (p->host, f, CLAP_POSIX_FD_READ)) return kResultFalse;
			events = h; fd = f; return kResultTrue;
		}
		tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler* h) SMTG_OVERRIDE
		{
			if (!h || h != events) return kResultFalse;
			events = nullptr; p->hostFd->unregister_fd (p->host, fd); return kResultTrue;
		}
#endif
		tresult PLUGIN_API resizeView (IPlugView* v, ViewRect* r) SMTG_OVERRIDE
		{
			if (!v || !r || !p->hostGui || !p->hostGui->request_resize (p->host, (uint32_t)r->getWidth (), (uint32_t)r->getHeight ())) return kResultFalse;
			return v->onSize (r); // der Host muss set_size() danach nicht mehr aufrufen
		}
		tresult PLUGIN_API queryInterface (const TUID id, void** obj) SMTG_OVERRIDE
		{
			QUERY_INTERFACE (id, obj, FUnknown::iid, IPlugFrame)
			QUERY_INTERFACE (id, obj, IPlugFrame::iid, IPlugFrame)
#ifdef __linux__
			QUERY_INTERFACE (id, obj, Linux::IRunLoop::iid, Linux::IRunLoop)
#endif
			*obj = nullptr;
			return kNoInterface;
		}
		uint32 PLUGIN_API addRef () SMTG_OVERRIDE { return 1000; }
		uint32 PLUGIN_API release () SMTG_OVERRIDE { return 1000; }
	} frame;
	IPlugView* view = nullptr;
	// Die Ansicht kann das Plugin kurz ueberleben (laufendes Drag & Drop haelt sie fest)
	std::shared_ptr<Plugin*> back = std::make_shared<Plugin*> (this);

	bool createView ()
	{
		if (view) return false;
		view = createPlugView (model, [b = back] { if (Plugin* p = *b) if (p->hostState) p->hostState->mark_dirty (p->host); });
		if (!view) return false;
		frame.p = this;
		view->setFrame (&frame);
		return true;
	}
	void destroyView ()
	{
		if (!view) return;
		view->setFrame (nullptr);
		view->removed ();
		view->release ();
		view = nullptr;
	}
	~Plugin () { destroyView (); *back = nullptr; }
#endif
};

Plugin& self (const clap_plugin_t* p) { return *static_cast<Plugin*> (p->plugin_data); }

// --- Erweiterungen ----------------------------------------------------------
void copy (char* to, size_t n, const char* s) { strncpy (to, s, n - 1); to[n - 1] = 0; }

const clap_plugin_audio_ports_t kAudio = {
	[] (const clap_plugin_t* p, bool in) -> uint32_t { return in || self (p).effect ? 0 : 1; },
	[] (const clap_plugin_t* p, uint32_t i, bool in, clap_audio_port_info_t* o) -> bool {
		if (in || i || self (p).effect) return false;
		*o = {}; o->id = 0; copy (o->name, sizeof o->name, "Stereo Out");
		o->flags = CLAP_AUDIO_PORT_IS_MAIN; o->channel_count = 2; o->port_type = CLAP_PORT_STEREO; o->in_place_pair = CLAP_INVALID_ID;
		return true;
	}};

const clap_plugin_note_ports_t kNotes = {
	[] (const clap_plugin_t*, bool) -> uint32_t { return 1; },
	[] (const clap_plugin_t*, uint32_t i, bool in, clap_note_port_info_t* o) -> bool {
		if (i) return false;
		*o = {}; o->id = in ? 0 : 1; copy (o->name, sizeof o->name, in ? "MIDI In" : "Akkorde");
		o->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI; o->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
		return true;
	}};

const clap_plugin_state_t kState = {
	[] (const clap_plugin_t* p, const clap_ostream_t* s) -> bool {
		const Bytes b = self (p).model->saveState ();
		for (size_t i = 0; i < b.size ();) { const int64_t n = s->write (s, b.data () + i, b.size () - i); if (n <= 0) return false; i += (size_t)n; }
		return true;
	},
	[] (const clap_plugin_t* p, const clap_istream_t* s) -> bool {
		Bytes b; uint8_t tmp[4096];
		for (;;) {
			const int64_t n = s->read (s, tmp, sizeof tmp);
			if (n < 0 || b.size () > (64u << 20)) return false;
			if (!n) break;
			b.insert (b.end (), tmp, tmp + n);
		}
		return self (p).model->loadState (b.data (), b.size ());
	}};

#if AKF_GUI
bool apiOk (const clap_plugin_t*, const char* api, bool floating) { return !floating && api && !strcmp (api, kApi); }
const clap_plugin_gui_t kGui = {
	apiOk,
	[] (const clap_plugin_t*, const char** api, bool* floating) { *api = kApi; *floating = false; return true; },
	[] (const clap_plugin_t* p, const char* api, bool floating) { return apiOk (p, api, floating) && self (p).createView (); },
	[] (const clap_plugin_t* p) { self (p).destroyView (); },
	[] (const clap_plugin_t* p, double scale) { // Windows und Linux; auf dem Mac gelten logische Punkte
		FUnknownPtr<IPlugViewContentScaleSupport> s (self (p).view);
		return s && s->setContentScaleFactor ((float)scale) == kResultTrue;
	},
	[] (const clap_plugin_t* p, uint32_t* w, uint32_t* h) {
		ViewRect r;
		if (!self (p).view || self (p).view->getSize (&r) != kResultTrue) return false;
		*w = (uint32_t)r.getWidth (); *h = (uint32_t)r.getHeight (); return true;
	},
	[] (const clap_plugin_t*) { return true; },
	[] (const clap_plugin_t*, clap_gui_resize_hints_t* h) { *h = {true, true, false, 1, 1}; return true; },
	[] (const clap_plugin_t* p, uint32_t* w, uint32_t* h) {
		ViewRect r (0, 0, (int32)std::min (*w, 20000u), (int32)std::min (*h, 20000u));
		if (!self (p).view || self (p).view->checkSizeConstraint (&r) != kResultTrue) return false;
		*w = (uint32_t)r.getWidth (); *h = (uint32_t)r.getHeight (); return true;
	},
	[] (const clap_plugin_t* p, uint32_t w, uint32_t h) {
		ViewRect r (0, 0, (int32)std::min (w, 20000u), (int32)std::min (h, 20000u));
		return self (p).view && self (p).view->onSize (&r) == kResultTrue;
	},
	[] (const clap_plugin_t* p, const clap_window_t* w) { return self (p).view && w && w->api && !strcmp (w->api, kApi) && self (p).view->attached (w->ptr, kViewType) == kResultTrue; },
	[] (const clap_plugin_t*, const clap_window_t*) { return false; },
	[] (const clap_plugin_t*, const char*) {},
	[] (const clap_plugin_t* p) { return self (p).view != nullptr; }, // sichtbar, solange das Fenster des Hosts es ist
	[] (const clap_plugin_t* p) { return self (p).view != nullptr; }};
#endif

#ifdef __linux__
const clap_plugin_timer_support_t kTimer = {[] (const clap_plugin_t* p, clap_id id) { auto& f = self (p).frame; if (f.timer && id == f.timerId) f.timer->onTimer (); }};
const clap_plugin_posix_fd_support_t kFd = {[] (const clap_plugin_t* p, int fd, clap_posix_fd_flags_t) { auto& f = self (p).frame; if (f.events && fd == f.fd) f.events->onFDIsSet (fd); }};
#endif

// --- Plugin-Funktionen --------------------------------------------------------
const clap_plugin_t* create (const clap_plugin_factory_t*, const clap_host_t* host, const char* id)
{
	if (!host || !id || !clap_version_is_compatible (host->clap_version)) return nullptr;
	for (int i = 0; i < 2; ++i) if (!strcmp (id, kDesc[i].id)) {
		auto* x = new Plugin (host, i == 1);
		clap_plugin_t& a = x->api;
		a.desc = &kDesc[i];
		a.plugin_data = x;
		a.init = [] (const clap_plugin_t* p) -> bool {
			Plugin& s = self (p);
			s.hostState = static_cast<const clap_host_state_t*> (s.host->get_extension (s.host, CLAP_EXT_STATE));
			s.hostGui = static_cast<const clap_host_gui_t*> (s.host->get_extension (s.host, CLAP_EXT_GUI));
#ifdef __linux__
			s.hostTimer = static_cast<const clap_host_timer_support_t*> (s.host->get_extension (s.host, CLAP_EXT_TIMER_SUPPORT));
			s.hostFd = static_cast<const clap_host_posix_fd_support_t*> (s.host->get_extension (s.host, CLAP_EXT_POSIX_FD_SUPPORT));
#endif
			s.model->loadSettings (); // gespeicherter Standard; ein Projekt ueberschreibt ihn
			return true;
		};
		a.destroy = [] (const clap_plugin_t* p) { delete &self (p); };
		a.activate = [] (const clap_plugin_t* p, double sr, uint32_t, uint32_t) -> bool { if (!(sr > 0)) return false; self (p).sampleRate = sr; return true; };
		a.deactivate = [] (const clap_plugin_t*) {};
		a.start_processing = [] (const clap_plugin_t*) { return true; };
		a.stop_processing = [] (const clap_plugin_t* p) { self (p).stopped (); };
		a.reset = [] (const clap_plugin_t* p) { self (p).silence = true; };
		a.process = [] (const clap_plugin_t* p, const clap_process_t* d) { return self (p).process (d); };
		a.get_extension = [] (const clap_plugin_t*, const char* n) -> const void* {
			if (!strcmp (n, CLAP_EXT_AUDIO_PORTS)) return &kAudio;
			if (!strcmp (n, CLAP_EXT_NOTE_PORTS)) return &kNotes;
			if (!strcmp (n, CLAP_EXT_STATE)) return &kState;
#if AKF_GUI
			if (!strcmp (n, CLAP_EXT_GUI)) return &kGui;
#endif
#ifdef __linux__
			if (!strcmp (n, CLAP_EXT_TIMER_SUPPORT)) return &kTimer;
			if (!strcmp (n, CLAP_EXT_POSIX_FD_SUPPORT)) return &kFd;
#endif
			return nullptr;
		};
		a.on_main_thread = [] (const clap_plugin_t*) {};
		return &a;
	}
	return nullptr;
}

const clap_plugin_factory_t kFactory = {
	[] (const clap_plugin_factory_t*) -> uint32_t { return 2; },
	[] (const clap_plugin_factory_t*, uint32_t i) -> const clap_plugin_descriptor_t* { return i < 2 ? &kDesc[i] : nullptr; },
	create};

} // namespace
} // namespace akf

extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry;
const clap_plugin_entry_t clap_entry = {CLAP_VERSION_INIT, [] (const char*) { return true; }, [] {},
	[] (const char* id) -> const void* { return !strcmp (id, CLAP_PLUGIN_FACTORY_ID) ? &akf::kFactory : nullptr; }};
