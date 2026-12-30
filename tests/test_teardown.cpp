// Reaper-Teardown-Muster beim Projekt-Schliessen, isoliert je Szenario (Argument 1).
// Abweichende Reihenfolgen, wie DAWs beim Schliessen von Projekt/Fenster vorzugehen pflegen:
//  1  sauber: removed -> release -> setActive(false) -> terminate -> release
//  2  DAW zerstoert erst das Elternfenster, entlaesst die Ansicht danach
//  3  Host ruft removed() ueberhaupt nicht, gibt die Ansicht einfach frei
//  4  removed()+release() geschehen auf einem fremden Thread
//  5  Elternfenster zerstoert, Nachrichten gepumpt, dann entlassen
//  6  wie 2, aber mit aktiver Wiedergabe (process laeuft bis kurz vor teardown)
//  7  Reaper-artig: Audio-Thread laeuft weiter, Hauptthread entlaesst Ansicht + Komponente
//  8  attached auf Worker-Thread, der ohne Pumpen endet; removed()+release() danach auf dem Hauptthread
//  9  Fenster/View schliessen und wieder oeffnen (GDI+-Shutdown/Startup-Zyklus): mit GdiplusShutdown
//     in ~Gdi crashte der erste WM_PAINT nach dem Re-Attach (dangling StringFormat-Static der
//     GDI+-Header, Root Cause Session 5) – nach FIX #3 (GDI+ nie shudden) darf nichts mehr passieren
// Hinweis FIX #2: DLL ist bewusst gepinnt (Klasse nie deregistriert + GetModuleHandleExW-Pin).
// "DLL entladen=0" ist damit in ALLEN Szenarien der erwartete Stand - FreeLibrary-Schlagen ist kein Bug.
// Erwartet wird vielmehr: nie ein Crash, nie ein Haenger, egal welche Reihenfolge/Threadlage die DAW waehlt.
#define NOMINMAX
#include "public.sdk/source/common/memorystream.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <atomic>
using namespace Steinberg; using namespace Steinberg::Vst;

struct Frame : IPlugFrame {
	HWND top; tresult PLUGIN_API resizeView (IPlugView* v, ViewRect* r) override { SetWindowPos (top, nullptr, 0, 0, r->getWidth (), r->getHeight (), SWP_NOMOVE | SWP_NOZORDER); return v->onSize (r); }
	tresult PLUGIN_API queryInterface (const TUID, void** o) override { *o = nullptr; return kNoInterface; } uint32 PLUGIN_API addRef () override { return 1; } uint32 PLUGIN_API release () override { return 1; }
};
void pump (int ms = 50) { DWORD t = GetTickCount (); MSG m; while ((int)(GetTickCount () - t) < ms) { while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage (&m); DispatchMessageW (&m); } Sleep (2); } }

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	int sc = argc > 1 ? atoi (argv[1]) : 1;
	printf ("Szenario %d\n", sc);
	OleInitialize (nullptr);
	HMODULE dll = LoadLibraryA (argc > 2 ? argv[2] : "Akkordfinder.vst3"); if (!dll) { printf ("LoadLibrary %lu\n", GetLastError ()); return 1; }
	((bool (*) ())GetProcAddress (dll, "InitDll")) ();
	auto* fac = ((IPluginFactory * (PLUGIN_API*)())GetProcAddress (dll, "GetPluginFactory")) ();
	PClassInfo ci; fac->getClassInfo (0, &ci);
	IComponent* c = nullptr; fac->createInstance (ci.cid, IComponent::iid, (void**)&c); c->initialize (nullptr);
	FUnknownPtr<IEditController> ec (c);
	IAudioProcessor* ap = nullptr; c->queryInterface (IAudioProcessor::iid, (void**)&ap);

	WNDCLASSW wc {}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW (nullptr); wc.lpszClassName = L"HostTop"; RegisterClassW (&wc);
	HWND top = CreateWindowExW (0, L"HostTop", L"DAW-Fenster", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, 0, 900, 500, nullptr, nullptr, wc.hInstance, nullptr);
	Frame fr; fr.top = top;
	IPlugView* v = ec->createView ("editor"); v->setFrame (&fr);
	printf ("attached=%d\n", v->attached (top, "HWND") == kResultTrue);
	pump (100);

	if (ap) { ProcessSetup ps; ps.processMode = kRealtime; ps.symbolicSampleSize = kSample32; ps.maxSamplesPerBlock = 512; ps.sampleRate = 48000; ap->setupProcessing (ps); c->setActive (true); }
	// ein paar Blöcke prozessen (Transport aus)
	if (ap) for (int i = 0; i < 10; ++i) {
		static float l[512], r[512];
		AudioBusBuffers bus; bus.numChannels = 2; bus.channelBuffers32[0] = l; bus.channelBuffers32[1] = r;
		ProcessContext ctx; memset (&ctx, 0, sizeof ctx); ctx.sampleRate = 48000;
		ProcessData pd; memset (&pd, 0, sizeof pd); pd.processMode = kRealtime; pd.symbolicSampleSize = kSample32; pd.numSamples = 512; pd.processContext = &ctx; pd.numInputs = 0; pd.numOutputs = 1; pd.outputs = &bus;
		ap->process (pd);
	}
	pump (50);

	switch (sc) {
		case 1:
			printf ("removed=%d\n", v->removed ()); v->release (); v = nullptr;
			break;
		case 2:
			printf ("Eltern zerstoen\n"); DestroyWindow (top); top = nullptr;
			printf ("removed=%d\n", v->removed ()); v->release (); v = nullptr;
			break;
		case 3:
			printf ("ohne removed freigegeben=%u\n", v->release ()); v = nullptr;
			break;
		case 4: {
			std::thread th ([&] { printf ("removed(fremder Thread)=%d\n", v->removed ()); v->release (); v = nullptr; });
			th.join ();
			break;
		}
		case 5:
			DestroyWindow (top); top = nullptr;
			pump (100);
			printf ("removed=%d\n", v->removed ()); v->release (); v = nullptr;
			break;
		case 7: { // Reaper-artig: Audio-Thread laeuft noch, Hauptthread entlasst Ansicht und Komponente
			std::atomic<bool> run {true};
			std::thread audio ([&] { while (run) {
				static float l3[512], r3[512];
				AudioBusBuffers bus; bus.numChannels = 2; bus.channelBuffers32[0] = l3; bus.channelBuffers32[1] = r3;
				ProcessContext ctx; memset (&ctx, 0, sizeof ctx); ctx.state = ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTempoValid;
				ctx.sampleRate = 48000; ctx.tempo = 120; ctx.projectTimeMusic = 1;
				ProcessData pd; memset (&pd, 0, sizeof pd); pd.processMode = kRealtime; pd.symbolicSampleSize = kSample32; pd.numSamples = 512; pd.processContext = &ctx; pd.numOutputs = 1; pd.outputs = &bus;
				if (ap) ap->process (pd);
				Sleep (1);
			} });
			printf ("removed(waehrend Audio)=%d\n", v->removed ()); v->release (); v = nullptr;
			Sleep (30); run = false; audio.join ();
			break;
		}
		case 8: { // Scan-Arbeiter-Muster: attach auf Worker-Thread, der danach ohne Pumpen endet; Entlassen auf dem Hauptthread
			v->removed (); v->release (); // erste (Hauptthread-)Ansicht sauber zurueckgeben
			v = ec->createView ("editor"); v->setFrame (&fr);
			{ std::thread th ([&] { printf ("attached(Worker ohne Pumpen)=%d\n", v->attached (top, "HWND") == kResultTrue); });
			  pump (200); // Hauptthread pumpt weiter: WM_PARENTNOTIFY vom neuen Kindfenster geht an IHN (waere er beschaeftigt, haelte Windows das fuer normal so zurueck)
			  th.join (); }
			Sleep (50); // Worker ist tot, hat nie eine einzige Nachricht gepumpt; das Fenster haengt jetzt an seinem toten Thread
			printf ("removed(Hauptthread)=%d\n", v->removed ()); v->release (); v = nullptr;
			break;
		}
		case 9: { // GDI+-Lifetime-Muster: View schliessen, neu oeffnen, Pumpen/Zeichnen – 2 Runden
			for (int round = 0; round < 2; ++round) {
				printf ("removed=%d\n", v->removed ()); v->release (); v = nullptr;
				pump (50);
				v = ec->createView ("editor"); v->setFrame (&fr);
				printf ("reattached=%d\n", v->attached (top, "HWND") == kResultTrue);
				RedrawWindow (top, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN); // erzwingt WM_PAINT im Plugin-Fenster
				pump (200);
			}
			break;
		}
		case 6:
			if (ap) for (int i = 0; i < 5; ++i) {
				static float l2[512], r2[512];
				AudioBusBuffers bus; bus.numChannels = 2; bus.channelBuffers32[0] = l2; bus.channelBuffers32[1] = r2;
				ProcessContext ctx; memset (&ctx, 0, sizeof ctx); ctx.state = ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTempoValid;
				ctx.sampleRate = 48000; ctx.tempo = 120; ctx.projectTimeMusic = 1;
				ProcessData pd; memset (&pd, 0, sizeof pd); pd.processMode = kRealtime; pd.symbolicSampleSize = kSample32; pd.numSamples = 512; pd.processContext = &ctx; pd.numInputs = 0; pd.numOutputs = 1; pd.outputs = &bus;
				ap->process (pd);
			}
			DestroyWindow (top); top = nullptr;
			printf ("removed=%d\n", v->removed ()); v->release (); v = nullptr;
			break;
	}
	pump (50);
	if (ap) { ap->release (); } c->setActive (false);
	c->terminate (); c->release ();
	ec = nullptr;
	pump (50);
	fac->release ();
	((bool (*) ())GetProcAddress (dll, "ExitDll")) ();
	FreeLibrary (dll); // FIX #2: der Pin senkt den Ladezaehler nur um eins; echtes Entladen ware erst bei 0
	printf ("DLL entladen=%d (0=gepinnt und gewollt, 1=ware ein Bug)\n", GetModuleHandleA ("Akkordfinder.vst3") ? 0 : 1);
	printf ("Szenario %d: durchgelaufen\n", sc);
	return 0;
}
