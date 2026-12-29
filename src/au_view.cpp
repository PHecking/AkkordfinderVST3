// Fenster der Audio Unit: ein NSView-Behaelter, in dem dieselbe Ansicht wie im VST3-Plugin liegt.
#include "au.h"
#include "objc.h"
#include "platform.h"
#include <CoreGraphics/CoreGraphics.h>
#include <cstdio>
#include <dlfcn.h>

namespace akf {
namespace {

using namespace Steinberg;
constexpr const char* kHolder = "akfHolder";

struct Holder final : IPlugFrame { // gehoert dem Behaelter
	id box = nullptr;
	IPlugView* view = nullptr;

	// Das Plugin will eine andere Groesse (Eckgriff, geladene Einstellungen)
	tresult PLUGIN_API resizeView (IPlugView*, ViewRect* r) SMTG_OVERRIDE
	{
		if (!r || !box) return kInvalidArgument;
		const CGSize s {(CGFloat)r->getWidth (), (CGFloat)r->getHeight ()};
		// Manche Hosts richten sich nach der Groesse der uebergeordneten Ansicht
		if (id up = msg<id> (box, "superview")) msg (up, "setFrameSize:", s);
		msg (box, "setFrameSize:", s);
		return kResultTrue;
	}
	tresult PLUGIN_API queryInterface (const TUID id, void** obj) SMTG_OVERRIDE
	{
		QUERY_INTERFACE (id, obj, FUnknown::iid, IPlugFrame)
		QUERY_INTERFACE (id, obj, IPlugFrame::iid, IPlugFrame)
		*obj = nullptr;
		return kNoInterface;
	}
	uint32 PLUGIN_API addRef () SMTG_OVERRIDE { return 1000; }
	uint32 PLUGIN_API release () SMTG_OVERRIDE { return 1000; }
};

Holder* holder (id self)
{
	void* p = nullptr;
	object_getInstanceVariable (self, kHolder, &p);
	return static_cast<Holder*> (p);
}
template <class... A> void superCall (id self, const char* sel, A... a)
{
	objc_super s {self, reinterpret_cast<Class> (objc_getClass ("NSView"))};
	reinterpret_cast<void (*) (objc_super*, SEL, A...)> (objc_msgSendSuper) (&s, sel_registerName (sel), a...);
}

BOOL flipped_ (id, SEL) { return YES; }
BOOL notMovable_ (id, SEL) { return NO; }
void setFrameSize_ (id self, SEL, CGSize s)
{
	superCall (self, "setFrameSize:", s);
	Holder* h = holder (self);
	if (!h || !h->view) return;
	ViewRect now, want (0, 0, (int32)s.width, (int32)s.height);
	h->view->getSize (&now);
	if (now.getWidth () != want.getWidth () || now.getHeight () != want.getHeight ()) h->view->onSize (&want);
}
void dealloc_ (id self, SEL)
{
	if (Holder* h = holder (self)) {
		object_setInstanceVariable (self, kHolder, nullptr);
		h->box = nullptr;
		h->view->setFrame (nullptr);
		h->view->removed ();
		h->view->release ();
		delete h;
	}
	superCall (self, "dealloc");
}

// Klassennamen enthalten eine Adresse, damit sich verschiedene Fassungen im selben Prozess nicht stoeren
Class make (const char* base, const char* stem, void (*fill) (Class))
{
	char name[96];
	snprintf (name, sizeof name, "%s_%p", stem, (void*)&kHolder);
	if (id c = cls (name)) return reinterpret_cast<Class> (c);
	Class c = objc_allocateClassPair (reinterpret_cast<Class> (objc_getClass (base)), name, 0);
	if (!c) return nullptr;
	fill (c);
	objc_registerClassPair (c);
	return c;
}
template <class F> void add (Class c, const char* sel, F f, const char* types)
{
	std::string enc = types;
#if defined(__x86_64__)
	if (enc[0] == 'B') enc[0] = 'c'; // BOOL ist auf Intel-Macs signed char
#endif
	class_addMethod (c, sel_registerName (sel), reinterpret_cast<IMP> (f), enc.c_str ());
}

Class boxClass ()
{
	static Class c = make ("NSView", "AkkordfinderAUView", [] (Class k) {
		class_addIvar (k, kHolder, sizeof (void*), 3, "^v");
		add (k, "isFlipped", flipped_, "B@:");
		add (k, "mouseDownCanMoveWindow", notMovable_, "B@:");
		add (k, "setFrameSize:", setFrameSize_, "v@:{CGSize=dd}");
		add (k, "dealloc", dealloc_, "v@:");
	});
	return c;
}

unsigned interfaceVersion_ (id, SEL) { return 0; }
id description_ (id, SEL) { return nsstr ("Akkordfinder"); }
id uiView_ (id, SEL, AudioUnit unit, CGSize)
{
	// Zur Laufzeit gesucht: jeder AU-Host hat AudioToolbox geladen
	using Get = OSStatus (*) (AudioUnit, AudioUnitPropertyID, AudioUnitScope, AudioUnitElement, void*, UInt32*);
	auto get = reinterpret_cast<Get> (dlsym (RTLD_DEFAULT, "AudioUnitGetProperty"));
	AuLink* link = nullptr;
	UInt32 size = sizeof link;
	if (!get || get (unit, kAuLinkProperty, kAudioUnitScope_Global, 0, &link, &size) != noErr || !link) return nullptr;
	Class k = boxClass ();
	IPlugView* v = k ? createPlugView (link->model, link->changed) : nullptr;
	if (!v) return nullptr;
	ViewRect r;
	v->getSize (&r);
	id box = msg<id> (msg<id> (reinterpret_cast<id> (k), "alloc"), "initWithFrame:", CGRectMake (0, 0, r.getWidth (), r.getHeight ()));
	if (!box) { v->release (); return nullptr; }
	auto* h = new Holder;
	h->box = box; h->view = v;
	v->setFrame (h);
	object_setInstanceVariable (box, kHolder, h);
	msg<id> (box, "autorelease"); // raeumt auch im Fehlerfall auf
	return v->attached (box, kPlatformTypeNSView) == kResultTrue ? box : nullptr;
}

} // namespace

bool auCocoaView (AudioUnitCocoaViewInfo& out)
{
	Pool pool;
	static Class c = make ("NSObject", "AkkordfinderAUFactory", [] (Class k) {
		add (k, "interfaceVersion", interfaceVersion_, "I@:");
		add (k, "description", description_, "@@:");
		add (k, "uiViewForAudioUnit:withSize:", uiView_, "@@:^{ComponentInstanceRecord=}{CGSize=dd}");
		if (Protocol* p = objc_getProtocol ("AUCocoaUIBase")) class_addProtocol (k, p);
	});
	if (!c) return false;
	// Der Host sucht die Klasse ueber dieses Bundle. Zur Laufzeit erzeugte Klassen ordnet macOS dem Hauptprogramm zu.
	id bundle = msg<id> (cls ("NSBundle"), "bundleForClass:", c);
	id path = bundle ? msg<id> (bundle, "bundlePath") : nullptr;
	if (!path) return false;
	out.mCocoaAUViewBundleLocation = reinterpret_cast<CFURLRef> (msg<id> (msg<id> (cls ("NSURL"), "fileURLWithPath:", path), "retain"));
	out.mCocoaAUViewClass[0] = reinterpret_cast<CFStringRef> (msg<id> (nsstr (class_getName (c)), "retain"));
	return true;
}

} // namespace akf
