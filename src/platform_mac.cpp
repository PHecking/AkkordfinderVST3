// macOS-Oberflaeche: NSView, Drag & Drop in beide Richtungen, Dateidialoge.
// Klassen werden zur Laufzeit erzeugt, damit es im DAW-Prozess keine Namenskollisionen gibt.
#include "platform.h"
#include "objc.h"
#include "ui.h"
#include "version.h"
#include "public.sdk/source/common/pluginview.h"
#include "pluginterfaces/base/keycodes.h"
#include <CoreGraphics/CoreGraphics.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace akf {
namespace {

struct CGCanvas final : Canvas {
	CGContextRef c;
	explicit CGCanvas (CGContextRef x) : c (x) {}
	static double ch (uint32_t v, int s) { return ((v >> s) & 255) / 255.0; }
	void fillCol (uint32_t v) { CGContextSetRGBFillColor (c, ch (v, 24), ch (v, 16), ch (v, 8), ch (v, 0)); }
	void strokeCol (uint32_t v) { CGContextSetRGBStrokeColor (c, ch (v, 24), ch (v, 16), ch (v, 8), ch (v, 0)); }
	void path (Rect r, double q)
	{
		q = std::max (0.0, std::min ({q, r.w / 2, r.h / 2}));
		double x1 = r.x + r.w, y1 = r.y + r.h;
		CGContextBeginPath (c);
		CGContextMoveToPoint (c, r.x + r.w / 2, r.y);
		CGContextAddArcToPoint (c, x1, r.y, x1, y1, q);
		CGContextAddArcToPoint (c, x1, y1, r.x, y1, q);
		CGContextAddArcToPoint (c, r.x, y1, r.x, r.y, q);
		CGContextAddArcToPoint (c, r.x, r.y, x1, r.y, q);
		CGContextClosePath (c);
	}
	void fill (Rect r, uint32_t v, double q) override
	{
		if (r.w <= 0 || r.h <= 0) return;
		fillCol (v);
		if (q <= 0) CGContextFillRect (c, CGRectMake (r.x, r.y, r.w, r.h));
		else { path (r, q); CGContextFillPath (c); }
	}
	void stroke (Rect r, uint32_t v, double q, double w, bool dashed) override
	{
		strokeCol (v);
		CGContextSetLineWidth (c, w);
		const CGFloat d[2] = {6, 5};
		CGContextSetLineDash (c, 0, dashed ? d : nullptr, dashed ? 2 : 0);
		path (r, q);
		CGContextStrokePath (c);
	}
	void line (double x0, double y0, double x1, double y1, uint32_t v, double w) override
	{
		strokeCol (v);
		CGContextSetLineWidth (c, w);
		CGContextSetLineDash (c, 0, nullptr, 0);
		CGContextBeginPath (c);
		CGContextMoveToPoint (c, x0, y0);
		CGContextAddLineToPoint (c, x1, y1);
		CGContextStrokePath (c);
	}
	void circle (double x, double y, double r, uint32_t v) override { fillCol (v); CGContextFillEllipseInRect (c, CGRectMake (x - r, y - r, 2 * r, 2 * r)); }
	static id attrs (double size, bool bold, uint32_t v)
	{
		id font = msg<id> (cls ("NSFont"), "systemFontOfSize:weight:", (CGFloat)size, (CGFloat)(bold ? .3 : 0.));
		id col = msg<id> (cls ("NSColor"), "colorWithSRGBRed:green:blue:alpha:", (CGFloat)ch (v, 24), (CGFloat)ch (v, 16), (CGFloat)ch (v, 8), (CGFloat)ch (v, 0));
		id d = msg<id> (cls ("NSMutableDictionary"), "dictionary");
		msg (d, "setObject:forKey:", font, nsstr ("NSFont"));   // NSFontAttributeName
		msg (d, "setObject:forKey:", col, nsstr ("NSColor"));   // NSForegroundColorAttributeName
		return d;
	}
	void text (const std::string& s, double x, double y, double size, bool bold, uint32_t v) override
	{
		msg (nsstr (s), "drawAtPoint:withAttributes:", CGPoint {x, y}, attrs (size, bold, v));
	}
	double textWidth (const std::string& s, double size, bool bold) override
	{
		return msg<CGSize> (nsstr (s), "sizeWithAttributes:", attrs (size, bold, 0xffffffff)).width;
	}
	void fillOutline (const Outline& o, uint32_t v) override
	{
		fillCol (v);
		CGContextBeginPath (c);
		auto p = o.pts.begin ();
		for (char k : o.ops) {
			if (k == 'M') { CGContextMoveToPoint (c, p->first, p->second); ++p; }
			else if (k == 'L') { CGContextAddLineToPoint (c, p->first, p->second); ++p; }
			else if (k == 'C') { CGContextAddCurveToPoint (c, p[0].first, p[0].second, p[1].first, p[1].second, p[2].first, p[2].second); p += 3; }
			else CGContextClosePath (c);
		}
		CGContextFillPath (c);
	}
	void gradient (Rect r, uint32_t a, uint32_t b, double q) override
	{
		if (r.w <= 0 || r.h <= 0) return;
		const CGFloat col[8] = {ch (a, 24), ch (a, 16), ch (a, 8), ch (a, 0), ch (b, 24), ch (b, 16), ch (b, 8), ch (b, 0)}, loc[2] = {0, 1};
		CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB (); // derselbe Farbraum wie bei CGContextSetRGBFillColor
		CGGradientRef g = CGGradientCreateWithColorComponents (cs, col, loc, 2);
		CGContextSaveGState (c);
		path (r, q); CGContextClip (c);
		CGContextDrawLinearGradient (c, g, CGPoint {r.x, r.y}, CGPoint {r.x + r.w, r.y + r.h}, 3); // vor und nach dem Verlauf weiterfuellen
		CGContextRestoreGState (c);
		CGGradientRelease (g); CGColorSpaceRelease (cs);
	}
	void pushClip (Rect r) override { CGContextSaveGState (c); CGContextClipToRect (c, CGRectMake (r.x, r.y, std::max (0.0, r.w), std::max (0.0, r.h))); }
	void popClip () override { CGContextRestoreGState (c); }
};

struct ViewState {
	std::shared_ptr<Model> model;
	std::function<void ()> changed;
	Ui ui;
	id view = nullptr, timer = nullptr;
	std::function<void (int, int)> requestSize;
	double keyTime = -1; // Zeitstempel der zuletzt behandelten Taste
	bool borderCursor = false;
	bool resizing = false; CGPoint start {}; int w0 = 0, h0 = 0; // Ziehen am Eckgriff
	ViewState (std::shared_ptr<Model> m, std::function<void ()> c) : model (std::move (m)), changed (std::move (c)), ui (*model) {}
	void redraw () { if (view) msg (view, "setNeedsDisplay:", (BOOL)YES); }
};

constexpr const char* kIvar = "akfState";
ViewState* state (id self)
{
	void* p = nullptr;
	object_getInstanceVariable (self, kIvar, &p);
	return static_cast<ViewState*> (p);
}

CGPoint eventPos (id self, id ev) { return msg<CGPoint> (self, "convertPoint:fromView:", msg<CGPoint> (ev, "locationInWindow"), (id) nullptr); }
CGPoint uiPos (ViewState* st, id self, id ev) { CGPoint p = eventPos (self, ev); return {p.x / st->ui.scale (), p.y / st->ui.scale ()}; }
CGPoint screenPos () { return msg<CGPoint> (cls ("NSEvent"), "mouseLocation"); }

// --- Dateien -------------------------------------------------------------
bool loadUrl (ViewState* st, id url)
{
	if (!url || !msg<BOOL> (url, "isFileURL")) return false;
	id data = msg<id> (cls ("NSData"), "dataWithContentsOfURL:", url);
	if (!data) return false;
	unsigned long n = msg<unsigned long> (data, "length");
	if (n < 14 || n > (32ul << 20)) return false;
	std::string name = stdstr (msg<id> (msg<id> (url, "lastPathComponent"), "stringByDeletingPathExtension"));
	return st->model->load (static_cast<const uint8_t*> (msg<const void*> (data, "bytes")), n, name);
}

id tempDir () // eigener Ordner je Vorgang, damit die DAW die Datei auch verzoegert lesen kann
{
	id uuid = msg<id> (msg<id> (cls ("NSUUID"), "UUID"), "UUIDString");
	id base = msg<id> (msg<id> (cls ("NSFileManager"), "defaultManager"), "temporaryDirectory");
	id dir = msg<id> (msg<id> (base, "URLByAppendingPathComponent:", nsstr ("Akkordfinder")), "URLByAppendingPathComponent:isDirectory:", uuid, (BOOL)YES);
	msg<BOOL> (msg<id> (cls ("NSFileManager"), "defaultManager"), "createDirectoryAtURL:withIntermediateDirectories:attributes:error:", dir, (BOOL)YES, (id) nullptr, (id*)nullptr);
	return dir;
}

bool writeUrl (const Bytes& b, id url)
{
	id data = msg<id> (cls ("NSData"), "dataWithBytes:length:", (const void*)b.data (), (unsigned long)b.size ());
	return msg<BOOL> (data, "writeToURL:atomically:", url, (BOOL)YES);
}

void loaded (id self, ViewState* st, bool ok)
{
	if (ok) { st->ui.clearMessage (); st->changed (); }
	else st->ui.setMessage ("Darin sind keine MIDI-Noten enthalten", "No MIDI notes found");
	(void)self;
	st->redraw ();
}

void openFile (id self)
{
	id p = msg<id> (cls ("NSOpenPanel"), "openPanel");
	msg (p, "setCanChooseDirectories:", (BOOL)NO);
	msg (p, "setAllowsMultipleSelection:", (BOOL)NO);
	if (responds (p, "setAllowedFileTypes:")) {
		id a = msg<id> (cls ("NSMutableArray"), "array");
		for (auto* e : {"mid", "midi", "smf"}) msg (a, "addObject:", nsstr (e));
		msg (p, "setAllowedFileTypes:", a);
	}
	if (msg<long> (p, "runModal") != 1) return;
	if (ViewState* st = state (self)) loaded (self, st, loadUrl (st, msg<id> (p, "URL")));
}

void saveFile (id self)
{
	ViewState* st = state (self);
	if (!st) return;
	id p = msg<id> (cls ("NSSavePanel"), "savePanel");
	msg (p, "setNameFieldStringValue:", nsstr (st->model->exportName ()));
	if (msg<long> (p, "runModal") != 1) return;
	st = state (self);
	if (!st) return;
	bool ok = writeUrl (st->model->midi (), msg<id> (p, "URL"));
	if (ok) st->ui.setMessage ("Datei gesichert", "File saved"); else st->ui.setMessage ("Datei konnte nicht gesichert werden", "Could not save the file");
	st->redraw ();
}

void saveSettingsFile (id self)
{
	ViewState* s0 = state (self);
	if (!s0) return;
	id p = msg<id> (cls ("NSSavePanel"), "savePanel");
	msg (p, "setNameFieldStringValue:", nsstr (s0->ui.tr ("Meine Einstellungen.akkordfinder", "My settings.akkordfinder")));
	if (msg<long> (p, "runModal") != 1) return;
	ViewState* st = state (self);
	if (!st) return;
	std::string path = stdstr (msg<id> (msg<id> (p, "URL"), "path"));
	if (!path.empty () && st->model->saveSettings (path)) st->ui.setMessage ("Einstellungen gespeichert", "Settings saved"); else st->ui.setMessage ("Speichern fehlgeschlagen", "Could not save");
	st->redraw ();
}

void loadSettingsFile (id self)
{
	id p = msg<id> (cls ("NSOpenPanel"), "openPanel");
	msg (p, "setCanChooseDirectories:", (BOOL)NO);
	msg (p, "setAllowsMultipleSelection:", (BOOL)NO);
	if (msg<long> (p, "runModal") != 1) return;
	ViewState* st = state (self);
	if (!st) return;
	std::string path = stdstr (msg<id> (msg<id> (p, "URL"), "path"));
	int w0 = st->model->viewW, h0 = st->model->viewH;
	bool ok = !path.empty () && st->model->loadSettings (path);
	if (ok) st->ui.setMessage ("Einstellungen geladen", "Settings loaded"); else st->ui.setMessage ("Keine Akkordfinder-Einstellungen", "Not an Akkordfinder settings file");
	int w = st->model->viewW, h = st->model->viewH;
	st->model->viewW = w0; st->model->viewH = h0; // gilt erst, wenn der Host die Groesse annimmt
	st->redraw ();
	if (!ok) return;
	st->changed ();
	st->requestSize (w, h);
}

void beginDrag (id self, id ev)
{
	ViewState* st = state (self);
	id url = msg<id> (tempDir (), "URLByAppendingPathComponent:", nsstr (st->model->exportName ()));
	if (!writeUrl (st->model->midi (), url)) { st->ui.setMessage ("MIDI-Datei konnte nicht erzeugt werden", "Could not create the MIDI file"); st->redraw (); return; }
	id item = msg<id> (msg<id> (cls ("NSDraggingItem"), "alloc"), "initWithPasteboardWriter:", url);
	id icon = msg<id> (msg<id> (cls ("NSWorkspace"), "sharedWorkspace"), "iconForFile:", msg<id> (url, "path"));
	CGPoint p = eventPos (self, ev);
	msg (item, "setDraggingFrame:contents:", CGRectMake (p.x - 24, p.y - 24, 48, 48), icon);
	msg<id> (self, "beginDraggingSessionWithItems:event:source:", arr1 (item), ev, self);
	msg (item, "release");
}

// --- Objective-C-Methoden --------------------------------------------------
BOOL yes_ (id, SEL) { return YES; }
BOOL no_ (id, SEL) { return NO; }
BOOL yes1_ (id, SEL, id) { return YES; }

void drawRect_ (id self, SEL, CGRect)
{
	ViewState* st = state (self);
	if (!st) return;
	CGContextRef c = msg<CGContextRef> (msg<id> (cls ("NSGraphicsContext"), "currentContext"), "CGContext");
	if (!c) return;
	CGContextSaveGState (c);
	CGContextScaleCTM (c, st->ui.scale (), st->ui.scale ());
	CGCanvas cv (c);
	st->ui.draw (cv);
	CGContextRestoreGState (c);
}

// Tastaturfokus nur, solange der Akkord-Editor offen ist; sonst gehoeren alle Tasten der DAW
void updateFocus (id self, ViewState* st, bool mayTake)
{
	id win = msg<id> (self, "window");
	if (!win) return;
	const bool have = msg<id> (win, "firstResponder") == self, want = st->ui.editing ();
	if (want && !have && mayTake) msg<BOOL> (win, "makeFirstResponder:", self);
	else if (!want && have) msg<BOOL> (win, "makeFirstResponder:", (id) nullptr);
}

// Dieselbe Taste kann ueber den Host (onKeyDown) und ueber die NSView eintreffen: nur einmal werten
bool arrowKey (ViewState* st, int dir, id ev)
{
	if (!st->ui.editing ()) return false;
	const double t = ev ? msg<double> (ev, "timestamp") : -1;
	if (t >= 0 && t == st->keyTime) return true;
	if (!st->ui.moveFocus (dir)) return false;
	st->keyTime = t;
	st->redraw ();
	return true;
}
BOOL acceptsFirst_ (id self, SEL) { auto* st = state (self); return st && st->ui.editing () ? YES : NO; }
void keyDown_ (id self, SEL, id ev)
{
	auto* st = state (self);
	const unsigned short code = msg<unsigned short> (ev, "keyCode");
	const bool mods = msg<unsigned long> (ev, "modifierFlags") & 0x1E0000ul; // Umschalt, Ctrl, Option, Befehl
	if (st && !mods && (code == 123 || code == 124) && arrowKey (st, code == 123 ? -1 : 1, ev)) return;
	msg (msg<id> (self, "nextResponder"), "keyDown:", ev); // alles andere an die DAW
}

void perform (id self, Action a, id ev)
{
	ViewState* st = state (self);
	if (!st) return;
	st->redraw ();
	updateFocus (self, st, true);
	msg<id> (self, "retain"); // Dialoge koennen das Fenster ueberleben
	switch (a) {
		case Action::OpenFile: openFile (self); break;
		case Action::SaveFile: saveFile (self); break;
		case Action::BeginDrag: beginDrag (self, ev); break;
		case Action::SaveSettings: saveSettingsFile (self); break;
		case Action::LoadSettings: loadSettingsFile (self); break;
		case Action::OpenUpdates:
			msg<BOOL> (msg<id> (cls ("NSWorkspace"), "sharedWorkspace"), "openURL:", msg<id> (cls ("NSURL"), "URLWithString:", nsstr (AKF_UPDATE_URL)));
			break;
		case Action::Changed: st->changed (); break;
		case Action::None: break;
	}
	msg (self, "release");
}
void mouseDown_ (id self, SEL, id ev)
{
	auto* st = state (self);
	if (!st) return;
	CGPoint p = uiPos (st, self, ev);
	st->resizing = st->ui.gripRect ().has (p.x, p.y);
	if (st->resizing) { st->start = screenPos (); st->w0 = st->model->viewW; st->h0 = st->model->viewH; }
	else perform (self, st->ui.mouseDown (p.x, p.y), ev);
}
void mouseUp_ (id self, SEL, id ev)
{
	if (auto* st = state (self)) {
		if (st->resizing) { st->resizing = false; return; }
		CGPoint p = uiPos (st, self, ev);
		perform (self, st->ui.mouseUp (p.x, p.y), ev);
	}
}
void mouseDragged_ (id self, SEL, id ev)
{
	if (auto* st = state (self)) {
		if (st->resizing) { // Bildschirmkoordinaten: unabhaengig davon, wie der Host das Fenster verschiebt
			CGPoint s = screenPos ();
			st->requestSize (st->w0 + (int)(s.x - st->start.x), st->h0 - (int)(s.y - st->start.y));
			return;
		}
		CGPoint p = uiPos (st, self, ev);
		Action a = st->ui.mouseDragged (p.x, p.y);
		if (a != Action::None) perform (self, a, ev);
	}
}
// Zeiger wird zum Doppelpfeil, wo sich eine Akkordgrenze ziehen laesst
void setBorderCursor (ViewState* st, bool on)
{
	if (!on && !st->borderCursor) return;
	st->borderCursor = on;
	msg (msg<id> (cls ("NSCursor"), on ? "resizeLeftRightCursor" : "arrowCursor"), "set");
}
void mouseMoved_ (id self, SEL, id ev) { if (auto* st = state (self)) { CGPoint p = uiPos (st, self, ev); if (st->ui.mouseMoved (p.x, p.y)) st->redraw (); setBorderCursor (st, st->ui.overBorder ()); } }
void mouseExited_ (id self, SEL, id) { if (auto* st = state (self)) { if (st->ui.mouseMoved (-1, -1)) st->redraw (); setBorderCursor (st, false); } }
void scrollWheel_ (id self, SEL, id ev)
{
	if (auto* st = state (self)) {
		double k = msg<BOOL> (ev, "hasPreciseScrollingDeltas") ? 1 : 12;
		if (st->ui.wheel (msg<CGFloat> (ev, "scrollingDeltaX") * k, msg<CGFloat> (ev, "scrollingDeltaY") * k)) st->redraw ();
	}
}
void magnify_ (id self, SEL, id ev)
{
	if (auto* st = state (self)) {
		CGPoint p = uiPos (st, self, ev);
		if (st->ui.magnify (p.x, p.y, msg<CGFloat> (ev, "magnification"))) st->redraw ();
	}
}
void smartMagnify_ (id self, SEL, id ev) // Doppeltipp mit zwei Fingern
{
	if (auto* st = state (self)) {
		CGPoint p = uiPos (st, self, ev);
		if (st->ui.resetZoom (p.x, p.y)) st->redraw ();
	}
}
void tick_ (id self, SEL, id)
{
	if (auto* st = state (self)) {
		if (st->ui.tick ()) st->redraw ();
		updateFocus (self, st, false);
	}
}

unsigned long dropOp (id self, id info)
{
	if (msg<id> (info, "draggingSource") == self) return 0;
	unsigned long m = msg<unsigned long> (info, "draggingSourceOperationMask");
	for (unsigned long o : {1ul, 4ul, 2ul}) if (m & o) return o; // Copy, Generic, Link - nie Move (wuerde den Clip loeschen)
	return 0;
}
unsigned long dragEntered_ (id self, SEL, id info)
{
	unsigned long op = dropOp (self, info);
	if (auto* st = state (self)) { st->ui.setDropHover (op != 0); st->redraw (); }
	return op;
}
unsigned long dragUpdated_ (id self, SEL, id info) { return dropOp (self, info); }
void dragExited_ (id self, SEL, id) { if (auto* st = state (self)) { st->ui.setDropHover (false); st->redraw (); } }

BOOL performDrop_ (id self, SEL, id info)
{
	ViewState* st = state (self);
	if (!st) return NO;
	st->ui.setDropHover (false);
	id pb = msg<id> (info, "draggingPasteboard");
	bool ok = false;
	// 1. Dateien
	id urls = msg<id> (pb, "readObjectsForClasses:options:", arr1 (cls ("NSURL")), (id) nullptr);
	for (unsigned long i = 0, n = urls ? msg<unsigned long> (urls, "count") : 0; i < n && !ok; ++i)
		ok = loadUrl (st, msg<id> (urls, "objectAtIndex:", i));
	// 2. aeltere Dateilisten
	if (!ok) {
		id list = msg<id> (pb, "propertyListForType:", nsstr ("NSFilenamesPboardType"));
		if (list && msg<BOOL> (list, "isKindOfClass:", cls ("NSArray")))
			for (unsigned long i = 0, n = msg<unsigned long> (list, "count"); i < n && !ok; ++i)
				ok = loadUrl (st, msg<id> (cls ("NSURL"), "fileURLWithPath:", msg<id> (list, "objectAtIndex:", i)));
	}
	// 3. MIDI-Rohdaten unter einem beliebigen Typnamen
	id items = ok ? nullptr : msg<id> (pb, "pasteboardItems");
	for (unsigned long i = 0, n = items ? msg<unsigned long> (items, "count") : 0; i < n && i < 16 && !ok; ++i) {
		id it = msg<id> (items, "objectAtIndex:", i), types = msg<id> (it, "types");
		for (unsigned long k = 0, tn = types ? msg<unsigned long> (types, "count") : 0; k < tn && !ok; ++k) {
			id data = msg<id> (it, "dataForType:", msg<id> (types, "objectAtIndex:", k));
			unsigned long len = data ? msg<unsigned long> (data, "length") : 0;
			if (len >= 14 && len <= (32ul << 20))
				ok = st->model->load (static_cast<const uint8_t*> (msg<const void*> (data, "bytes")), len, "MIDI-Clip");
		}
	}
	// 4. Dateiversprechen: die DAW schreibt die Datei erst jetzt
	if (!ok) {
		id pr = msg<id> (pb, "readObjectsForClasses:options:", arr1 (cls ("NSFilePromiseReceiver")), (id) nullptr);
		if (pr && msg<unsigned long> (pr, "count")) {
			msg<id> (self, "retain");
			__block bool done = false;
			void (^reader) (id, id) = ^(id url, id err) {
				if (done) return;
				done = true;
				Pool pool;
				if (auto* s = state (self)) loaded (self, s, !err && loadUrl (s, url));
				msg (self, "release");
			};
			msg (msg<id> (pr, "objectAtIndex:", 0ul), "receivePromisedFilesAtDestination:options:operationQueue:reader:",
			     tempDir (), msg<id> (cls ("NSDictionary"), "dictionary"), msg<id> (cls ("NSOperationQueue"), "mainQueue"), reader);
			st->redraw ();
			return YES;
		}
	}
	loaded (self, st, ok);
	return ok ? YES : NO;
}
unsigned long sourceMask_ (id, SEL, id, long) { return 1ul | 4ul; } // Copy | Generic

Class viewClass ()
{
	static Class k = nullptr;
	if (k) return k;
	char name[96];
	snprintf (name, sizeof name, "AkkordfinderView_%p", (void*)&k);
	if ((k = objc_getClass (name))) return k;
	Class c = objc_allocateClassPair (objc_getClass ("NSView"), name, 0);
	if (!c) return nullptr;
	class_addIvar (c, kIvar, sizeof (void*), 3, "^v");
	auto add = [&] (const char* s, auto f, const char* t) {
		std::string enc = t;
#if defined(__x86_64__)
		if (enc[0] == 'B') enc[0] = 'c'; // BOOL ist auf Intel-Macs signed char
#endif
		class_addMethod (c, sel_registerName (s), reinterpret_cast<IMP> (f), enc.c_str ());
	};
	add ("isFlipped", yes_, "B@:");
	add ("isOpaque", yes_, "B@:");
	add ("mouseDownCanMoveWindow", no_, "B@:");
	add ("acceptsFirstMouse:", yes1_, "B@:@");
	add ("drawRect:", drawRect_, "v@:{CGRect={CGPoint=dd}{CGSize=dd}}");
	add ("mouseDown:", mouseDown_, "v@:@");
	add ("mouseDragged:", mouseDragged_, "v@:@");
	add ("mouseUp:", mouseUp_, "v@:@");
	add ("acceptsFirstResponder", acceptsFirst_, "B@:");
	add ("keyDown:", keyDown_, "v@:@");
	add ("mouseMoved:", mouseMoved_, "v@:@");
	add ("mouseExited:", mouseExited_, "v@:@");
	add ("scrollWheel:", scrollWheel_, "v@:@");
	add ("magnifyWithEvent:", magnify_, "v@:@");
	add ("smartMagnifyWithEvent:", smartMagnify_, "v@:@");
	add ("akfTick:", tick_, "v@:@");
	add ("draggingEntered:", dragEntered_, "Q@:@");
	add ("draggingUpdated:", dragUpdated_, "Q@:@");
	add ("draggingExited:", dragExited_, "v@:@");
	add ("prepareForDragOperation:", yes1_, "B@:@");
	add ("performDragOperation:", performDrop_, "B@:@");
	add ("draggingSession:sourceOperationMaskForDraggingContext:", sourceMask_, "Q@:@q");
	if (Protocol* p = objc_getProtocol ("NSDraggingSource")) class_addProtocol (c, p);
	objc_registerClassPair (c);
	return k = c;
}

class MacPlugView : public Steinberg::CPluginView {
public:
	MacPlugView (std::shared_ptr<Model> m, std::function<void ()> ch) : st_ (std::move (m), std::move (ch))
	{
		st_.requestSize = [this] (int w, int h) {
			Ui::clampSize (w, h);
			Steinberg::ViewRect r (0, 0, w, h);
			if (plugFrame && (w != rect.getWidth () || h != rect.getHeight ())) plugFrame->resizeView (this, &r);
		};
		int w = st_.model->viewW, h = st_.model->viewH;
		apply (w, h);
	}
	~MacPlugView () override { detach (); }

	Steinberg::tresult PLUGIN_API isPlatformTypeSupported (Steinberg::FIDString t) SMTG_OVERRIDE
	{
		return t && strcmp (t, Steinberg::kPlatformTypeNSView) == 0 ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}
	Steinberg::tresult PLUGIN_API canResize () SMTG_OVERRIDE { return Steinberg::kResultTrue; }
	Steinberg::tresult PLUGIN_API checkSizeConstraint (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		int w = r->getWidth (), h = r->getHeight ();
		Ui::clampSize (w, h);
		r->right = r->left + w; r->bottom = r->top + h;
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API onSize (Steinberg::ViewRect* r) SMTG_OVERRIDE
	{
		if (!r) return Steinberg::kInvalidArgument;
		Pool pool;
		apply (r->getWidth (), r->getHeight ());
		return Steinberg::kResultTrue;
	}
	Steinberg::tresult PLUGIN_API attached (void* parent, Steinberg::FIDString type) SMTG_OVERRIDE
	{
		if (!parent || isPlatformTypeSupported (type) != Steinberg::kResultTrue || st_.view) return Steinberg::kResultFalse;
		Pool pool;
		Class k = viewClass ();
		if (!k) return Steinberg::kResultFalse;
		id v = msg<id> (msg<id> (reinterpret_cast<id> (k), "alloc"), "initWithFrame:", CGRectMake (0, 0, rect.getWidth (), rect.getHeight ()));
		if (!v) return Steinberg::kResultFalse;
		st_.view = v;
		object_setInstanceVariable (v, kIvar, &st_);
		id types = msg<id> (cls ("NSMutableArray"), "array");
		for (auto* t : {"public.file-url", "NSFilenamesPboardType", "public.midi-audio", "public.midi", "com.apple.midi", "public.data", "public.item"})
			msg (types, "addObject:", nsstr (t));
		if (id pr = msg<id> (cls ("NSFilePromiseReceiver"), "readableDraggedTypes")) msg (types, "addObjectsFromArray:", pr);
		msg (v, "registerForDraggedTypes:", types);
		// MouseEnteredAndExited | MouseMoved | ActiveAlways | InVisibleRect
		id area = msg<id> (msg<id> (cls ("NSTrackingArea"), "alloc"), "initWithRect:options:owner:userInfo:", CGRectMake (0, 0, 0, 0), 0x01ul | 0x02ul | 0x80ul | 0x200ul, v, (id) nullptr);
		msg (v, "addTrackingArea:", area);
		msg (area, "release");
		msg (static_cast<id> (parent), "addSubview:", v);
		st_.timer = msg<id> (cls ("NSTimer"), "scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:", 1.0 / Ui::kFps, v, sel_registerName ("akfTick:"), (id) nullptr, (BOOL)YES);
		// auch waehrend Maus-Tracking im Host weiterlaufen (NSRunLoopCommonModes)
		msg (msg<id> (cls ("NSRunLoop"), "currentRunLoop"), "addTimer:forMode:", st_.timer, nsstr ("kCFRunLoopCommonModes"));
		return CPluginView::attached (parent, type);
	}
	Steinberg::tresult PLUGIN_API onKeyDown (Steinberg::char16, Steinberg::int16 code, Steinberg::int16 mods) SMTG_OVERRIDE
	{
		if (!st_.view || mods || (code != Steinberg::KEY_LEFT && code != Steinberg::KEY_RIGHT)) return Steinberg::kResultFalse;
		Pool pool;
		id ev = msg<id> (msg<id> (cls ("NSApplication"), "sharedApplication"), "currentEvent");
		if (ev && msg<unsigned long> (ev, "type") != 10) ev = nullptr; // nur NSEventTypeKeyDown
		return arrowKey (&st_, code == Steinberg::KEY_LEFT ? -1 : 1, ev) ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}
	Steinberg::tresult PLUGIN_API onKeyUp (Steinberg::char16, Steinberg::int16 code, Steinberg::int16 mods) SMTG_OVERRIDE
	{
		return st_.ui.editing () && !mods && (code == Steinberg::KEY_LEFT || code == Steinberg::KEY_RIGHT) ? Steinberg::kResultTrue : Steinberg::kResultFalse;
	}
	Steinberg::tresult PLUGIN_API removed () SMTG_OVERRIDE
	{
		detach ();
		return CPluginView::removed ();
	}
private:
	void apply (int w, int h)
	{
		Ui::clampSize (w, h);
		rect = Steinberg::ViewRect (0, 0, w, h);
		st_.model->viewW = w; st_.model->viewH = h;
		st_.ui.setSize (w, h);
		if (st_.view) { msg (st_.view, "setFrame:", CGRectMake (0, 0, w, h)); st_.redraw (); }
	}
	void detach ()
	{
		if (!st_.view) return;
		Pool pool;
		id v = st_.view;
		object_setInstanceVariable (v, kIvar, nullptr); // spaete Rueckrufe laufen ins Leere
		msg (st_.timer, "invalidate");                  // loest die Referenz des Timers auf v
		msg (v, "unregisterDraggedTypes");
		msg (v, "removeFromSuperview");
		msg (v, "release");
		st_.view = st_.timer = nullptr;
	}
	ViewState st_;
};

} // namespace

Steinberg::IPlugView* createPlugView (std::shared_ptr<Model> model, std::function<void ()> onChanged)
{
	return new MacPlugView (std::move (model), std::move (onChanged));
}

} // namespace akf
