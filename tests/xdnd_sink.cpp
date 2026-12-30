// Xdnd-Test-EMPFAENGER (GEGENSTUECK zur Sendeseite): ein Fenster namens
// "AKF Xdnd Sink" mit XdndAware=5, das jeden Zug annimmt, die text/uri-list
// abholt, sie ausgibt und mit XdndFinished(1) quittiert.
//   Bauen:  g++ -std=c++17 -O1 -g tests/xdnd_sink.cpp -lX11 -o build/xdnd_sink
//   Start:  DISPLAY=:99 build/xdnd_sink [x y w h]
// Rueckgabe: 0 = URI erhalten und quittiert, 3 = Timeout (kein Zug).
#include <X11/Xlib.h>
#include <X11/Xatom.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/time.h>
#include <sys/select.h>

static int stale (Display*, XErrorEvent*) { return 0; }

int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	Display* d = XOpenDisplay (nullptr);
	if (!d) { printf ("KEIN Display\n"); return 2; }
	XSetErrorHandler (stale);
	const int x = argc > 1 ? atoi (argv[1]) : 1000, y = argc > 2 ? atoi (argv[2]) : 150;
	const int w = argc > 3 ? atoi (argv[3]) : 350, h = argc > 4 ? atoi (argv[4]) : 300;
	const Atom aware = XInternAtom (d, "XdndAware", False), enter = XInternAtom (d, "XdndEnter", False),
		position = XInternAtom (d, "XdndPosition", False), status = XInternAtom (d, "XdndStatus", False),
		drop = XInternAtom (d, "XdndDrop", False), finished = XInternAtom (d, "XdndFinished", False),
		leave = XInternAtom (d, "XdndLeave", False), typeList = XInternAtom (d, "XdndTypeList", False),
		selection = XInternAtom (d, "XdndSelection", False), uri = XInternAtom (d, "text/uri-list", False),
		copy = XInternAtom (d, "XdndActionCopy", False), sinkProp = XInternAtom (d, "AKF_SINK_DATA", False);
	Window win = XCreateSimpleWindow (d, DefaultRootWindow (d), x, y, w, h, 1, 0x9090ff, 0x202030);
	XStoreName (d, win, "AKF Xdnd Sink");
	const long ver = 5;
	XChangeProperty (d, win, aware, XA_ATOM, 32, PropModeReplace, (const unsigned char*) &ver, 1);
	XSelectInput (d, win, ExposureMask | StructureNotifyMask);
	XMapWindow (d, win);
	XFlush (d);
	printf ("sink: Fenster %lx bei %d,%d %dx%d, XdndAware=5\n", win, x, y, w, h);

	Window src = 0;
	bool done = false;
	const time_t t0 = time (nullptr);
	while (!done)
	{
		fd_set fds;
		FD_ZERO (&fds);
		FD_SET (ConnectionNumber (d), &fds);
		timeval tv {1, 0};
		if (select (ConnectionNumber (d) + 1, &fds, nullptr, nullptr, &tv) < 0) break;
		while (XPending (d))
		{
			XEvent e;
			XNextEvent (d, &e);
			if (e.type == ClientMessage && e.xclient.message_type == enter)
			{
				src = (Window) (unsigned long) e.xclient.data.l[0];
				printf ("sink: XdndEnter src=%lx version=%ld mehr=%ld typ=%lx %lx %lx\n", src,
					(long) ((unsigned long) e.xclient.data.l[1] >> 24 & 0xff), (long) (e.xclient.data.l[1] & 1),
					(long) e.xclient.data.l[2], (long) e.xclient.data.l[3], (long) e.xclient.data.l[4]);
				if (e.xclient.data.l[1] & 1) // Typliste steht in einem Property des Quellfensters
				{
					Atom act {}; int fmt {}; unsigned long n = 0, left = 0; unsigned char* p = nullptr;
					if (XGetWindowProperty (d, src, typeList, 0, 16, False, XA_ATOM, &act, &fmt, &n, &left, &p) == Success && p)
					{
						printf ("sink:   XdndTypeList:");
						for (unsigned long i = 0; i < n; i++) printf (" %lx", (unsigned long) ((const unsigned long*) p)[i]);
						printf ("\n");
						XFree (p);
					}
				}
			}
			else if (e.type == ClientMessage && e.xclient.message_type == position)
			{
				printf ("sink: XdndPosition x=%d y=%d\n", (int) ((unsigned long) e.xclient.data.l[2] >> 16), (int) (unsigned long) e.xclient.data.l[2] & 0xffff);
				XEvent m {};
				m.type = ClientMessage;
				m.xclient.window = src;
				m.xclient.message_type = status;
				m.xclient.format = 32;
				m.xclient.data.l[0] = (long) win;
				m.xclient.data.l[1] = (long) (1L << 8) | 1 | 2; // Version 5 in 8..15, annehmen, Rechteck folgt
				m.xclient.data.l[2] = ((long) x << 16) | (y & 0xffff);
				m.xclient.data.l[3] = ((long) w << 16) | (h & 0xffff);
				m.xclient.data.l[4] = (long) copy;
				XSendEvent (d, src, False, NoEventMask, &m);
				XFlush (d);
			}
			else if (e.type == ClientMessage && e.xclient.message_type == drop)
			{
				printf ("sink: XdndDrop -> hole text/uri-list\n");
				XConvertSelection (d, selection, uri, sinkProp, win, (Time) e.xclient.data.l[2]);
				XFlush (d);
			}
			else if (e.type == ClientMessage && e.xclient.message_type == leave)
				printf ("sink: XdndLeave (Quellzug abgebrochen)\n");
			else if (e.type == SelectionNotify)
			{
				unsigned char* p = nullptr;
				Atom act {}; int fmt {}; unsigned long n = 0, left = 0;
				if (XGetWindowProperty (d, win, sinkProp, 0, 2048, False, AnyPropertyType, &act, &fmt, &n, &left, &p) == Success && p)
				{
					printf ("sink: URI erhalten: '%.*s'\n", (int) n, p);
					XFree (p);
				}
				XEvent m {};
				m.type = ClientMessage;
				m.xclient.window = src;
				m.xclient.message_type = finished;
				m.xclient.format = 32;
				m.xclient.data.l[0] = (long) win;
				m.xclient.data.l[1] = (long) 1L << 8;
				m.xclient.data.l[2] = 1; // uebernommen
				m.xclient.data.l[3] = (long) copy;
				XSendEvent (d, src, False, NoEventMask, &m);
				XFlush (d);
				printf ("sink: ZIEL AKZEPTIERT, XdndFinished(1,Copy) gesendet\n");
				done = true;
			}
		}
		if (time (nullptr) - t0 > 120) { printf ("sink: ZEIT UEBERSCHRITTEN\n"); return 3; }
	}
	printf ("sink: FERTIG\n");
	return 0;
}
