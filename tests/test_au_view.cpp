// Prueft das Fenster der Audio Unit (au_view.cpp mit platform_mac.cpp) unter Linux x86-64 gegen eine nachgebildete Objective-C-Laufzeit:
// Aufbau, Groessenwechsel in beide Richtungen, Abbau. Unbekannte Methoden liefern 0.
#include "../src/au.h"
#include "../src/objc.h"
#include "../src/platform.h"
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <map>
#include <set>
#include <cstdlib>
struct objc_class { objc_class* isa; std::string name; objc_class* up; std::map<std::string, IMP> m; };
struct objc_object { objc_class* isa; int rc = 1; void* ivar = nullptr; CGSize size {}; id parent = nullptr; std::string text; std::vector<id> kids; };
static std::map<std::string, objc_class*> classes; static int views = 0; static std::vector<id> pool;
static objc_class gMeta {nullptr, "Meta", nullptr, {}};
extern "C" {
Class objc_getClass (const char* n) { auto i = classes.find (n); return i == classes.end () ? nullptr : i->second; }
Protocol* objc_getProtocol (const char*) { return nullptr; }
Class objc_allocateClassPair (Class up, const char* n, size_t) { return up ? new objc_class {&gMeta, n, up, {}} : nullptr; }
void objc_registerClassPair (Class c) { classes[c->name] = c; }
BOOL class_addIvar (Class, const char*, size_t, uint8_t, const char*) { return true; }
BOOL class_addMethod (Class c, SEL s, IMP f, const char*) { c->m[s] = f; return true; }
BOOL class_addProtocol (Class, Protocol*) { return true; }
const char* class_getName (Class c) { return c->name.c_str (); }
SEL sel_registerName (const char* s) { static std::set<std::string> t; return t.insert (s).first->c_str (); }
void* object_getInstanceVariable (id o, const char*, void** v) { *v = o->ivar; return o; }
void* object_setInstanceVariable (id o, const char*, void* v) { o->ivar = v; return o; }
}
static CGSize zero (id, SEL) { return {0, 0}; }
static Class classOf (id o) { return ((objc_class*)o)->isa == &gMeta ? nullptr : o->isa; }
static id makeObj (Class c) { auto* o = new objc_object; o->isa = c; return o; }
static bool isView (Class c) { for (; c; c = c->up) if (c->name == "NSView") return true; return false; }
extern "C" __attribute__ ((used)) IMP akfFind (id o, SEL s)
{
	if (!o) return (IMP)zero;
	if (Class k = classOf (o)) { for (; k; k = k->up) { auto i = k->m.find (s); if (i != k->m.end ()) return i->second; } return (IMP)zero; }
	auto i = ((Class)o)->m.find (std::string ("+") + s); if (i != ((Class)o)->m.end ()) return i->second;
	return !strcmp (s, "alloc") ? (IMP) + [] (id c, SEL) { if (isView ((Class)c)) ++views; return makeObj ((Class)c); } : (IMP)zero;
}
extern "C" __attribute__ ((used)) IMP akfFindSuper (objc_super* p, SEL s) { for (Class k = p->super_class; k; k = k->up) { auto i = k->m.find (s); if (i != k->m.end ()) return i->second; } return (IMP)zero; }
// Argumentregister sichern, Methode suchen, hineinspringen
#define SAVE "push %rbp\n mov %rsp,%rbp\n and $-16,%rsp\n sub $112,%rsp\n mov %rdi,(%rsp)\n mov %rsi,8(%rsp)\n mov %rdx,16(%rsp)\n mov %rcx,24(%rsp)\n mov %r8,32(%rsp)\n mov %r9,40(%rsp)\n movsd %xmm0,48(%rsp)\n movsd %xmm1,56(%rsp)\n movsd %xmm2,64(%rsp)\n movsd %xmm3,72(%rsp)\n"
#define LOAD "mov %rax,%r11\n mov (%rsp),%rdi\n mov 8(%rsp),%rsi\n mov 16(%rsp),%rdx\n mov 24(%rsp),%rcx\n mov 32(%rsp),%r8\n mov 40(%rsp),%r9\n movsd 48(%rsp),%xmm0\n movsd 56(%rsp),%xmm1\n movsd 64(%rsp),%xmm2\n movsd 72(%rsp),%xmm3\n mov %rbp,%rsp\n pop %rbp\n"
__asm__ (".globl objc_msgSend\nobjc_msgSend:\n" SAVE "call akfFind\n" LOAD "xor %eax,%eax\n jmp *%r11\n.globl objc_msgSendSuper\nobjc_msgSendSuper:\n" SAVE "call akfFindSuper\n" LOAD "mov (%rdi),%rdi\n xor %eax,%eax\n jmp *%r11\n");
// --- Klassen ---------------------------------------------------------------
static void rel (id o) { if (--o->rc == 0) akf::msg (o, "dealloc"); }
static void drain () { auto p = std::move (pool); pool.clear (); for (id o : p) rel (o); }
static void setSize (id o, SEL, CGSize s) { o->size = s; }
static Class cl (const char* n, const char* up = nullptr) { Class c = new objc_class {&gMeta, n, up ? objc_getClass (up) : nullptr, {}}; objc_registerClassPair (c); return c; }
#define M(c, s, f) c->m[s] = (IMP) + f
static void setup ()
{
	Class o = cl ("NSObject");
	M (o, "init", [] (id x, SEL) { return x; }); M (o, "retain", [] (id x, SEL) { ++x->rc; return x; }); M (o, "release", [] (id x, SEL) { rel (x); }); M (o, "autorelease", [] (id x, SEL) { pool.push_back (x); return x; });
	M (o, "dealloc", [] (id x, SEL) { for (id k : x->kids) { k->parent = nullptr; rel (k); } if (isView (x->isa)) --views; delete x; });
	Class v = cl ("NSView", "NSObject");
	M (v, "initWithFrame:", [] (id x, SEL, CGRect r) { akf::msg (x, "setFrameSize:", r.size); return x; });
	M (v, "setFrame:", [] (id x, SEL, CGRect r) { akf::msg (x, "setFrameSize:", r.size); }); M (v, "setFrameSize:", setSize);
	M (v, "superview", [] (id x, SEL) { return x->parent; });
	M (v, "addSubview:", [] (id x, SEL, id k) { ++k->rc; k->parent = x; x->kids.push_back (k); });
	M (v, "removeFromSuperview", [] (id x, SEL) { if (id p = x->parent) { x->parent = nullptr; for (size_t i = 0; i < p->kids.size (); ++i) if (p->kids[i] == x) { p->kids.erase (p->kids.begin () + i); break; } rel (x); } });
	Class s = cl ("NSString", "NSObject"); M (s, "+stringWithUTF8String:", [] (id c, SEL, const char* t) { id x = makeObj ((Class)c); x->text = t; pool.push_back (x); return x; });
	Class a = cl ("NSAutoreleasePool", "NSObject"); M (a, "drain", [] (id x, SEL) { rel (x); });
	Class b = cl ("NSBundle", "NSObject"); M (b, "+bundleForClass:", [] (id c, SEL, Class) { id x = makeObj ((Class)c); pool.push_back (x); return x; }); M (b, "bundlePath", [] (id, SEL) { return akf::nsstr ("/Applications/Host.app"); });
	Class u = cl ("NSURL", "NSObject"); M (u, "+fileURLWithPath:", [] (id c, SEL, id p) { id x = makeObj ((Class)c); x->text = p->text; pool.push_back (x); return x; });
	Class t = cl ("NSTimer", "NSObject"); (void)t; cl ("NSTrackingArea", "NSObject"); cl ("NSMutableArray", "NSObject"); cl ("NSRunLoop", "NSObject"); cl ("NSFilePromiseReceiver", "NSObject"); cl ("NSNumber", "NSObject");
	M (t, "+scheduledTimerWithTimeInterval:target:selector:userInfo:repeats:", [] (id c, SEL, double, id target, SEL, id, BOOL) { id x = makeObj ((Class)c); ++target->rc; x->parent = target; return x; });
	M (t, "invalidate", [] (id x, SEL) { id v = x->parent; x->parent = nullptr; rel (x); if (v) rel (v); });
}
// Von platform_mac.cpp referenziert, hier ohne Wirkung
extern "C" {
void CGContextSaveGState (CGContextRef) {} void CGContextRestoreGState (CGContextRef) {} void CGContextScaleCTM (CGContextRef, CGFloat, CGFloat) {} void CGContextClipToRect (CGContextRef, CGRect) {}
void CGContextSetRGBFillColor (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat) {} void CGContextSetRGBStrokeColor (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat) {} void CGContextSetLineWidth (CGContextRef, CGFloat) {} void CGContextSetLineDash (CGContextRef, CGFloat, const CGFloat*, size_t) {}
void CGContextBeginPath (CGContextRef) {} void CGContextClosePath (CGContextRef) {} void CGContextMoveToPoint (CGContextRef, CGFloat, CGFloat) {} void CGContextAddLineToPoint (CGContextRef, CGFloat, CGFloat) {} void CGContextAddArcToPoint (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat) {}
void CGContextFillPath (CGContextRef) {} void CGContextClip (CGContextRef) {} void CGContextAddCurveToPoint (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat) {} CGColorSpaceRef CGColorSpaceCreateDeviceRGB () { return nullptr; } void CGColorSpaceRelease (CGColorSpaceRef) {} CGGradientRef CGGradientCreateWithColorComponents (CGColorSpaceRef, const CGFloat*, const CGFloat*, size_t) { return nullptr; } void CGGradientRelease (CGGradientRef) {} void CGContextDrawLinearGradient (CGContextRef, CGGradientRef, CGPoint, CGPoint, CGGradientDrawingOptions) {}
void CGContextStrokePath (CGContextRef) {} void CGContextFillRect (CGContextRef, CGRect) {} void CGContextFillEllipseInRect (CGContextRef, CGRect) {}
void _Block_object_assign (void*, const void*, int) {} void _Block_object_dispose (const void*, int) {} void* _NSConcreteStackBlock[32]; void* _NSConcreteGlobalBlock[32];
// Das Fenster holt sich die Verbindung ueber diese Host-Funktion
static akf::AuLink* gLink;
__attribute__ ((visibility ("default"))) OSStatus AudioUnitGetProperty (AudioUnit, AudioUnitPropertyID id, AudioUnitScope, AudioUnitElement, void* out, UInt32* n) { if (id != akf::kAuLinkProperty || *n != sizeof gLink || !gLink) return -1; memcpy (out, &gLink, sizeof gLink); return 0; }
}
static int bad = 0; static void ck (const char* w, bool ok) { printf ("%s %s\n", ok ? "ok  " : "FAIL", w); bad += !ok; }
int main ()
{
	using akf::msg; setup ();
	akf::AuLink link; link.model = std::make_shared<akf::Model> (); int changes = 0; link.changed = [&] { ++changes; };
	AudioUnitCocoaViewInfo i {}; ck ("Klasse gemeldet", akf::auCocoaView (i)); id name = (id)i.mCocoaAUViewClass[0]; id url = (id)i.mCocoaAUViewBundleLocation; drain (); // Referenzen muessen das ueberleben
	Class f = objc_getClass (name->text.c_str ()); ck ("Klasse auffindbar", f != nullptr); ck ("Bundle", url->text == "/Applications/Host.app");
	AudioUnitCocoaViewInfo i2 {}; akf::auCocoaView (i2); ck ("zweite Abfrage gleich", ((id)i2.mCocoaAUViewClass[0])->text == name->text);
	id fac = msg<id> (msg<id> ((id)f, "alloc"), "init"); ck ("Schnittstellenversion", msg<unsigned> (fac, "interfaceVersion") == 0);
	ck ("ohne Verbindung kein Fenster", msg<id> (fac, "uiViewForAudioUnit:withSize:", (AudioUnit)0x1, CGSize {1, 1}) == nullptr && views == 0);
	gLink = &link; auto make = [&] { return msg<id> (fac, "uiViewForAudioUnit:withSize:", (AudioUnit)0x1, CGSize {1, 1}); };
	id box = make (); ck ("Fenster erzeugt", box && views == 2 && box->kids.size () == 1);
	auto same = [&] (double w, double h) { return box->size.width == w && box->size.height == h && box->kids[0]->size.width == w && box->kids[0]->size.height == h; };
	ck ("Standardgroesse", same (840, 470));
	id win = msg<id> (msg<id> ((id)objc_getClass ("NSView"), "alloc"), "initWithFrame:", CGRectMake (0, 0, 840, 470)); msg (win, "addSubview:", box); drain (); ck ("lebt nach Autorelease weiter", views == 3);
	msg (box, "setFrameSize:", CGSize {1000, 600}); ck ("Host aendert Groesse", same (1000, 600) && link.model->viewW == 1000);
	msg (box, "setFrame:", CGRectMake (0, 0, 900, 560)); ck ("Host aendert Rahmen", same (900, 560));
	msg (box, "setFrameSize:", CGSize {10, 10}); ck ("Mindestgroesse der Ansicht", box->kids[0]->size.width >= 400); msg (box, "setFrameSize:", CGSize {900, 560});
	// Eckgriff: Druecken rechts unten, Maus um 100/50 bewegen (Bildschirmkoordinaten zeigen nach oben)
	Class ev = cl ("NSEvent", "NSObject"); static CGPoint at {900 - 4, 560 - 4}, screen {500, 500}; M (ev, "locationInWindow", [] (id, SEL) { return at; }); M (ev, "+mouseLocation", [] (id, SEL) { return screen; });
	objc_getClass ("NSView")->m["convertPoint:fromView:"] = (IMP) + [] (id, SEL, CGPoint p, id) { return p; }; id e = makeObj (ev); id view = box->kids[0];
	msg (view, "mouseDown:", e); screen = {600, 450}; msg (view, "mouseDragged:", e); msg (view, "mouseUp:", e); ck ("Eckgriff vergroessert alles", same (1000, 610) && win->size.width == 1000 && win->size.height == 610);
	static std::string opened; Class ws = cl ("NSWorkspace", "NSObject"); M (ws, "+sharedWorkspace", [] (id c, SEL) { return c; }); M (ws, "+openURL:", [] (id, SEL, id u) { opened = u->text; return true; });
	objc_getClass ("NSURL")->m["+URLWithString:"] = objc_getClass ("NSURL")->m["+fileURLWithPath:"]; msg (box, "setFrameSize:", CGSize {840, 470});
	auto click = [&] (double x, double y) { at = {x, y}; msg (view, "mouseDown:", e); msg (view, "mouseUp:", e); }; click (550, 28); click (740, 250); ck ("Update-Link oeffnet die GitHub-Seite", opened == "https://github.com/PHecking/AkkordfinderVST3");
	msg (box, "setFrameSize:", CGSize {1000, 610});
	msg (box, "removeFromSuperview"); drain (); ck ("Fenster abgebaut", views == 1); rel (win); ck ("nichts uebrig", views == 0);
	{ id b1 = make (), b2 = make (); ck ("zwei Fenster", b1 && b2 && b1 != b2 && views == 4 && b1->size.width == 1000); drain (); ck ("beide abgebaut", views == 0); }
	rel (e); rel (fac); printf ("%s\n", bad ? "FEHLER" : "alles bestanden"); return bad;
}
