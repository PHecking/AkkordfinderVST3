// Vol automatischer Drag-Sendetest: Plugin in Xephyr starten, Akkorde laden
// (Klick in main_-Mitte + type_helper), dann per XTEST vom rosa Zugfeld
// (dragRect) zum Xdnd-Sink-Fenster ("AKF Xdnd Sink", siehe xdnd_sink.cpp)
// ziehen und dort loslassen. Der Sink protokolliert Ein-/Ausgabe; sein
// Exit-Code 0 zeigt den Erfolg. Nie auf dem Live-Display laufen lassen!
//   Bauen:  siehe tests/build_tests.sh-Zeile unten
//   Start:  DISPLAY=:99 build/drag_linux <Modul.so> <midi-datei>
//   (vorher build/xdnd_sink starten)
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <cmath>
using namespace Steinberg; using namespace Steinberg::Vst;

struct Ctx : public U::ImplementsNonDestroyable<U::Directly<Linux::IRunLoop>>
{
	tresult PLUGIN_API registerEventHandler (Linux::IEventHandler*, Linux::FileDescriptor) override { return kResultTrue; }
	tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler*) override { return kResultTrue; }
	tresult PLUGIN_API registerTimer (Linux::ITimerHandler*, Linux::TimerInterval) override { return kResultTrue; }
	tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler*) override { return kResultTrue; }
};

static void napms (int ms) { timespec t {ms / 1000, (long) (ms % 1000) * 1000000}; nanosleep (&t, nullptr); }
static int stale (Display*, XErrorEvent*) { return 0; }

static void sendButton (Display* d, Window w, int type, int x, int y)
{
	XEvent e;
	memset (&e, 0, sizeof e);
	e.xbutton.type = type;
	e.xbutton.display = d;
	e.xbutton.window = w;
	e.xbutton.root = DefaultRootWindow (d);
	e.xbutton.x = x; e.xbutton.y = y;
	e.xbutton.same_screen = True;
	e.xbutton.button = Button1;
	e.xbutton.state = type == ButtonPress ? 0 : Button1;
	XSendEvent (d, w, False, ButtonPressMask | ButtonReleaseMask, &e);
	XFlush (d);
}

static Window findNamed (Display* d, Window w, const char* name, int depth = 0)
{
	Window r, p, *k = nullptr; unsigned n = 0;
	Window found = 0;
	if (!XQueryTree (d, w, &r, &p, &k, &n)) return 0;
	for (unsigned i = 0; i < n && !found; i++)
	{
		char* nm = nullptr;
		XFetchName (d, k[i], &nm);
		XWindowAttributes wa;
		const bool vis = XGetWindowAttributes (d, k[i], &wa) && wa.map_state == IsViewable;
		if (nm && vis && strcasestr (nm, name)) found = k[i];
		if (nm) XFree (nm);
		if (!found && depth < 4) found = findNamed (d, k[i], name, depth + 1);
	}
	if (k) XFree (k);
	return found;
}

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so";
	const char* midi = argc > 2 ? argv[2] : "/tmp/test.mid";
	Display* disp = XOpenDisplay (nullptr);
	if (!disp) { printf ("KEIN Display\n"); return 2; }
	XSetErrorHandler (stale);
	const int W = 900, H = 600;
	Window parent = XCreateSimpleWindow (disp, DefaultRootWindow (disp), 10, 10, W, H, 0, 0x101020, 0x101020);
	XSelectInput (disp, parent, ExposureMask | StructureNotifyMask);
	XMapWindow (disp, parent);
	XSync (disp, False);

	void* h = dlopen (path, RTLD_NOW);
	if (!h) { printf ("dlopen FEHLER: %s\n", dlerror ()); return 1; }
	auto init = (bool (*) (void*)) dlsym (h, "ModuleEntry");
	auto getf = (IPluginFactory * (*) ()) dlsym (h, "GetPluginFactory");
	if (init && !init (nullptr)) { printf ("ModuleEntry false\n"); return 1; }
	Ctx ctx;
	IPluginFactory* fac = getf ();
	FUnknownPtr<IPluginFactory3> f3 (fac);
	f3->setHostContext (&ctx);
	PClassInfo ci;
	fac->getClassInfo (0, &ci);
	IComponent* c = nullptr;
	fac->createInstance (ci.cid, IComponent::iid, (void**) &c);
	c->initialize (&ctx);
	FUnknownPtr<IEditController> ec (c);
	IPlugView* view = ec->createView (ViewType::kEditor);
	printf ("attached=%d\n", (int) view->attached ((void*) (uintptr_t) parent, kPlatformTypeX11EmbedWindowID));

	napms (1000);
	Window root, p, *kids = nullptr;
	unsigned nk = 0;
	Window child = 0;
	if (XQueryTree (disp, parent, &root, &p, &kids, &nk)) {
		for (unsigned i = 0; i < nk; i++) {
			XWindowAttributes wa;
			if (XGetWindowAttributes (disp, kids[i], &wa) && wa.map_state == IsViewable && wa.width >= 320) { child = kids[i]; break; }
		}
		if (kids) XFree (kids);
	}
	if (!child) { printf ("KEIN Kindfenster gefunden\n"); return 1; }
	printf ("Kindfenster=%lx\n", child);

	// 1) Akkorde laden: Klick in main_-Mitte (900x600 -> 450,241) + type_helper
	sendButton (disp, child, ButtonPress, 450, 241);
	napms (150);
	sendButton (disp, child, ButtonRelease, 450, 241);
	printf ("Lade %s ueber Dateidialog...\n", midi);
	std::string cmd = "build/type_helper '" + std::string (midi) + "' 6000 >/dev/null 2>&1 &";
	if (system (cmd.c_str ()) != 0) printf ("(type_helper-Start schlug fehl)\n");
	napms (3500); // Dialog abwarten, Datei laden lassen

	// 2) Sink-Fenster suchen (vom Nutzer/Script vorher gestartet)
	Window sink = findNamed (disp, DefaultRootWindow (disp), "AKF Xdnd Sink");
	if (!sink) { printf ("KEIN Sink-Fenster 'AKF Xdnd Sink' gefunden\n"); return 1; }
	XWindowAttributes swa;
	if (!XGetWindowAttributes (disp, sink, &swa)) { printf ("Sink attribute fehlgeschlagen\n"); return 1; }
	int sx = 0, sy = 0; Window dummy = 0;
	XTranslateCoordinates (disp, sink, DefaultRootWindow (disp), swa.width / 2, swa.height / 2, &sx, &sy, &dummy);
	if (argc > 3 && !strcmp (argv[3], "cancel")) { sx = 1050; sy = 400; printf ("Abbruch-Variante: Ziel = Root-Hintergrund (%d,%d)\n", sx, sy); }
	printf ("Sink %lx: Ziel-root=(%d,%d)\n", sink, sx, sy);

	// 3) Echten XTEST-Zug vom rosa Zugfeld (dragRect-Mitte) zum Sink: Groesse des
	//    Kindfensters abfragen (Standard 840x470, nicht Parent-900x600!) und
	//    dragRect daraus berechnen: drag_ = {w-256, h-158, 240, 106}, dragRect oben = {.., h-158, 240, 68}.
	int ax = 0, ay = 0; Window dummy2 = 0;
	XTranslateCoordinates (disp, child, DefaultRootWindow (disp), 0, 0, &ax, &ay, &dummy2);
	XWindowAttributes cwa;
	if (!XGetWindowAttributes (disp, child, &cwa)) { printf ("Kindfenster-Attribute fehlgeschlagen\n"); return 1; }
	const int px = ax + cwa.width - 136, py = ay + cwa.height - 124; // dragRect-Mitte
	printf ("Kindfenster %dx%d an Root (%d,%d)\n", cwa.width, cwa.height, ax, ay);
	printf ("Zug: (%d,%d) -> (%d,%d)\n", px, py, sx, sy);
	XTestFakeMotionEvent (disp, -1, px, py, CurrentTime); XFlush (disp);
	napms (200);
	XTestFakeButtonEvent (disp, Button1, True, CurrentTime); XFlush (disp);
	napms (250);
	const double dist = std::hypot (sx - px, sy - py);
	const int steps = (int) (dist / 16) + 1;
	for (int i = 1; i <= steps; i++)
	{
		const int mx = px + (int) ((sx - px) * i / (double) steps), my = py + (int) ((sy - py) * i / (double) steps);
		XTestFakeMotionEvent (disp, -1, mx, my, CurrentTime); XFlush (disp);
		napms (25);
	}
	napms (400); // XdndStatus-Antwort eintreffen lassen (dragCan_ setzen)
	{
		Window rr, ch, *kk = nullptr; unsigned n = 0;
		int rx, ry, cx, cy; unsigned int km;
		XQueryPointer (disp, DefaultRootWindow (disp), &rr, &ch, &rx, &ry, &cx, &cy, &km);
		printf ("Zeiger unmittelbar vor dem Loslassen: (%d,%d)\n", rx, ry);
	}
	XTestFakeButtonEvent (disp, Button1, False, CurrentTime); XFlush (disp);
	printf ("Zug beendet (Loslass). 4s auf Sink-Rueckmeldung warten...\n");
	napms (4000);
	printf ("FERTIG (Erfolg=Exit-Code des Sink-Prozesses)\n");
	return 0;
}
