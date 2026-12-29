// Prueft die Audio-Unit-Huelle ohne macOS: CoreFoundation ist hier nachgebildet, der Host spielt die Rolle von Logic bzw. auval.
//   g++ -std=c++17 -Ishim -I. tests/test_au.cpp src/{au,song,chords,edits,model}.cpp
#include "../src/au.h"
#include <cstdio>
#include <cmath>
#include <map>
// --- CoreFoundation-Ersatz -------------------------------------------------
struct Obj { int rc = 1; int kind; std::string s; int32_t n = 0; std::map<std::string, const Obj*> d; std::vector<const Obj*> a; };
static int alive = 0;
static Obj* mk (int k) { ++alive; auto* o = new Obj; o->kind = k; return o; }
static Obj* O (CFTypeRef r) { return (Obj*)r; }
extern "C" {
const CFDictionaryKeyCallBacks kCFTypeDictionaryKeyCallBacks {}; const CFDictionaryValueCallBacks kCFTypeDictionaryValueCallBacks {}; const CFArrayCallBacks kCFTypeArrayCallBacks {};
CFStringRef akfTestString (const char* c) { static auto& m = *new std::map<std::string, Obj*>; auto*& o = m[c]; if (!o) { o = new Obj; o->kind = 1; o->s = c; o->rc = 1 << 28; } return (CFStringRef)o; }
CFTypeRef CFRetain (CFTypeRef r) { ++O (r)->rc; return r; }
void CFRelease (CFTypeRef r) { Obj* o = O (r); if (o->rc <= 0) { puts ("FAIL zu oft freigegeben"); abort (); } if (--o->rc) return; for (auto& x : o->d) CFRelease (x.second); for (auto* x : o->a) CFRelease (x); --alive; delete o; }
CFTypeID CFGetTypeID (CFTypeRef r) { return O (r)->kind; }
CFTypeID CFStringGetTypeID () { return 1; } CFTypeID CFNumberGetTypeID () { return 2; } CFTypeID CFDataGetTypeID () { return 3; } CFTypeID CFDictionaryGetTypeID () { return 4; }
CFMutableDictionaryRef CFDictionaryCreateMutable (CFAllocatorRef, CFIndex, const CFDictionaryKeyCallBacks*, const CFDictionaryValueCallBacks*) { return (CFMutableDictionaryRef)mk (4); }
void CFDictionarySetValue (CFMutableDictionaryRef d, const void* k, const void* v) { CFRetain (v); auto& e = O (d)->d[O (k)->s]; if (e) CFRelease (e); e = O (v); }
const void* CFDictionaryGetValue (CFDictionaryRef d, const void* k) { auto i = O (d)->d.find (O (k)->s); return i == O (d)->d.end () ? nullptr : i->second; }
CFDataRef CFDataCreate (CFAllocatorRef, const UInt8* p, CFIndex n) { Obj* o = mk (3); if (n) o->s.assign ((const char*)p, n); return (CFDataRef)o; }
const UInt8* CFDataGetBytePtr (CFDataRef d) { return (const UInt8*)O (d)->s.data (); }
CFIndex CFDataGetLength (CFDataRef d) { return O (d)->s.size (); }
CFNumberRef CFNumberCreate (CFAllocatorRef, CFNumberType, const void* v) { Obj* o = mk (2); memcpy (&o->n, v, 4); return (CFNumberRef)o; }
Boolean CFNumberGetValue (CFNumberRef r, CFNumberType, void* v) { memcpy (v, &O (r)->n, 4); return 1; }
CFArrayRef CFArrayCreate (CFAllocatorRef, const void** v, CFIndex n, const CFArrayCallBacks*) { Obj* o = mk (5); for (CFIndex i = 0; i < n; ++i) o->a.push_back (O (CFRetain (v[i]))); return (CFArrayRef)o; }
void* AkkordfinderAUFactory (const AudioComponentDescription*);
}
bool akf::auCocoaView (AudioUnitCocoaViewInfo& i) { i.mCocoaAUViewBundleLocation = (CFURLRef)mk (6); i.mCocoaAUViewClass[0] = (CFStringRef)mk (1); return true; }
// --- Host ------------------------------------------------------------------
static int bad = 0;
static void ck (const char* w, bool ok) { printf ("%s %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; }
static double gBeat = 0, gTempo = 100; static bool gPlay = false; static int gEvents = 0, gPre = 0, gPost = 0;
static std::string gLog; static double gBlockBeat = 0; static int gAct[128]; static bool gSane = true;
static OSStatus beatProc (void*, double* b, double* t) { *b = gBeat; *t = gTempo; return 0; }
static OSStatus transProc (void*, Boolean* p, Boolean*, double*, Boolean*, double*, double*) { *p = gPlay; return 0; }
static void listen (void*, AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement) { ++gEvents; }
static OSStatus note (void*, AudioUnitRenderActionFlags* f, const AudioTimeStamp*, UInt32, UInt32, AudioBufferList*) { gPre += !!(*f & kAudioUnitRenderAction_PreRender); gPost += !!(*f & kAudioUnitRenderAction_PostRender); return 0; }
static UInt32 gFrames = 512;
static OSStatus midi (void*, const AudioTimeStamp*, UInt32 outNo, const MIDIPacketList* l)
{
	const uint8_t* p = (const uint8_t*)l + 4; UInt64 last = 0; if (outNo) gSane = false;
	for (UInt32 i = 0; i < l->numPackets; ++i) {
		UInt64 t; uint16_t n; memcpy (&t, p, 8); memcpy (&n, p + 8, 2); const uint8_t* b = p + 10;
		if (t < last || t >= gFrames || n < 2 || n > 3) gSane = false;
		last = t; int k = b[0] & 0xf0; char s[40]; if (k == 0x90 && !b[2]) k = 0x80;
		if (k == 0x90 || k == 0x80) { gAct[b[1]] += k == 0x90 ? 1 : -1; if (gAct[b[1]] < 0 || gAct[b[1]] > 1) gSane = false; snprintf (s, 40, "%c%d@%.2f ", k == 0x90 ? '+' : '-', b[1], gBlockBeat + t * gTempo / 60 / 48000); }
		else snprintf (s, 40, "%02x.%d.%d ", b[0], b[1], b[2]);
		gLog += s; p += 10 + n;
#if defined(__aarch64__)
		p += (4 - (p - (const uint8_t*)l) % 4) % 4;
#endif
	}
	return 0;
}
struct Host {
	AudioComponentPlugInInterface* i;
	explicit Host (OSType t) { AudioComponentDescription d {t, 0, 0, 0, 0}; i = (AudioComponentPlugInInterface*)AkkordfinderAUFactory (&d); i->Open (i, (AudioComponentInstance)0x1234); }
	~Host () { i->Close (i); }
	template <class R, class... A> OSStatus call (SInt16 s, R (*) (void*, A...), A... a) { return ((R (*) (void*, A...))i->Lookup (s)) (i, a...); }
	OSStatus init () { return ((OSStatus (*) (void*))i->Lookup (1)) (i); }
	OSStatus uninit () { return ((OSStatus (*) (void*))i->Lookup (2)) (i); }
	OSStatus info (UInt32 id, UInt32 s, UInt32 e, UInt32* n, Boolean* w) { return ((OSStatus (*) (void*, UInt32, UInt32, UInt32, UInt32*, Boolean*))i->Lookup (3)) (i, id, s, e, n, w); }
	OSStatus get (UInt32 id, UInt32 s, UInt32 e, void* d, UInt32* n) { return ((OSStatus (*) (void*, UInt32, UInt32, UInt32, void*, UInt32*))i->Lookup (4)) (i, id, s, e, d, n); }
	OSStatus set (UInt32 id, UInt32 s, UInt32 e, const void* d, UInt32 n) { return ((OSStatus (*) (void*, UInt32, UInt32, UInt32, const void*, UInt32))i->Lookup (5)) (i, id, s, e, d, n); }
	OSStatus send (UInt32 a, UInt32 b, UInt32 c, UInt32 o) { return ((OSStatus (*) (void*, UInt32, UInt32, UInt32, UInt32))i->Lookup (0x101)) (i, a, b, c, o); }
	OSStatus reset () { return ((OSStatus (*) (void*, UInt32, UInt32))i->Lookup (9)) (i, 0, 0); }
	template <class T> bool val (UInt32 id, T& v, UInt32 s = 0) { UInt32 n = sizeof v; return get (id, s, 0, &v, &n) == 0 && n == sizeof v; }
	template <class T> OSStatus put (UInt32 id, const T& v, UInt32 s = 0) { return set (id, s, 0, &v, sizeof v); }
	akf::Model& model () { akf::AuLink* l = nullptr; val (akf::kAuLinkProperty, l); return *l->model; }
	std::vector<float> mem = std::vector<float> (4096, 1.f);
	OSStatus render (UInt32 frames, bool own = true, UInt32 bufs = 2)
	{
		struct { AudioBufferList l; AudioBuffer more; } b {}; b.l.mNumberBuffers = bufs; AudioBuffer* buf = b.l.mBuffers; std::fill (mem.begin (), mem.end (), 1.f); gFrames = frames; gBlockBeat = gBeat;
		for (UInt32 k = 0; k < bufs; ++k) buf[k] = {1, frames * 4, own ? mem.data () + k * 2048 : nullptr};
		AudioTimeStamp ts {}; AudioUnitRenderActionFlags f = 0;
		OSStatus r = ((OSStatus (*) (void*, AudioUnitRenderActionFlags*, const AudioTimeStamp*, UInt32, UInt32, AudioBufferList*))i->Lookup (0xe)) (i, &f, &ts, 0, frames, &b.l);
		if (!r) for (UInt32 k = 0; k < bufs; ++k) { const float* p = (const float*)buf[k].mData; if (!p) { gSane = false; continue; } for (UInt32 x = 0; x < frames; ++x) if (p[x] != 0) gSane = false; }
		return r;
	}
	void play (double from, double to) { gBeat = from; gPlay = true; while (gBeat < to) { render (512); gBeat += 512 * gTempo / 60 / 48000; } }
	void connect () { HostCallbackInfo h {nullptr, beatProc, nullptr, transProc, nullptr}; put (kAudioUnitProperty_HostCallbacks, h); AUMIDIOutputCallbackStruct m {midi, nullptr}; put (kAudioUnitProperty_MIDIOutputCallback, m); double sr = 48000; put (kAudioUnitProperty_SampleRate, sr, kAudioUnitScope_Output); }
};
static int held () { int n = 0; for (int a : gAct) n += a; return n; }

static void common (OSType type)
{
	const bool fx = type == kAudioUnitType_MIDIProcessor; printf ("--- %s\n", fx ? "MIDI-Effekt" : "Instrument");
	Host h (type); UInt32 n; Boolean w; AudioStreamBasicDescription f {};
	ck ("Format lesbar", h.val (kAudioUnitProperty_StreamFormat, f, kAudioUnitScope_Output) && f.mSampleRate == 44100 && f.mChannelsPerFrame == 2);
	ck ("kein Eingang", h.info (kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &n, &w) == kAudioUnitErr_InvalidElement);
	UInt32 c = 9; ck ("Busse 0/1", h.val (kAudioUnitProperty_ElementCount, c, kAudioUnitScope_Input) && c == 0 && h.val (kAudioUnitProperty_ElementCount, c, kAudioUnitScope_Output) && c == 1);
	ck ("vor Initialize kein Render", h.render (64) == kAudioUnitErr_Uninitialized); OSStatus le = 0; ck ("letzter Fehler", h.val (kAudioUnitProperty_LastRenderError, le) && le == kAudioUnitErr_Uninitialized && h.val (kAudioUnitProperty_LastRenderError, le) && !le);
	auto g = f; g.mFormatFlags &= ~kAudioFormatFlagIsNonInterleaved; ck ("verschachtelt abgelehnt", h.put (kAudioUnitProperty_StreamFormat, g, 2) == kAudioUnitErr_FormatNotSupported);
	g = f; g.mChannelsPerFrame = 3; ck ("drei Kanaele", (h.put (kAudioUnitProperty_StreamFormat, g, 2) == 0) == fx); h.put (kAudioUnitProperty_StreamFormat, f, 2);
	((OSStatus (*) (void*, UInt32, AudioUnitPropertyListenerProc, void*))h.i->Lookup (0xa)) (h.i, kAudioUnitProperty_SampleRate, listen, nullptr); gEvents = 0; double sr = 48000; h.put (kAudioUnitProperty_SampleRate, sr, 2); ck ("Beobachter gemeldet", gEvents == 1);
	((OSStatus (*) (void*, UInt32, AudioUnitPropertyListenerProc, void*))h.i->Lookup (0x12)) (h.i, kAudioUnitProperty_SampleRate, listen, nullptr); sr = 44100; h.put (kAudioUnitProperty_SampleRate, sr, 2); ck ("Beobachter entfernt", gEvents == 1);
	UInt32 mf = 1024; ck ("Blockgroesse", h.put (kAudioUnitProperty_MaximumFramesPerSlice, mf) == 0);
	ck ("Initialize", h.init () == 0 && h.init () == 0); sr = 96000; ck ("Format danach fest", h.put (kAudioUnitProperty_SampleRate, sr, 2) == kAudioUnitErr_PropertyNotWritable && h.put (kAudioUnitProperty_StreamFormat, f, 2) == 0);
	mf = 2048; ck ("Blockgroesse danach fest", h.put (kAudioUnitProperty_MaximumFramesPerSlice, mf) == kAudioUnitErr_Initialized);
	((OSStatus (*) (void*, AURenderCallback, void*))h.i->Lookup (0xf)) (h.i, note, nullptr); gPre = gPost = 0; gSane = true;
	ck ("Render 1/64/1024", !h.render (1) && !h.render (64) && !h.render (1024) && gSane); ck ("Render ohne Puffer", !h.render (512, false) && gSane); ck ("Render zu gross", h.render (1025) == kAudioUnitErr_TooManyFramesToProcess); ck ("falsche Pufferzahl", h.render (64, true, 1) == kAudio_ParamError);
	ck ("Render-Meldungen", gPre == 4 && gPost == 4); ((OSStatus (*) (void*, AURenderCallback, void*))h.i->Lookup (0x10)) (h.i, note, nullptr); h.render (64); ck ("Render-Meldungen aus", gPre == 4);
	AUChannelInfo ci[2]; ck ("Kanalangaben", h.val (kAudioUnitProperty_SupportedNumChannels, ci) == !fx); ck ("Instrumentzahl", h.val (kMusicDeviceProperty_InstrumentCount, c) == !fx);
	ck ("unbekannte Eigenschaft", h.info (4711, 0, 0, &n, &w) == kAudioUnitErr_InvalidProperty && n == 0); ck ("falscher Bereich", h.info (kAudioUnitProperty_ClassInfo, 1, 0, &n, &w) == kAudioUnitErr_InvalidScope);
	// jede Eigenschaft in jedem Bereich abfragen: gemeldete und gelieferte Groesse muessen passen, nichts darf ueberlaufen
	bool sizes = true; for (UInt32 id = 0; id < 1100; ++id) for (UInt32 s = 0; s < 9; ++s) for (UInt32 e = 0; e < 2; ++e) { UInt32 a = 7, b = 256; uint8_t buf[260]; memset (buf, 0xee, 260); OSStatus r1 = h.info (id, s, e, &a, &w), r2 = h.get (id, s, e, buf, &b);
		if (r1) { sizes = sizes && a == 0 && r2; continue; } if (r2 && r2 != kAudioUnitErr_PropertyNotInUse) sizes = false; if (!r2 && a != b) sizes = false; for (UInt32 k = a; k < 260; ++k) if (buf[k] != 0xee) sizes = false;
		if (!r2) { void* p[2]; memcpy (p, buf, 16); if (id == kAudioUnitProperty_ClassInfo || id == kAudioUnitProperty_MIDIOutputCallbackInfo) CFRelease (p[0]); if (id == kAudioUnitProperty_PresentPreset) CFRelease (p[1]); if (id == kAudioUnitProperty_CocoaUI) { CFRelease (p[0]); CFRelease (p[1]); } } }
	ck ("alle Groessen stimmen", sizes);
	UInt32 small = 4; AudioStreamBasicDescription part {}; ck ("kleiner Puffer", h.get (kAudioUnitProperty_StreamFormat, 2, 0, &part, &small) == 0 && small == 4);
	bool sel = true; for (int s : {1,2,3,4,5,6,7,9,0xa,0xb,0xe,0xf,0x10,0x11,0x12,0x101}) sel = sel && h.i->Lookup (s); ck ("Funktionen vorhanden", sel && !h.i->Lookup (999));
	AUPreset pp {-1, akfTestString ("Mein Preset")}, q {}; ck ("Preset-Name", !h.put (kAudioUnitProperty_PresentPreset, pp) && h.val (kAudioUnitProperty_PresentPreset, q) && O (q.presetName)->s == "Mein Preset"); CFRelease (q.presetName);
	ck ("Uninitialize", h.uninit () == 0 && h.render (64) == kAudioUnitErr_Uninitialized && h.init () == 0);
}

static akf::Bytes clip () { std::vector<akf::OutNote> o; int cs[4][4] = {{48,60,64,67},{45,60,64,69},{41,60,65,69},{43,59,62,67}}; for (int b = 0; b < 4; ++b) for (int p : cs[b]) o.push_back ({b * 4., b * 4 + 4., p, 90}); return akf::writeMidi (akf::Song {}, o, {}, "x", true); }

int main ()
{
	common (kAudioUnitType_MusicDevice); common (kAudioUnitType_MIDIProcessor);
	puts ("--- MIDI-Ausgang und Projekt"); auto mb = clip (); akf::Settings st; st.bass = 0; st.depth = 0;
	CFPropertyListRef saved = nullptr; std::string first;
	for (OSType type : {kAudioUnitType_MusicDevice, kAudioUnitType_MIDIProcessor}) {
		Host h (type); h.connect (); h.init (); h.model ().setSettings (st); h.model ().load (mb.data (), mb.size (), "x"); h.model ().setStartBar (17);
		gLog.clear (); gSane = true; h.play (62, 81); printf ("     %s\n", gLog.c_str ()); ck ("Akkorde an der Projektposition", gLog.rfind ("+48@64.00 +52@64.00 +55@64.00", 0) == 0 || gLog.find ("@64.00") != std::string::npos); ck ("Reihenfolge und Paare", gSane && held () == 0);
		if (first.empty ()) first = gLog; ck ("beide Arten gleich", first == gLog);
		ck ("Position im Fenster", h.model ().hostPlaying && std::fabs (h.model ().hostPos - 81) < .1 && h.model ().hostTempo == 100);
		h.play (64, 65); ck ("klingt", held () > 0); gPlay = false; h.render (512); ck ("Stopp beendet Noten", held () == 0);
		h.play (64, 65); h.reset (); h.render (512); ck ("Reset im Lauf: keine Haenger", gSane && held () > 0); gPlay = false; h.render (512); ck ("danach still", held () == 0);
		gEvents = 0; ((OSStatus (*) (void*, UInt32, AudioUnitPropertyListenerProc, void*))h.i->Lookup (0xa)) (h.i, kAudioUnitProperty_ClassInfo, listen, nullptr); akf::AuLink* l; h.val (akf::kAuLinkProperty, l); auto late = l->changed; late (); ck ("Aenderung an den Host gemeldet", gEvents == 1);
		if (!saved) { h.val (kAudioUnitProperty_ClassInfo, saved); akf::AuLink copy = *l; h.model ().viewW = 1000; (void)copy; }
	}
	{ // Daten des Instruments im MIDI-Effekt oeffnen
		Host h (kAudioUnitType_MIDIProcessor); gEvents = 0; ck ("Projekt laden", h.put (kAudioUnitProperty_ClassInfo, saved) == 0 && h.model ().analysis ().chords.size () == 4 && akf::Model::startBar (h.model ().song ()) == 17 && h.model ().settings () == st);
		CFDataRef d = CFDataCreate (nullptr, (const UInt8*)"Muell", 5); CFDictionarySetValue ((CFMutableDictionaryRef)saved, akfTestString ("akkordfinder"), d); ck ("kaputte Daten abgelehnt", h.put (kAudioUnitProperty_ClassInfo, saved) != 0 && h.model ().analysis ().chords.size () == 4);
		CFTypeRef x = d; ck ("falscher Typ abgelehnt", h.put (kAudioUnitProperty_ClassInfo, x) != 0); CFRelease (d); CFRelease (saved); }
	{ // Durchleiten im MIDI-Effekt
		Host h (kAudioUnitType_MIDIProcessor); h.connect (); h.init (); gBeat = 0; gPlay = false; gLog.clear (); gSane = true;
		h.send (0x90, 50, 80, 10); h.send (0xb0, 64, 127, 20); h.render (512); ck ("ohne Akkorde laeuft alles durch", held () == 1 && gLog.find ("b0.64.127") != std::string::npos);
		h.model ().setSettings (st); h.model ().load (mb.data (), mb.size (), "x"); gLog.clear (); gBeat = 1; gPlay = true; h.render (512); ck ("Pedal geloest", gLog.find ("b0.64.0") != std::string::npos); h.send (0x90, 51, 80, 0); h.send (0x80, 50, 0, 5); gBeat += 512 * gTempo / 60 / 48000; h.render (512); ck ("Wiedergabe: Eingang ersetzt, alte Note beendet", gAct[50] == 0 && gAct[51] == 0 && held () > 0);
		h.send (0x80, 51, 0, 0); gPlay = false; h.render (512); ck ("Stopp", held () == 0 && gSane); h.send (0x91, 70, 90, 9999); h.render (64); ck ("im Stopp wieder spielbar", held () == 1 && gSane); h.send (0x91, 70, 0, 0); h.render (64); ck ("Note aus", held () == 0);
		for (int k = 0; k < 5000; ++k) h.send (0xb0, 1, k & 127, k); ck ("Ueberlast", h.render (512) == 0 && gSane);
		std::function<void ()> late; { Host t (kAudioUnitType_MIDIProcessor); akf::AuLink* l; t.val (akf::kAuLinkProperty, l); late = l->changed; } late (); ck ("Fenster ueberlebt die Audio Unit", true); }
	ck ("alle CF-Objekte freigegeben", alive == 0); printf ("%s\n", bad ? "FEHLER" : "alles bestanden"); return bad;
}
