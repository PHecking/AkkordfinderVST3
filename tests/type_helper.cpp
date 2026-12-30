// Test-Helfer fuer click_linux: wartet auf ein zenity-Fenster auf dem aktuellen
// Display und tippt per XTEST (Strg+L, Pfad, Enter) einen Dateipfad in den
// GTK-Dateiauswahldialog. Benetzung: ./type_helper /tmp/test.mid [timeoutMs]
#include <X11/Xlib.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
static void nap (int ms) { timespec t {ms / 1000, (long) (ms % 1000) * 1000000}; nanosleep (&t, nullptr); }
static int ignoreErr (Display*, XErrorEvent*) { return 0; }
static bool viewable (Display* d, Window w)
{
	XWindowAttributes wa;
	return XGetWindowAttributes (d, w, &wa) && wa.map_state == IsViewable && wa.width > 10 && wa.height > 10;
}
// tiefster viewbarer Fensterkandidat unter w (der eigentliche GTK-Dialog)
static Window deepest (Display* d, Window w, int depth)
{
	Window r, p, *k = nullptr; unsigned n = 0;
	Window best = viewable (d, w) ? w : 0;
	if (XQueryTree (d, w, &r, &p, &k, &n)) {
		for (unsigned i = 0; i < n && depth < 6; i++) {
			Window c = deepest (d, k[i], depth + 1);
			if (c) best = c;
		}
		if (k) XFree (k);
	}
	return best;
}
static Window findNamed (Display* d, Window w, const char* name, int depth)
{
	Window r, p, *k = nullptr; unsigned n = 0;
	if (!XQueryTree (d, w, &r, &p, &k, &n)) return 0;
	Window found = 0;
	for (unsigned i = 0; i < n && !found; i++) {
		char* nm = nullptr; XFetchName (d, k[i], &nm);
		if (nm && strcasestr (nm, name) && viewable (d, k[i])) found = k[i];
		if (nm) XFree (nm);
		if (!found && depth < 4) found = findNamed (d, k[i], name, depth + 1);
	}
	if (k) XFree (k);
	return found;
}
static void key (Display* d, KeySym ks, bool down)
{
	XTestFakeKeyEvent (d, XKeysymToKeycode (d, ks), down ? True : False, 0);
	XFlush (d);
}
static void tap (Display* d, KeySym ks) { key (d, ks, true); key (d, ks, false); nap (30); }
int main (int argc, char** argv)
{
	if (argc < 2) { printf ("Usage: type_helper DATEIPFAD [timeoutMs]\n"); return 2; }
	Display* d = XOpenDisplay (nullptr);
	if (!d) { printf ("kein Display\n"); return 1; }
	XSetErrorHandler (ignoreErr);
	int timeout = argc > 2 ? atoi (argv[2]) : 8000;
	Window zen = 0;
	for (int waited = 0; waited < timeout && !zen; waited += 200) {
		zen = findNamed (d, DefaultRootWindow (d), "zenity", 0) ?: findNamed (d, DefaultRootWindow (d), "MIDI-Datei", 0);
		if (!zen) nap (200);
	}
	if (!zen) { printf ("kein Dialog-Fenster gefunden\n"); return 1; }
	char* nmz = nullptr; XFetchName (d, zen, &nmz);
	const bool tkMode = nmz && strstr (nmz, "MIDI") != nullptr; // Tk-Dialog: direktes Tippen statt Strg+L
	if (nmz) XFree (nmz);
	Window dlg = deepest (d, zen, 0);
	printf ("Dialog-Fenster %lx (%s), tippe Pfad...\n", zen, tkMode ? "Tk" : "GTK");
	XSetInputFocus (d, dlg ? dlg : zen, RevertToParent, CurrentTime); XFlush (d);
	Window fw1 = 0; int rev = 0; XGetInputFocus (d, &fw1, &rev);
	printf ("Fokus jetzt auf %lx (erwartet %lx)\n", fw1, dlg);
	nap (400);
	if (!tkMode) { key (d, XK_Control_L, true); key (d, XK_L, true); key (d, XK_L, false); key (d, XK_Control_L, false); nap (400); }
	for (const char* s = argv[1]; *s; s++) {
		std::string tmp;
		const char* nm = nullptr;
		if (*s == '/') nm = "slash"; else if (*s == '.') nm = "period"; else if (*s == '-') nm = "minus";
		else { tmp = std::string (1, *s); nm = tmp.c_str (); }
		const KeySym ks = XStringToKeysym (nm);
		tap (d, ks);
	}
	tap (d, XK_Return);
	printf ("Enter gesendet\n");
	return 0;
}
