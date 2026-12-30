// Faehrt die Plugin-GUI in Xephyr und simuliert einen Klick in die Mitte der
// Drop-/Panel-Flaeche (main_) -> muss Action::OpenFile ausloesen, d.h. der
// zenity-Dateidialog muss als Fenster auf dem Test-X-Server erscheinen.
//
// Bauen:  siehe unten; Start:
//   Xephyr -screen 1100x760 -ac :99 &
//   DISPLAY=:99 build/click_linux build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so
// Danach pruefen:  DISPLAY=:99 xwininfo -tree -root | grep -i zenity
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
using namespace Steinberg; using namespace Steinberg::Vst;

struct Ctx : public U::ImplementsNonDestroyable<U::Directly<Linux::IRunLoop>>
{
	tresult PLUGIN_API registerEventHandler (Linux::IEventHandler*, Linux::FileDescriptor) override { return kResultTrue; }
	tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler*) override { return kResultTrue; }
	tresult PLUGIN_API registerTimer (Linux::ITimerHandler*, Linux::TimerInterval) override { return kResultTrue; }
	tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler*) override { return kResultTrue; }
};

static void usleep_ms (int ms) { timespec t {ms / 1000, (long) (ms % 1000) * 1000000}; nanosleep (&t, nullptr); }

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

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so";
	Display* disp = XOpenDisplay (nullptr);
	if (!disp) { printf ("KEIN Display\n"); return 2; }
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

	usleep_ms (1000);
	// Kindfenster (Plugin-GUI) unter dem Parent suchen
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
	printf ("Kindfenster=%lx klicke (450,241) = Mitte main_\n", child);

	sendButton (disp, child, ButtonPress, 450, 241);
	usleep_ms (150);
	sendButton (disp, child, ButtonRelease, 450, 241);

	printf ("klick gesendet; 6s warten, ob ein Dateidialog-Fenster erscheint...\n");
	usleep_ms (6000);

	// Fensterliste auf dem Test-Server ziehen
	Window r2, p2, *kk = nullptr; unsigned n2 = 0;
	if (XQueryTree (disp, DefaultRootWindow (disp), &r2, &p2, &kk, &n2)) {
		for (unsigned i = 0; i < n2; i++) {
			char* name = nullptr; XFetchName (disp, kk[i], &name);
			printf ("Root-Kind %lx: %s\n", kk[i], name ? name : "(ohne Namen)");
			if (name) XFree (name);
			Window r3, p3, *k3 = nullptr; unsigned n3 = 0;
			if (XQueryTree (disp, kk[i], &r3, &p3, &k3, &n3)) {
				for (unsigned j = 0; j < n3; j++) {
					char* nm3 = nullptr; XFetchName (disp, k3[j], &nm3);
					printf ("  Kind %lx: %s\n", k3[j], nm3 ? nm3 : "(ohne Namen)");
					if (nm3) XFree (nm3);
				}
				if (k3) XFree (k3);
			}
		}
		if (kk) XFree (kk);
	}
	printf ("FERTIG\n");
	return 0; // Prozess endet, zenity-Dialog (falls offen) wird SIGHUP-Partner verlieren; egal fuer den Test
}
