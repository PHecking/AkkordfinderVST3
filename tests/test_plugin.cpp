// Spielt dem Plugin wie eine DAW Bloecke vor und prueft MIDI-Ausgang, Loeschen und gespeicherten Zustand.
#include "../src/platform.h"
#include "public.sdk/source/vst/hosting/eventlist.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/vst/ivstevents.h"
#include <cstdio>
#include <cmath>
using namespace Steinberg; using namespace Steinberg::Vst;
static std::shared_ptr<akf::Model> gModel;
namespace akf { IPlugView* createPlugView (std::shared_ptr<Model> m, std::function<void ()>) { gModel = m; return nullptr; } }
extern "C" IPluginFactory* PLUGIN_API GetPluginFactory ();
struct N { double on, off; int p; };
int main ()
{
	IPluginFactory* f = GetPluginFactory (); PClassInfo ci; f->getClassInfo (0, &ci);
	auto make = [&] { IComponent* c = nullptr; f->createInstance (ci.cid, IComponent::iid, (void**)&c); static HostApplication h; c->initialize (&h); return c; };
	auto names = [&] { std::string r; for (auto& c : gModel->analysis ().chords) r += c.name + "@" + std::to_string ((int)c.on) + " "; return r; };
	IComponent* c = make (); FUnknownPtr<IAudioProcessor> ap (c); FUnknownPtr<IEditController> ec (c);
	ec->createView ("editor");
	ProcessSetup ps {kRealtime, kSample32, 512, 48000}; ap->setupProcessing (ps); c->setActive (true); ap->setProcessing (true);
	int bad = 0;
	auto check = [&] (const char* w, std::string g, std::string e) { bool ok = g == e; bad += !ok; printf ("%s %s: %s\n", ok ? "ok  " : "FAIL", w, g.c_str ()); };
	std::vector<N> pop; int cs[4][4] = {{48,60,64,67},{45,60,64,69},{41,60,65,69},{43,59,62,67}};
	for (int b = 0; b < 4; ++b) for (int p : cs[b]) pop.push_back ({64. + b * 4, 64 + b * 4 + 3.9, p});
	{ std::vector<akf::OutNote> on; for (auto& n : pop) on.push_back ({n.on - 64, n.off - 64, n.p, 90}); akf::Bytes mb = akf::writeMidi (akf::Song {}, on, {}, "x", true); gModel->load (mb.data (), mb.size (), "x"); }
	check ("Laden", names (), "C@0 Am@4 F@8 G@12 ");
	gModel->clear (); check ("Loeschen", names () + (gModel->canUndoClear () ? "leer" : "?"), "leer");
	{ akf::Bytes z = gModel->saveState (); akf::Model e; check ("leeres Projekt speicherbar", e.loadState (z.data (), z.size ()) && e.song ().notes.empty () ? "ok" : "?", "ok"); }
	bool un = gModel->undoClear (); check ("Rueckgaengig", (un ? "" : "?") + names (), "C@0 Am@4 F@8 G@12 "); check ("nur einmal", gModel->undoClear () ? "?" : "ok", "ok");
	akf::Settings st; st.depth = 0; st.bass = 0; st.theme = 3; st.extras = 1; st.names = 2; st.german = 0; st.lang = 1; gModel->setSettings (st);
	gModel->viewW = 1200; gModel->viewH = 700;
	gModel->hostValid = true; gModel->hostPos = 36.5; gModel->setOriginToCursor ();
	{ auto v = gModel->song ().edits; akf::Edit e = akf::editFrom (gModel->analysis ().chords[1]); e.root = e.bass = 2; e.tones = {0, 3, 7, 10}; e.suffix = "m7"; akf::paintEdit (v, e); gModel->setEdits (v, true); }
	check ("Bearbeitet", names (), "C@0 Dm7@4 F@8 G@12 ");
	MemoryStream ms; c->getState (&ms); ms.seek (0, IBStream::kIBSeekSet, nullptr); auto old = names ();
	IComponent* c2 = make (); FUnknownPtr<IEditController> (c2)->createView ("editor"); c2->setState (&ms);
	check ("Projekt neu geladen", names (), old); check ("Beginn gespeichert", gModel->song ().origin == 36.5 ? "ok" : "?", "ok"); check ("Einstellungen", gModel->settings () == st ? "ok" : "?", "ok");
	check ("Fenstergroesse", std::to_string (gModel->viewW) + "x" + std::to_string (gModel->viewH), "1200x700");
	{ auto saved = gModel->song ().edits; gModel->setEdits ({}, false); auto b = gModel->saveState (); gModel->setEdits (saved, false); b.erase (b.begin () + 12, b.begin () + 14); { auto b7 = b; b7[3] = '7'; akf::Model m7; check ("Projekt aus Version 2.0", m7.loadState (b7.data (), b7.size ()) && m7.settings ().names == 2 && m7.settings ().german == 1 && m7.settings ().lang == 0 && m7.viewH == 700 && m7.analysis ().chords.size () == 4 ? "ok" : "?", "ok"); } b.erase (b.begin () + 11); { auto b6 = b; b6[3] = '6'; akf::Model m6; check ("Projekt aus Version 1.7", m6.loadState (b6.data (), b6.size ()) && m6.settings ().theme == 3 && m6.viewH == 700 && m6.analysis ().chords.size () == 4 ? "ok" : "?", "ok"); } b.resize (b.size () - 4); { auto b5 = b; b5[3] = '5'; akf::Model m5; check ("Projekt aus Version 1.6", m5.loadState (b5.data (), b5.size ()) && m5.settings ().theme == 3 && m5.analysis ().chords.size () == 4 ? "ok" : "?", "ok"); } b.erase (b.begin () + 10); auto b4 = b; b4[3] = '4'; akf::Model m4; check ("Projekt aus Version 1.4", m4.loadState (b4.data (), b4.size ()) && m4.song ().origin == 36.5 && m4.settings ().midiOut == 1 && m4.viewH == 700 ? "ok" : "?", "ok"); b.erase (b.begin () + 14, b.begin () + 22); auto b3 = b; b3[3] = '3'; akf::Model m3; check ("Projekt aus Version 1.3", m3.loadState (b3.data (), b3.size ()) && m3.settings ().theme == 3 && m3.viewH == 700 && m3.analysis ().chords.size () == 4 ? "ok" : "?", "ok"); auto b2 = b; b2.erase (b2.begin () + 8, b2.begin () + 10); b2[3] = '2'; akf::Model m2; check ("Projekt aus Version 1.1", m2.loadState (b2.data (), b2.size ()) && m2.viewW == 1200 && m2.settings ().theme == 0 && m2.analysis ().chords.size () == 4 ? "ok" : "?", "ok"); b.erase (b.begin () + 8, b.begin () + 14); b[3] = '1'; akf::Model alt; check ("Projekt aus Version 1.0", alt.loadState (b.data (), b.size ()) && alt.analysis ().chords.size () == 4 && alt.viewW == 840 ? "ok" : "?", "ok"); }
	{ bool ok = gModel->saveSettings (); akf::Model d; ok = ok && d.loadSettings () && d.settings () == st && d.viewW == 1200; check ("Standard-Einstellungen", ok ? "ok" : "?", "ok");
	  IComponent* c3 = make (); FUnknownPtr<IEditController> (c3)->createView ("editor"); check ("neue Instanz uebernimmt Standard", gModel->settings () == st && gModel->song ().notes.empty () ? "ok" : "?", "ok"); c3->terminate (); c3->release ();
	  FILE* f = fopen ("/tmp/bad.akkordfinder", "w"); fputs ("quatsch", f); fclose (f); check ("fremde Datei abgelehnt", d.loadSettings ("/tmp/bad.akkordfinder") ? "nein" : "ok", "ok"); }
	{ // MIDI-Ausgang: Bloecke wie in der DAW, Ereignisse mit Projektzeit protokollieren
		IComponent* c5 = make (); FUnknownPtr<IAudioProcessor> a5 (c5); FUnknownPtr<IEditController> (c5)->createView ("editor"); a5->setupProcessing (ps); c5->setActive (true);
		akf::Song sg; for (int b = 0; b < 4; ++b) for (int p : cs[b]) sg.notes.push_back ({b * 4., b * 4 + 4., p, 90, 0}); sg.normalize ();
		std::vector<akf::OutNote> on; for (auto& n : sg.notes) on.push_back ({n.on, n.off, n.pitch, 90}); akf::Bytes mb = akf::writeMidi (sg, on, {}, "x", true); gModel->load (mb.data (), mb.size (), "x");
		akf::Settings s5; s5.bass = 0; s5.depth = 0; gModel->setSettings (s5); gModel->hostValid = true; gModel->hostPos = 64; gModel->setOriginToCursor ();
		double per = 100. / 60 / 48000; int act[128] = {}; std::string log; bool sorted = true, range = true;
		auto block = [&] (double t, bool playing, int len = 512) {
			float l[2048], r[2048]; float* ch[2] = {l, r}; ProcessData d; EventList out (512); ProcessContext x {}; AudioBusBuffers o; o.numChannels = 2; o.channelBuffers32 = ch;
			x.state = ProcessContext::kProjectTimeMusicValid | ProcessContext::kTempoValid | (playing ? ProcessContext::kPlaying : 0); x.sampleRate = 48000; x.tempo = 100; x.projectTimeMusic = t;
			d.symbolicSampleSize = kSample32; d.numSamples = len; d.numOutputs = 1; d.outputs = &o; d.outputEvents = &out; d.processContext = &x; a5->process (d); int last = 0;
			for (int i = 0; i < out.getEventCount (); ++i) { Event e; out.getEvent (i, e); sorted = sorted && e.sampleOffset >= last; last = e.sampleOffset; range = range && last < len; bool n = e.type == Event::kNoteOnEvent; int p = n ? e.noteOn.pitch : e.noteOff.pitch; act[p] += n ? 1 : -1; if (act[p] < 0 || act[p] > 1) range = false; char b[32]; snprintf (b, 32, "%c%d@%.2f ", n ? '+' : '-', p, t + last * per); log += b; } };
		auto held = [&] { int n = 0; for (int a : act) n += a; return n; };
		auto run = [&] (double a, double b) { double t = a; for (; t < b; t += 512 * per) block (t, true); return t; };
		run (62, 81); check ("MIDI-Out Noten", log, "+48@64.00 +52@64.00 +55@64.00 -55@68.00 -52@68.00 -48@68.00 +57@68.00 +60@68.00 +64@68.00 -64@72.00 -60@72.00 -57@72.00 +53@72.00 +57@72.00 +60@72.00 -60@76.00 -57@76.00 -53@76.00 +55@76.00 +59@76.00 +62@76.00 -62@80.00 -59@80.00 -55@80.00 ");
		check ("nichts haengt", std::to_string (held ()), "0"); log.clear ();
		double t = run (65, 66); check ("Start mitten im Akkord", log, "+48@65.00 +52@65.00 +55@65.00 "); log.clear ();
		{ akf::Settings q = s5; q.theme = 2; gModel->setSettings (q); } block (t, true); t += 512 * per; check ("Farbwechsel ohne Neuanschlag", log, "");
		{ akf::Settings q = s5; q.bass = 1; gModel->setSettings (q); } block (t, true); t += 512 * per; check ("Basston kommt sofort dazu", std::to_string (held ()) + (log.substr (0, 3) == "+36" ? " +36" : " ?"), "4 +36");
		{ gModel->clear (); } block (t, true); t += 512 * per; check ("Loeschen beendet klingende Toene", std::to_string (held ()), "0"); gModel->undoClear (); block (t, true); t += 512 * per; check ("Rueckgaengig klingt weiter", std::to_string (held ()), "4");
		block (t, false); check ("Stopp beendet alles", std::to_string (held ()), "0"); log.clear ();
		run (76.5, 78); run (64, 65); check ("Loop", std::to_string (held ()), "4"); { akf::Settings q = s5; q.midiOut = 0; gModel->setSettings (q); } run (65, 65.1); check ("MIDI-Out aus", std::to_string (held ()), "0");
		gModel->setSettings (s5); unsigned rnd = 7; double q = 60; for (int i = 0; i < 20000; ++i) { rnd = rnd * 1103515245u + 12345u; int len = 1 + (rnd >> 16) % 2048; if ((rnd >> 8) % 97 == 0) q = 60 + (rnd >> 12) % 24; if (i % 211 == 0) { akf::Settings z = s5; z.depth = i % 3; z.voicing = i % 2; z.bass = i / 211 % 2; gModel->setSettings (z); } block (q, (rnd >> 9) % 50 != 0, len); q += len * per; } block (q, false);
		check ("Zufallstest", std::string (sorted ? "sortiert " : "? ") + (range ? "gepaart " : "? ") + std::to_string (held ()), "sortiert gepaart 0"); c5->terminate (); c5->release (); }
	c2->terminate (); c2->release (); c->terminate (); c->release ();
	return bad;
}
