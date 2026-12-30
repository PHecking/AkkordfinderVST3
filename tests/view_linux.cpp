// Oeffnet die Plugin-GUI in einem ECHTEN X-Server (sicher: verschachtelter Xephyr/Screenshot-test,
// NIEMALS in der live xrdp-Sitzung laufen lassen!). Erzeugt ein Elternfenster, dlop't das Plugin,
// haengt die View per attached() ein, wartet, holt einen Screenshot des Elternfensters und meldet,
// ob etwas Nicht-Schwarzes gezeichnet wurde. Der Screenshot landet als PPM.
//
// Bauen:  g++ -std=c++17 -O1 -g -fsanitize=address,undefined -I. -Ivst3sdk tests/view_linux.cpp -ldl -lX11 -o build/view_linux
// Start:  Xephyr -screen 1100x760 :99 &   (DISPLAY der Desktopsession setzen, hier :10)
//         DISPLAY=:99 build/view_linux build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so [out.ppm]
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <set>
using namespace Steinberg; using namespace Steinberg::Vst;

struct Ctx : public U::ImplementsNonDestroyable<U::Directly<Linux::IRunLoop>>
{
	tresult PLUGIN_API registerEventHandler (Linux::IEventHandler*, Linux::FileDescriptor) override { return kResultTrue; }
	tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler*) override { return kResultTrue; }
	tresult PLUGIN_API registerTimer (Linux::ITimerHandler*, Linux::TimerInterval) override { return kResultTrue; }
	tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler*) override { return kResultTrue; }
};

static void usleep_ms (int ms) { timespec t {ms / 1000, (long) (ms % 1000) * 1000000}; nanosleep (&t, nullptr); }

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so";
	const char* outPpm = argc > 2 ? argv[2] : "build/view_screenshot.ppm";
	Display* disp = XOpenDisplay (nullptr);
	if (!disp) { printf ("KEIN Display (DISPLAY setzen, z.B. Xephyr :99)\n"); return 2; }
	const int W = 900, H = 600;
	Window parent = XCreateSimpleWindow (disp, DefaultRootWindow (disp), 10, 10, W, H, 0, 0x101020, 0x101020);
	XSelectInput (disp, parent, ExposureMask | StructureNotifyMask);
	XMapWindow (disp, parent);
	XSync (disp, False);
	printf ("Elternfenster %lx auf %s\n", parent, XDisplayString (disp));

	void* h = dlopen (path, RTLD_NOW);
	if (!h) { printf ("dlopen FEHLER: %s\n", dlerror ()); return 1; }
	auto init = (bool (*) (void*)) dlsym (h, "ModuleEntry");
	auto done = (bool (*) ()) dlsym (h, "ModuleExit");
	auto getf = (IPluginFactory * (*) ()) dlsym (h, "GetPluginFactory");
	if (!getf) { printf ("GetPluginFactory fehlt\n"); return 1; }
	if (init && !init (nullptr)) { printf ("ModuleEntry false\n"); return 1; }
	Ctx ctx;
	IPluginFactory* fac = getf ();
	FUnknownPtr<IPluginFactory3> f3 (fac);
	f3->setHostContext (&ctx);
	PClassInfo ci;
	if (fac->getClassInfo (0, &ci) != kResultOk) { printf ("keine Klasse\n"); return 1; }
	IComponent* c = nullptr;
	if (fac->createInstance (ci.cid, IComponent::iid, (void**) &c) != kResultOk || !c) { printf ("createInstance fehlt\n"); return 1; }
	printf ("initialize=%d\n", (int) c->initialize (&ctx));
	FUnknownPtr<IEditController> ec (c);
	if (!ec) { printf ("kein IEditController\n"); return 1; }
	IPlugView* view = ec->createView (ViewType::kEditor);
	printf ("createView=%s\n", view ? "ok" : "NULL");
	if (!view) return 1;
	printf ("isPlatformType(X11Embed)=%d\n", (int) view->isPlatformTypeSupported (kPlatformTypeX11EmbedWindowID));
	tresult r = view->attached ((void*) (uintptr_t) parent, kPlatformTypeX11EmbedWindowID);
	printf ("attached=%d\n", (int) r);
	if (r != kResultTrue) { printf ("ATTACHED FEHLGESCHLAGEN\n"); return 1; }

	usleep_ms (1200); // ein paar Frames zeichnen lassen
	XSync (disp, False);

	int rc = 1;
	XImage* im = XGetImage (disp, parent, 0, 0, W, H, AllPlanes, ZPixmap);
	if (!im) { printf ("XGetImage fehlgeschlagen\n"); return 1; }
	std::set<unsigned> colors;
	long nonBlack = 0;
	FILE* f = fopen (outPpm, "wb");
	if (f) fprintf (f, "P6\n%d %d\n255\n", W, H);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			unsigned p = XGetPixel (im, x, y);
			if (p) nonBlack++;
			if (colors.size () < 5000) colors.insert (p);
			if (f) { unsigned char b[3] = {(unsigned char) ((p >> 16) & 0xff), (unsigned char) ((p >> 8) & 0xff), (unsigned char) (p & 0xff)}; fwrite (b, 1, 3, f); }
		}
	if (f) fclose (f);
	printf ("Farben=%zu NichtSchwarz=%ld/%d Screenshot=%s\n", colors.size (), nonBlack, W * H, outPpm);
	if (!colors.empty ()) rc = 0;

	// sauberer Abbau: zweiter attached/removed-Zyklus testet Teardown (fruehere Absturzquelle)
	printf ("removed=%d\n", (int) view->removed ());
	view->release ();
	printf ("--- 2. Zyklus (attached/removed erneut) ---\n");
	IPlugView* v2 = ec->createView (ViewType::kEditor);
	if (v2) {
		printf ("attached2=%d\n", (int) v2->attached ((void*) (uintptr_t) parent, kPlatformTypeX11EmbedWindowID));
		usleep_ms (400);
		printf ("removed2=%d\n", (int) v2->removed ());
		v2->release ();
	}
	c->terminate (); c->release ();
	f3->setHostContext (nullptr);
	if (done) printf ("ModuleExit=%d\n", (int) done ());
	printf ("dlclose ok\n");
	XCloseDisplay (disp);
	printf (rc == 0 ? "FERTIG: GUI ZEICHNET (rc=0)\n" : "FERTIG: NUR SCHWARZ (rc=1)\n");
	return rc;
}
