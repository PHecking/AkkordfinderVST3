// Kurze Schreibweise fuer Objective-C-Aufrufe aus C++.
#pragma once
#include <objc/message.h>
#include <objc/runtime.h>
#include <string>

namespace akf {

template <class R = void, class... A> R msg (id o, const char* sel, A... a)
{
	return reinterpret_cast<R (*) (id, SEL, A...)> (objc_msgSend) (o, sel_registerName (sel), a...);
}
inline id cls (const char* n) { return reinterpret_cast<id> (objc_getClass (n)); }
inline id nsstr (const std::string& s) { id r = msg<id> (cls ("NSString"), "stringWithUTF8String:", s.c_str ()); return r ? r : msg<id> (cls ("NSString"), "string"); }
inline std::string stdstr (id s) { const char* c = s ? msg<const char*> (s, "UTF8String") : nullptr; return c ? c : ""; }
inline bool responds (id o, const char* sel) { return msg<BOOL> (o, "respondsToSelector:", sel_registerName (sel)); }
inline id arr1 (id o) { return msg<id> (cls ("NSArray"), "arrayWithObject:", o); }

struct Pool { // eigener Autorelease-Pool, unabhaengig vom Host
	id p = msg<id> (msg<id> (cls ("NSAutoreleasePool"), "alloc"), "init");
	~Pool () { msg (p, "drain"); }
};

} // namespace akf
