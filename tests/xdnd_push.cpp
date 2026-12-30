// Regressions-test der Xdnd-EMPFANGSSEITE: startet das Plugin (wie click_linux),
// baut ein eigenes Fenster mit XdndSelection-Eigentueterschaft und spielt dem
// Plugin einen kompletten Dateizug vor (XdndEnter/Position/Drop, URI-Auslieferung
// auf SelectionRequest). Der Plugin-Debug-Ausdruck "Empfang: geladen" zeigt den Erfolg.
//   Bauen:  g++ ... tests/xdnd_push.cpp <SDK-IIDs> -ldl -lX11 -o build/xdnd_push
//   Start:  DISPLAY=:99 AKF_DEBUG=1 build/xdnd_push <Modul.so> [/tmp/test.mid]
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/base/funknown.h"
#include "pluginterfaces/base/funknownimpl.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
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

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "build/linux/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder.so";
	std::string midi = argc > 2 ? argv[2] : "/tmp/test.mid";
	Display* disp = XOpenDisplay (nullptr);
	if (!disp) { printf ("KEIN Display\n"); return 2; }
	XSetErrorHandler (stale);
	Window parent = XCreateSimpleWindow (disp, DefaultRootWindow (disp), 10, 10, 900, 600, 0, 0x101020, 0x101020);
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
	napms (1200);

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
	if (!child) { printf ("KEIN Kindfenster\n"); return 1; }

	const Atom enter = XInternAtom (disp, "XdndEnter", False), position = XInternAtom (disp, "XdndPosition", False),
		status = XInternAtom (disp, "XdndStatus", False), drop = XInternAtom (disp, "XdndDrop", False),
		finished = XInternAtom (disp, "XdndFinished", False), selection = XInternAtom (disp, "XdndSelection", False),
		uri = XInternAtom (disp, "text/uri-list", False), copy = XInternAtom (disp, "XdndActionCopy", False);
	Window mine = XCreateSimpleWindow (disp, DefaultRootWindow (disp), 40, 620, 40, 40, 0, 0, 0);
	XMapWindow (disp, mine);
	XSetSelectionOwner (disp, selection, mine, CurrentTime);
	XFlush (disp);

	int ax = 0, ay = 0; Window sub = 0;
	XTranslateCoordinates (disp, child, DefaultRootWindow (disp), 0, 0, &ax, &ay, &sub);
	const long packed = ((long) (ax + 200) << 16) | ((ay + 200) & 0xffff);

	auto msg = [disp] (Window dest, Atom type) { XEvent e; memset (&e, 0, sizeof e); e.type = ClientMessage; e.xclient.window = dest; e.xclient.message_type = type; e.xclient.format = 32; return e; };
	XEvent e = msg (child, enter);
	e.xclient.data.l[0] = (long) mine;
	e.xclient.data.l[1] = (long) 5L << 24;
	e.xclient.data.l[2] = (long) uri;
	XSendEvent (disp, child, False, NoEventMask, &e); XFlush (disp);
	e = msg (child, position);
	e.xclient.data.l[0] = (long) mine;
	e.xclient.data.l[2] = packed;
	e.xclient.data.l[3] = (long) (unsigned) CurrentTime;
	e.xclient.data.l[4] = (long) copy;
	XSendEvent (disp, child, False, NoEventMask, &e); XFlush (disp);
	printf ("push: Enter+Position gesendet\n");

	std::string uris = "file://" + midi + "\r\n";
	bool ok = false;
	const time_t t0 = time (nullptr);
	while (time (nullptr) - t0 < 15 && !ok)
	{
		fd_set fds; FD_ZERO (&fds); FD_SET (ConnectionNumber (disp), &fds);
		timeval tv {1, 0};
		if (select (ConnectionNumber (disp) + 1, &fds, nullptr, nullptr, &tv) < 0) break;
		while (XPending (disp))
		{
			XEvent x; XNextEvent (disp, &x);
			if (x.type == ClientMessage && x.xclient.message_type == status)
			{
				printf ("push: XdndStatus annehmen=%d aktion=%lx\n", (int) (x.xclient.data.l[1] & 1), (long) x.xclient.data.l[4]);
				if (x.xclient.data.l[1] & 1)
				{
					XEvent d = msg (child, drop);
					d.xclient.data.l[0] = (long) mine;
					d.xclient.data.l[2] = (long) (unsigned) CurrentTime;
					XSendEvent (disp, child, False, NoEventMask, &d); XFlush (disp);
					printf ("push: XdndDrop gesendet\n");
				}
			}
			else if (x.type == ClientMessage && x.xclient.message_type == finished)
			{
				printf ("push: XdndFinished uebernommen=%ld\n", (long) x.xclient.data.l[2]);
				ok = x.xclient.data.l[2] != 0;
			}
			else if (x.type == SelectionRequest)
			{
				printf ("push: SelectionRequest (requestor=%lx prop=%lx)\n", x.xselectionrequest.requestor, x.xselectionrequest.property);
				XChangeProperty (disp, x.xselectionrequest.requestor, x.xselectionrequest.property,
					uri, 8, PropModeReplace, (const unsigned char*) uris.c_str (), (int) uris.size ());
				XEvent n {};
				n.type = SelectionNotify;
				n.xselection.display = disp;
				n.xselection.requestor = x.xselectionrequest.requestor;
				n.xselection.selection = x.xselectionrequest.selection;
				n.xselection.target = x.xselectionrequest.target;
				n.xselection.property = x.xselectionrequest.property;
				n.xselection.time = x.xselectionrequest.time;
				XSendEvent (disp, x.xselectionrequest.requestor, False, NoEventMask, &n);
				XFlush (disp);
			}
		}
	}
	printf (ok ? "push: ERGEBNIS EMPFANG OK\n" : "push: ERGEBNIS FEHLGESCHLAGEN\n");
	return ok ? 0 : 1;
}
