// CLAP-Gegenstueck zu view_linux.cpp: oeffnet die CLAP-Editor-Ansicht in einem
// ECHTEN X-Server (sicher: verschachtelter Xephyr, NIEMALS live auf :10!).
// Erzeugt ein Elternfenster, dlop't die .clap, erzeugt das Instrument-Plugin,
// laesst gui->create("x11") + gui->attach(parent) laufen, holt einen Screenshot
// und meldet, ob gezeichnet wurde. Danach zweiter create/attach/destroy-Zyklus
// (Teardown-Regression) und sauberer Abbau.
//
// Bauen:  g++ -std=c++17 -O1 -g -DRELEASE=1 -DNDEBUG -I. -Iclap/include \
//           tests/clap_view_linux.cpp -ldl -lX11 -pthread -o build/clap_view_linux
// Start:  Xephyr -screen 1100x760 -ac :99 &        (mit DISPLAY der Desktopsession, hier :10)
//         DISPLAY=:99 build/clap_view_linux build/clap-linux/Akkordfinder.clap [out.ppm]
#include <clap/clap.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>

static const clap_host_state_t hs = {[] (const clap_host_t*) {}};
static const clap_host_gui_t hg = {[] (const clap_host_t*) {}, [] (const clap_host_t*, uint32_t, uint32_t) { return false; },
	[] (const clap_host_t*) { return false; }, [] (const clap_host_t*) { return false; }, [] (const clap_host_t*, bool) {}};
static const clap_host_t host = {CLAP_VERSION_INIT, nullptr, "Testhost", "", "", "1",
	[] (const clap_host_t*, const char* n) -> const void* {
		return !strcmp (n, CLAP_EXT_STATE) ? (const void*)&hs : !strcmp (n, CLAP_EXT_GUI) ? (const void*)&hg : nullptr; },
	[] (const clap_host_t*) {}, [] (const clap_host_t*) {}, [] (const clap_host_t*) {}};

static void usleep_ms (int ms) { timespec t {ms / 1000, (long) (ms % 1000) * 1000000}; nanosleep (&t, nullptr); }

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "build/clap-linux/Akkordfinder.clap";
	const char* outPpm = argc > 2 ? argv[2] : "build/clap_view_screenshot.ppm";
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
	auto entry = (const clap_plugin_entry_t*) dlsym (h, "clap_entry");
	if (!entry) { printf ("clap_entry fehlt\n"); return 1; }
	printf ("entry.init=%d\n", (int) entry->init (path));
	auto getf = (const clap_plugin_factory_t* (*) (const char*)) entry->get_factory;
	const clap_plugin_factory_t* f = getf (CLAP_PLUGIN_FACTORY_ID);
	if (!f) { printf ("Factory fehlt\n"); return 1; }
	const clap_plugin_t* p = f->create_plugin (f, &host, "local.akkordfinder");
	if (!p) { printf ("create_plugin fehlt\n"); return 1; }
	printf ("init=%d\n", (int) p->init (p));
	auto* g = (const clap_plugin_gui_t*) p->get_extension (p, CLAP_EXT_GUI);
	if (!g) { printf ("KEINE CLAP_EXT_GUI\n"); return 1; }
	printf ("x11-faehig=%d\n", (int) g->is_api_supported (p, CLAP_WINDOW_API_X11, false));
	if (!g->is_api_supported (p, CLAP_WINDOW_API_X11, false)) return 1;
	printf ("create=%d\n", (int) g->create (p, CLAP_WINDOW_API_X11, false));
	clap_window_t win {};
	win.api = CLAP_WINDOW_API_X11;
	win.ptr = (void*) (uintptr_t) parent;
	if (!g->set_parent (p, &win)) { printf ("SET_PARENT FEHLGESCHLAGEN\n"); return 1; }
	printf ("set_parent ok, show=%d\n", (int) g->show (p));
	uint32_t w = 0, hh = 0;
	const bool sized = g->get_size (p, &w, &hh);
	printf ("get_size=%d (%ux%u)\n", (int) sized, w, hh);

	usleep_ms (1200); // ein paar Frames zeichnen lassen
	XSync (disp, False);

	int rc = 1;
	XImage* im = XGetImage (disp, parent, 0, 0, W, H, AllPlanes, ZPixmap);
	if (!im) { printf ("XGetImage fehlgeschlagen\n"); return 1; }
	std::set<unsigned> colors;
	long nonBlack = 0;
	FILE* fppm = fopen (outPpm, "wb");
	if (fppm) fprintf (fppm, "P6\n%d %d\n255\n", W, H);
	for (int y = 0; y < H; y++)
		for (int x = 0; x < W; x++) {
			unsigned px = XGetPixel (im, x, y);
			if (px) nonBlack++;
			if (colors.size () < 5000) colors.insert (px);
			if (fppm) { unsigned char b[3] = {(unsigned char) ((px >> 16) & 0xff), (unsigned char) ((px >> 8) & 0xff), (unsigned char) (px & 0xff)}; fwrite (b, 1, 3, fppm); }
		}
	if (fppm) fclose (fppm);
	printf ("Farben=%zu NichtSchwarz=%ld/%d Screenshot=%s\n", colors.size (), nonBlack, W * H, outPpm);
	if (!colors.empty ()) rc = 0;

	// Teardown-Regression: zerstoesren und die Ansicht erneut erzeugen/anhaengen
	printf ("destroy\n"); g->destroy (p);
	printf ("--- 2. Zyklus (create/attach/destroy erneut) ---\n");
	if (g->create (p, CLAP_WINDOW_API_X11, false)) {
		printf ("set_parent2=%d\n", (int) g->set_parent (p, &win));
		g->show (p);
		usleep_ms (400);
		g->destroy (p); printf ("destroy2 ok\n");
	}
	p->deactivate (p);
	p->destroy (p);
	entry->deinit ();
	printf ("dlclose ok\n");
	XCloseDisplay (disp);
	printf (rc == 0 ? "FERTIG: CLAP-GUI ZEICHNET (rc=0)\n" : "FERTIG: NUR SCHWARZ (rc=1)\n");
	return rc;
}
