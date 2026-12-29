// Audio-Unit-Huelle (AUv2, nur macOS) mit zwei Komponenten:
//   aumu  Instrument mit stummem Ausgang und MIDI-Ausgang, entspricht dem VST3-Plugin
//   aumi  MIDI-Effekt, z. B. fuer den MIDI-FX-Platz in Logic Pro vor einem Instrument
#include "au.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace akf {
namespace {

constexpr OSType kSubType = 0x616b6b66, kManufacturer = 0x416b6b66; // 'akkf', 'Akkf' wie in Info-AU.plist
constexpr UInt32 kMaxChannels = 64;

struct CFOwner { // haelt eine Referenz
	CFTypeRef ref = nullptr;
	CFOwner () = default;
	CFOwner (const CFOwner&) = delete;
	~CFOwner () { set (nullptr); }
	void set (CFTypeRef r) { if (r) CFRetain (r); if (ref) CFRelease (ref); ref = r; }
	CFTypeRef copy () const { return ref ? CFRetain (ref) : nullptr; }
};

struct Unit {
	AudioComponentPlugInInterface api; // muss vorn stehen: der Host behandelt den Zeiger als Schnittstelle
	const OSType type;
	AudioComponentInstance instance = nullptr;
	std::shared_ptr<Model> model = std::make_shared<Model> ();

	// Das Fenster kann die Audio Unit ueberleben
	struct Back { std::mutex m; Unit* unit; };
	std::shared_ptr<Back> back = std::make_shared<Back> ();
	AuLink link;

	AudioStreamBasicDescription format {44100, kAudioFormatLinearPCM, kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved, 4, 1, 4, 2, 32, 0};
	UInt32 maxFrames = 1156;
	bool ready = false;
	std::atomic<OSStatus> lastError {noErr};
	std::vector<float> scratch;          // falls der Host keine Puffer mitgibt
	HostCallbackInfo host {};
	AUMIDIOutputCallbackStruct midiOut {};
	UInt32 offline = 0, allocate = 1;
	CFOwner presetName, globalName, outputName;
	SInt32 presetNumber = -1;

	struct Listener { AudioUnitPropertyID id; AudioUnitPropertyListenerProc proc; void* user; };
	struct Notify { AURenderCallback proc; void* user; };
	std::mutex lists;
	std::vector<Listener> listeners;
	static constexpr int kMaxNotify = 16;
	Notify notify[kMaxNotify]; int numNotify = 0;

	// Nur Audio-Thread
	ChordOut chords;
	std::atomic<bool> silence {false};   // nach Reset: klingende Noten beenden
	double lastBeat = -1e18;
	struct Midi { UInt32 offset; uint8_t len, b[3]; };
	static constexpr int kMaxMidi = 1024;
	Midi out[kMaxMidi]; int numOut = 0;
	alignas (8) uint8_t packets[4 + kMaxMidi * 16];
	// Eingehende Noten (nur MIDI-Effekt)
	std::mutex inLock;
	Midi in[kMaxMidi]; int numIn = 0;
	bool held[16][128] = {}, pedal[16] = {};

	explicit Unit (OSType t) : api {}, type (t)
	{
		back->unit = this;
		link.model = model;
		link.changed = [b = back] { std::lock_guard<std::mutex> l (b->m); if (b->unit) b->unit->stateChanged (); };
		presetName.set (CFSTR ("Untitled"));
	}
	~Unit () { std::lock_guard<std::mutex> l (back->m); back->unit = nullptr; }

	bool isEffect () const { return type == kAudioUnitType_MIDIProcessor; }

	void changed (AudioUnitPropertyID id, AudioUnitScope scope = kAudioUnitScope_Global, AudioUnitElement el = 0)
	{
		std::vector<Listener> l;
		{ std::lock_guard<std::mutex> g (lists); l = listeners; }
		for (auto& x : l) if (x.id == id) x.proc (x.user, instance, id, scope, el);
	}
	void stateChanged () { changed (kAudioUnitProperty_ClassInfo); changed (kAudioUnitProperty_PresentPreset); }

	// --- Eigenschaften ---------------------------------------------------
	bool validFormat (const AudioStreamBasicDescription& f) const
	{
		const UInt32 need = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
		if (!(f.mSampleRate > 0) || f.mFormatID != kAudioFormatLinearPCM || (f.mFormatFlags & need) != need || (f.mFormatFlags & kAudioFormatFlagIsBigEndian)) return false;
		if (f.mBitsPerChannel != 32 || f.mFramesPerPacket != 1 || f.mBytesPerFrame != 4 || f.mBytesPerPacket != 4) return false;
		if (!(f.mFormatFlags & kAudioFormatFlagIsNonInterleaved) && f.mChannelsPerFrame != 1) return false;
		return f.mChannelsPerFrame >= 1 && f.mChannelsPerFrame <= (isEffect () ? kMaxChannels : 2);
	}
	OSStatus setFormat (const AudioStreamBasicDescription& f, AudioUnitScope scope)
	{
		if (!validFormat (f)) return kAudioUnitErr_FormatNotSupported;
		if (f.mSampleRate == format.mSampleRate && f.mChannelsPerFrame == format.mChannelsPerFrame) return noErr;
		if (ready) return kAudioUnitErr_PropertyNotWritable;
		format.mSampleRate = f.mSampleRate; format.mChannelsPerFrame = f.mChannelsPerFrame;
		changed (kAudioUnitProperty_StreamFormat, scope);
		changed (kAudioUnitProperty_SampleRate, scope);
		return noErr;
	}
	CFOwner* nameOf (AudioUnitScope s, AudioUnitElement e) { return e ? nullptr : s == kAudioUnitScope_Global ? &globalName : s == kAudioUnitScope_Output ? &outputName : nullptr; }

	OSStatus info (AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, UInt32& size, bool& write)
	{
		size = 0; write = false;
		const bool global = scope == kAudioUnitScope_Global;
		auto is = [&] (UInt32 n, bool w) { size = n; write = w; return OSStatus (noErr); };
		switch (id) { // gelten nicht nur global
			case kAudioUnitProperty_StreamFormat:
			case kAudioUnitProperty_SampleRate:
				if (scope != kAudioUnitScope_Output && scope != kAudioUnitScope_Input && !global) return kAudioUnitErr_InvalidScope;
				if (scope == kAudioUnitScope_Input || el) return kAudioUnitErr_InvalidElement; // es gibt keinen Audio-Eingang
				return is (id == kAudioUnitProperty_SampleRate ? sizeof (Float64) : sizeof (AudioStreamBasicDescription), !ready);
			case kAudioUnitProperty_ElementCount: return scope > kAudioUnitScope_LayerItem ? kAudioUnitErr_InvalidScope : is (sizeof (UInt32), false);
			case kAudioUnitProperty_ParameterList: return scope > kAudioUnitScope_LayerItem ? kAudioUnitErr_InvalidScope : is (0, false);
			case kAudioUnitProperty_ParameterInfo: return kAudioUnitErr_InvalidParameter;
			case kAudioUnitProperty_ElementName: return nameOf (scope, el) ? is (sizeof (CFStringRef), true) : kAudioUnitErr_InvalidElement;
			case kAudioUnitProperty_ShouldAllocateBuffer: return scope != kAudioUnitScope_Output ? kAudioUnitErr_InvalidScope : el ? kAudioUnitErr_InvalidElement : is (sizeof (UInt32), true);
			default: break;
		}
		UInt32 n = 0; bool w = false;
		switch (id) {
			case kAudioUnitProperty_ClassInfo: n = sizeof (CFPropertyListRef); w = true; break;
			case kAudioUnitProperty_PresentPreset: n = sizeof (AUPreset); w = true; break;
			case kAudioUnitProperty_Latency:
			case kAudioUnitProperty_TailTime: n = sizeof (Float64); break;
			case kAudioUnitProperty_MaximumFramesPerSlice: n = sizeof (UInt32); w = true; break;
			case kAudioUnitProperty_LastRenderError: n = sizeof (OSStatus); break;
			case kAudioUnitProperty_SupportedNumChannels: if (isEffect ()) return kAudioUnitErr_InvalidProperty; n = 2 * sizeof (AUChannelInfo); break;
			case kAudioUnitProperty_HostCallbacks: n = sizeof (HostCallbackInfo); w = true; break;
			case kAudioUnitProperty_OfflineRender: n = sizeof (UInt32); w = true; break;
			case kMusicDeviceProperty_InstrumentCount: if (isEffect ()) return kAudioUnitErr_InvalidProperty; n = sizeof (UInt32); break;
			case kAudioUnitProperty_CocoaUI: n = sizeof (AudioUnitCocoaViewInfo); break;
			case kAudioUnitProperty_MIDIOutputCallbackInfo: n = sizeof (CFArrayRef); break;
			case kAudioUnitProperty_MIDIOutputCallback: n = sizeof (AUMIDIOutputCallbackStruct); w = true; break;
			case kAuLinkProperty: n = sizeof (AuLink*); break;
			default: return kAudioUnitErr_InvalidProperty;
		}
		return !global ? kAudioUnitErr_InvalidScope : el ? kAudioUnitErr_InvalidElement : is (n, w);
	}

	// v hat mindestens die von info() genannte Groesse
	OSStatus get (AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, void* v)
	{
		auto put = [&] (const auto& x) { memcpy (v, &x, sizeof x); return OSStatus (noErr); };
		switch (id) {
			case kAudioUnitProperty_StreamFormat: return put (format);
			case kAudioUnitProperty_SampleRate: return put (format.mSampleRate);
			case kAudioUnitProperty_ElementCount: return put (UInt32 (scope == kAudioUnitScope_Global || scope == kAudioUnitScope_Output ? 1 : 0));
			case kAudioUnitProperty_ParameterList: return noErr;
			case kAudioUnitProperty_ElementName: { CFTypeRef n = nameOf (scope, el)->copy (); return n ? put (n) : OSStatus (kAudioUnitErr_PropertyNotInUse); }
			case kAudioUnitProperty_ShouldAllocateBuffer: return put (allocate);
			case kAudioUnitProperty_ClassInfo: return put (saveState ());
			case kAudioUnitProperty_PresentPreset: return put (AUPreset {presetNumber, static_cast<CFStringRef> (presetName.copy ())});
			case kAudioUnitProperty_Latency:
			case kAudioUnitProperty_TailTime: return put (Float64 (0));
			case kAudioUnitProperty_MaximumFramesPerSlice: return put (maxFrames);
			case kAudioUnitProperty_LastRenderError: return put (lastError.exchange (noErr));
			case kAudioUnitProperty_SupportedNumChannels: { const AUChannelInfo c[2] = {{0, 2}, {0, 1}}; return put (c); }
			case kAudioUnitProperty_HostCallbacks: return put (host);
			case kAudioUnitProperty_OfflineRender: return put (offline);
			case kMusicDeviceProperty_InstrumentCount: return put (UInt32 (0));
			case kAudioUnitProperty_CocoaUI: { AudioUnitCocoaViewInfo i {}; return auCocoaView (i) ? put (i) : OSStatus (kAudioUnitErr_InvalidProperty); }
			case kAudioUnitProperty_MIDIOutputCallbackInfo: { const void* n[1] = {CFSTR ("Akkorde")}; return put (CFArrayCreate (nullptr, n, 1, &kCFTypeArrayCallBacks)); }
			case kAudioUnitProperty_MIDIOutputCallback: return put (midiOut);
			case kAuLinkProperty: return put (&link);
			default: return kAudioUnitErr_InvalidProperty;
		}
	}

	OSStatus set (AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el, const void* v, UInt32 size)
	{
		UInt32 need = 0; bool write = false;
		if (OSStatus e = info (id, scope, el, need, write)) return e;
		if (id == kAudioUnitProperty_StreamFormat) { // hinter der Pruefung: gleiches Format ist auch im Betrieb erlaubt
			if (size < 36) return kAudioUnitErr_InvalidPropertyValue;
			AudioStreamBasicDescription f {}; memcpy (&f, v, 36);
			return setFormat (f, scope);
		}
		if (id == kAudioUnitProperty_SampleRate) {
			if (size < sizeof (Float64)) return kAudioUnitErr_InvalidPropertyValue;
			AudioStreamBasicDescription f = format; memcpy (&f.mSampleRate, v, sizeof (Float64));
			return setFormat (f, scope);
		}
		if (!write) return kAudioUnitErr_PropertyNotWritable;
		auto take = [&] (auto& x) { if (size < sizeof x) return false; memcpy (&x, v, sizeof x); return true; };
		constexpr OSStatus bad = kAudioUnitErr_InvalidPropertyValue;
		switch (id) {
			case kAudioUnitProperty_ClassInfo: { CFPropertyListRef p = nullptr; if (!take (p) || !p) return bad; if (OSStatus e = restoreState (p)) return e; break; }
			case kAudioUnitProperty_PresentPreset: {
				AUPreset p {}; if (!take (p) || !p.presetName) return bad;
				if (p.presetNumber >= 0) return bad; // keine Werksprogramme
				presetName.set (p.presetName); presetNumber = p.presetNumber; break;
			}
			case kAudioUnitProperty_MaximumFramesPerSlice: { UInt32 n = 0; if (!take (n) || !n) return bad; if (n != maxFrames && ready) return kAudioUnitErr_Initialized; maxFrames = n; break; }
			case kAudioUnitProperty_HostCallbacks: { HostCallbackInfo h {}; memcpy (&h, v, std::min<size_t> (size, sizeof h)); host = h; break; }
			case kAudioUnitProperty_OfflineRender: if (!take (offline)) return bad; break;
			case kAudioUnitProperty_ShouldAllocateBuffer: if (ready) return kAudioUnitErr_Initialized; if (!take (allocate)) return bad; break;
			case kAudioUnitProperty_ElementName: { CFStringRef n = nullptr; if (!take (n)) return bad; nameOf (scope, el)->set (n); break; }
			case kAudioUnitProperty_MIDIOutputCallback: if (!take (midiOut)) return bad; break;
			default: return kAudioUnitErr_InvalidProperty;
		}
		changed (id, scope, el);
		return noErr;
	}

	OSStatus clear (AudioUnitPropertyID id, AudioUnitScope scope, AudioUnitElement el) // SetProperty ohne Daten
	{
		if (id == kAudioUnitProperty_HostCallbacks && scope == kAudioUnitScope_Global) host = {};
		else if (id == kAudioUnitProperty_MIDIOutputCallback && scope == kAudioUnitScope_Global) midiOut = {};
		else return kAudioUnitErr_InvalidPropertyValue;
		changed (id, scope, el);
		return noErr;
	}

	// --- Projektspeicherung ------------------------------------------------
	CFPropertyListRef saveState () const
	{
		CFMutableDictionaryRef d = CFDictionaryCreateMutable (nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
		auto num = [&] (CFStringRef key, OSType x) { SInt32 n = (SInt32)x; CFNumberRef r = CFNumberCreate (nullptr, kCFNumberSInt32Type, &n); CFDictionarySetValue (d, key, r); CFRelease (r); };
		auto data = [&] (CFStringRef key, const Bytes& b) { CFDataRef r = CFDataCreate (nullptr, b.data (), (CFIndex)b.size ()); CFDictionarySetValue (d, key, r); CFRelease (r); };
		num (CFSTR ("version"), 0);
		num (CFSTR ("type"), type);
		num (CFSTR ("subtype"), kSubType);
		num (CFSTR ("manufacturer"), kManufacturer);
		data (CFSTR ("data"), {});
		data (CFSTR ("akkordfinder"), model->saveState ());
		CFDictionarySetValue (d, CFSTR ("name"), presetName.ref);
		return d;
	}
	OSStatus restoreState (CFPropertyListRef p)
	{
		if (CFGetTypeID (p) != CFDictionaryGetTypeID ()) return kAudioUnitErr_InvalidPropertyValue;
		auto d = static_cast<CFDictionaryRef> (p);
		auto is = [&] (CFStringRef key, OSType want) {
			auto n = static_cast<CFNumberRef> (CFDictionaryGetValue (d, key));
			SInt32 x = 0;
			return n && CFGetTypeID (n) == CFNumberGetTypeID () && CFNumberGetValue (n, kCFNumberSInt32Type, &x) && (OSType)x == want;
		};
		// Der Typ wird nicht geprueft: Instrument und MIDI-Effekt lesen dieselben Daten
		if (!is (CFSTR ("version"), 0) || !is (CFSTR ("subtype"), kSubType) || !is (CFSTR ("manufacturer"), kManufacturer)) return kAudioUnitErr_InvalidPropertyValue;
		auto b = static_cast<CFDataRef> (CFDictionaryGetValue (d, CFSTR ("akkordfinder")));
		if (b && (CFGetTypeID (b) != CFDataGetTypeID () || !model->loadState (CFDataGetBytePtr (b), (size_t)CFDataGetLength (b)))) return kAudioUnitErr_InvalidPropertyValue;
		auto n = static_cast<CFStringRef> (CFDictionaryGetValue (d, CFSTR ("name")));
		presetName.set (n && CFGetTypeID (n) == CFStringGetTypeID () ? n : CFSTR ("Untitled"));
		presetNumber = -1;
		changed (kAudioUnitProperty_PresentPreset);
		return noErr;
	}

	// --- Verarbeitung ------------------------------------------------------
	OSStatus initialize ()
	{
		if (ready) return noErr;
		scratch.assign ((size_t)maxFrames * format.mChannelsPerFrame, 0.f);
		ready = true;
		return noErr;
	}
	void uninitialize ()
	{
		ready = false;
		chords.reset ();
		{ std::lock_guard<std::mutex> l (inLock); numIn = 0; }
		memset (held, 0, sizeof held); memset (pedal, 0, sizeof pedal);
	}

	void receive (UInt32 status, UInt32 d1, UInt32 d2, UInt32 offset)
	{
		const uint8_t s = (uint8_t)status, kind = s & 0xf0;
		if (!isEffect () || kind < 0x80 || kind == 0xf0) return; // das Instrument wertet keine Eingabe aus
		const uint8_t len = kind == 0xc0 || kind == 0xd0 ? 2 : 3;
		std::lock_guard<std::mutex> l (inLock);
		if (numIn < kMaxMidi / 2) in[numIn++] = {offset, len, {s, uint8_t (d1 & 127), uint8_t (d2 & 127)}};
	}
	void emit (const Midi& m) { if (numOut < kMaxMidi) out[numOut++] = m; }

	// MIDI-Effekt: Eingehendes laeuft durch, ausser wenn gerade Akkorde ausgegeben werden.
	// Begonnene Noten und ein getretenes Pedal werden immer zu Ende gefuehrt.
	void passThrough (bool replace, UInt32 frames)
	{
		std::lock_guard<std::mutex> l (inLock);
		if (replace) for (int c = 0; c < 16; ++c) if (pedal[c]) { emit ({0, 3, {uint8_t (0xb0 | c), 64, 0}}); pedal[c] = false; }
		for (int i = 0; i < numIn; ++i) {
			Midi m = in[i];
			m.offset = std::min (m.offset, frames - 1);
			const int c = m.b[0] & 15, kind = m.b[0] & 0xf0;
			if (kind == 0x90 && m.b[2]) { if (replace) continue; held[c][m.b[1]] = true; }
			else if (kind == 0x90 || kind == 0x80) { if (!held[c][m.b[1]]) continue; held[c][m.b[1]] = false; }
			else { if (replace) continue; if (kind == 0xb0 && m.b[1] == 64) pedal[c] = m.b[2] >= 64; }
			emit (m);
		}
		numIn = 0;
	}

	void process (const AudioTimeStamp* ts, UInt32 frames)
	{
		Float64 beat = 0, tempo = 0;
		const bool haveBeat = host.beatAndTempoProc && host.beatAndTempoProc (host.hostUserData, &beat, &tempo) == noErr && std::isfinite (beat);
		if (!(tempo > 0) || !std::isfinite (tempo)) tempo = 120;
		Boolean on = 0, rec = 0, ch = 0, cyc = 0; Float64 smp = 0, c0 = 0, c1 = 0;
		bool playing = false;
		if (host.transportStateProc2 && host.transportStateProc2 (host.hostUserData, &on, &rec, &ch, &smp, &cyc, &c0, &c1) == noErr) playing = on;
		else if (host.transportStateProc && host.transportStateProc (host.hostUserData, &on, &ch, &smp, &cyc, &c0, &c1) == noErr) playing = on;
		else playing = haveBeat && lastBeat > -1e17 && beat != lastBeat; // Host nennt nur die Position
		playing = playing && haveBeat;
		if (haveBeat) {
			lastBeat = beat;
			model->hostTempo.store (tempo, std::memory_order_relaxed);
			model->hostPos.store (beat, std::memory_order_relaxed);
			model->hostValid.store (true, std::memory_order_relaxed);
		}
		model->hostPlaying.store (playing, std::memory_order_relaxed);

		bool fresh = false;
		const Schedule* s = model->schedule.acquire (fresh);
		const double per = tempo / 60 / format.mSampleRate;
		numOut = 0;
		if (isEffect ()) passThrough (playing && s && s->enabled && !s->notes.empty (), frames);
		auto add = [this] (const ChordOut::Ev& e) { emit ({(UInt32)e.offset, 3, {uint8_t (e.on ? 0x90 : 0x80), (uint8_t)e.pitch, (uint8_t)e.vel}}); };
		if (silence.exchange (false)) chords.process (s, false, false, beat, (int)frames, per, add);
		chords.process (s, fresh, playing, beat, (int)frames, playing ? per : 0, add);
		send (ts);
	}

	void send (const AudioTimeStamp* ts)
	{
		if (!numOut || !midiOut.midiOutputCallback) return;
		for (int i = 1; i < numOut; ++i) { Midi m = out[i]; int j = i; while (j > 0 && m.offset < out[j - 1].offset) { out[j] = out[j - 1]; --j; } out[j] = m; }
		// MIDIPacketList von Hand: Zeitstempel ist der Versatz in Samples innerhalb des Blocks
		uint8_t* p = packets + 4;
		for (int i = 0; i < numOut; ++i) {
			const UInt64 t = out[i].offset; const uint16_t n = out[i].len;
			memcpy (p, &t, 8); memcpy (p + 8, &n, 2); memcpy (p + 10, out[i].b, n);
			p += 10 + n;
#if defined(__arm64__) || defined(__aarch64__)
			p += (4 - (p - packets) % 4) % 4; // auf ARM sind Pakete auf 4 Byte ausgerichtet
#endif
		}
		const UInt32 n = (UInt32)numOut;
		memcpy (packets, &n, 4);
		midiOut.midiOutputCallback (midiOut.userData, ts, 0, reinterpret_cast<const MIDIPacketList*> (packets));
	}

	OSStatus render (AudioUnitRenderActionFlags* flags, const AudioTimeStamp* ts, UInt32 bus, UInt32 frames, AudioBufferList* io)
	{
		if (!ts || !io) return kAudio_ParamError;
		AudioUnitRenderActionFlags own = 0;
		if (!flags) flags = &own;
		auto fail = [&] (OSStatus e) { lastError = e; return e; };
		if (!ready) return fail (kAudioUnitErr_Uninitialized);
		if (frames > maxFrames) return fail (kAudioUnitErr_TooManyFramesToProcess);
		if (bus) return fail (kAudioUnitErr_InvalidElement);
		const UInt32 bytes = frames * 4;
		if (io->mNumberBuffers != format.mChannelsPerFrame) return fail (kAudio_ParamError);
		for (UInt32 i = 0; i < io->mNumberBuffers; ++i) if (io->mBuffers[i].mData && io->mBuffers[i].mDataByteSize < bytes) return fail (kAudio_ParamError);

		Notify n[kMaxNotify]; int count;
		{ std::lock_guard<std::mutex> l (lists); count = numNotify; std::copy (notify, notify + count, n); }
		auto tell = [&] (UInt32 extra) { for (int i = 0; i < count; ++i) { AudioUnitRenderActionFlags f = *flags | extra; n[i].proc (n[i].user, &f, ts, bus, frames, io); } };
		tell (kAudioUnitRenderAction_PreRender);
		for (UInt32 i = 0; i < io->mNumberBuffers; ++i) {
			AudioBuffer& b = io->mBuffers[i];
			if (!b.mData) b.mData = scratch.data () + (size_t)i * maxFrames;
			b.mNumberChannels = 1; b.mDataByteSize = bytes;
			memset (b.mData, 0, bytes);
		}
		*flags &= ~(AudioUnitRenderActionFlags)kAudioUnitRenderAction_OutputIsSilence; // sonst koennte der Host das Plugin schlafen legen
		if (frames) process (ts, frames);
		tell (kAudioUnitRenderAction_PostRender);
		return noErr;
	}
};

// --- Funktionen, die der Host ueber Lookup erhaelt -------------------------
Unit& u (void* self) { return *static_cast<Unit*> (self); }

OSStatus open (void* self, AudioComponentInstance inst) { u (self).instance = inst; u (self).model->loadSettings (); return noErr; }
OSStatus close (void* self) { delete static_cast<Unit*> (self); return noErr; }
OSStatus initialize (void* self) { return u (self).initialize (); }
OSStatus uninitialize (void* self) { u (self).uninitialize (); return noErr; }
OSStatus propertyInfo (void* self, AudioUnitPropertyID id, AudioUnitScope s, AudioUnitElement e, UInt32* size, Boolean* writable)
{
	UInt32 n = 0; bool w = false;
	const OSStatus r = u (self).info (id, s, e, n, w);
	if (size) *size = n;
	if (writable) *writable = w;
	return r;
}
OSStatus getProperty (void* self, AudioUnitPropertyID id, AudioUnitScope s, AudioUnitElement e, void* data, UInt32* size)
{
	if (!size) return kAudio_ParamError;
	UInt32 n = 0; bool w = false;
	const OSStatus r = u (self).info (id, s, e, n, w);
	if (r != noErr || !data) { *size = n; return r; }
	const UInt32 room = *size;
	if (!room && n) return kAudio_ParamError;
	alignas (8) uint8_t tmp[256] = {};
	const OSStatus g = n <= sizeof tmp ? u (self).get (id, s, e, tmp) : kAudio_ParamError;
	*size = g == noErr ? std::min (room, n) : 0;
	if (g == noErr) memcpy (data, tmp, *size);
	return g;
}
OSStatus setProperty (void* self, AudioUnitPropertyID id, AudioUnitScope s, AudioUnitElement e, const void* data, UInt32 size)
{
	if (!data && !size) return u (self).clear (id, s, e);
	return !data || !size ? OSStatus (kAudio_ParamError) : u (self).set (id, s, e, data, size);
}
OSStatus addListener (void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc p, void* user)
{
	if (!p) return kAudio_ParamError;
	std::lock_guard<std::mutex> l (u (self).lists);
	u (self).listeners.push_back ({id, p, user});
	return noErr;
}
OSStatus removeListeners (void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc p, void* user, bool any)
{
	std::lock_guard<std::mutex> l (u (self).lists);
	auto& v = u (self).listeners;
	v.erase (std::remove_if (v.begin (), v.end (), [&] (const Unit::Listener& x) { return x.id == id && x.proc == p && (any || x.user == user); }), v.end ());
	return noErr;
}
OSStatus removeListener (void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc p) { return removeListeners (self, id, p, nullptr, true); }
OSStatus removeListenerUser (void* self, AudioUnitPropertyID id, AudioUnitPropertyListenerProc p, void* user) { return removeListeners (self, id, p, user, false); }
OSStatus addNotify (void* self, AURenderCallback p, void* user)
{
	Unit& x = u (self);
	std::lock_guard<std::mutex> l (x.lists);
	if (!p || x.numNotify >= Unit::kMaxNotify) return kAudio_ParamError;
	x.notify[x.numNotify++] = {p, user};
	return noErr;
}
OSStatus removeNotify (void* self, AURenderCallback p, void* user)
{
	Unit& x = u (self);
	std::lock_guard<std::mutex> l (x.lists);
	x.numNotify = (int)(std::remove_if (x.notify, x.notify + x.numNotify, [&] (const Unit::Notify& n) { return n.proc == p && n.user == user; }) - x.notify);
	return noErr;
}
// Das Plugin hat keine automatisierbaren Parameter
OSStatus getParameter (void*, AudioUnitParameterID, AudioUnitScope, AudioUnitElement, AudioUnitParameterValue*) { return kAudioUnitErr_InvalidParameter; }
OSStatus setParameter (void*, AudioUnitParameterID, AudioUnitScope, AudioUnitElement, AudioUnitParameterValue, UInt32) { return kAudioUnitErr_InvalidParameter; }
OSStatus scheduleParameters (void*, const void*, UInt32 n) { return n ? OSStatus (kAudioUnitErr_InvalidParameter) : OSStatus (noErr); }
OSStatus reset (void* self, AudioUnitScope, AudioUnitElement) { u (self).silence = true; return noErr; }
OSStatus render (void* self, AudioUnitRenderActionFlags* f, const AudioTimeStamp* t, UInt32 bus, UInt32 n, AudioBufferList* io) { return u (self).render (f, t, bus, n, io); }
OSStatus midiEvent (void* self, UInt32 s, UInt32 a, UInt32 b, UInt32 offset) { u (self).receive (s, a, b, offset); return noErr; }
OSStatus sysEx (void*, const UInt8*, UInt32) { return noErr; }
OSStatus instrument (void*, MusicDeviceInstrumentID) { return noErr; }
OSStatus startNote (void*, MusicDeviceInstrumentID, MusicDeviceGroupID, NoteInstanceID* id, UInt32, const void*) { if (id) *id = 0; return noErr; }
OSStatus stopNote (void*, MusicDeviceGroupID, NoteInstanceID, UInt32) { return noErr; }

AudioComponentMethod lookup (SInt16 sel)
{
	auto m = [] (auto* f) { return reinterpret_cast<AudioComponentMethod> (f); };
	switch (sel) {
		case kAudioUnitInitializeSelect: return m (initialize);
		case kAudioUnitUninitializeSelect: return m (uninitialize);
		case kAudioUnitGetPropertyInfoSelect: return m (propertyInfo);
		case kAudioUnitGetPropertySelect: return m (getProperty);
		case kAudioUnitSetPropertySelect: return m (setProperty);
		case kAudioUnitAddPropertyListenerSelect: return m (addListener);
		case kAudioUnitRemovePropertyListenerSelect: return m (removeListener);
		case kAudioUnitRemovePropertyListenerWithUserDataSelect: return m (removeListenerUser);
		case kAudioUnitAddRenderNotifySelect: return m (addNotify);
		case kAudioUnitRemoveRenderNotifySelect: return m (removeNotify);
		case kAudioUnitGetParameterSelect: return m (getParameter);
		case kAudioUnitSetParameterSelect: return m (setParameter);
		case kAudioUnitScheduleParametersSelect: return m (scheduleParameters);
		case kAudioUnitResetSelect: return m (reset);
		case kAudioUnitRenderSelect: return m (render);
		case kMusicDeviceMIDIEventSelect: return m (midiEvent);
		case kMusicDeviceSysExSelect: return m (sysEx);
		case kMusicDevicePrepareInstrumentSelect:
		case kMusicDeviceReleaseInstrumentSelect: return m (instrument);
		case kMusicDeviceStartNoteSelect: return m (startNote);
		case kMusicDeviceStopNoteSelect: return m (stopNote);
		default: return nullptr;
	}
}

} // namespace
} // namespace akf

// Eintrittspunkt beider Komponenten, siehe factoryFunction in Info-AU.plist
extern "C" __attribute__ ((visibility ("default"))) void* AkkordfinderAUFactory (const AudioComponentDescription* d)
{
	if (!d || (d->componentType != kAudioUnitType_MusicDevice && d->componentType != kAudioUnitType_MIDIProcessor)) return nullptr;
	auto* x = new akf::Unit (d->componentType);
	x->api.Open = akf::open;
	x->api.Close = akf::close;
	x->api.Lookup = akf::lookup;
	return &x->api;
}
