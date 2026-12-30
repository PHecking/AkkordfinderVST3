// Verpackt das VST3-Modul fuer test_clap_linux.cpp so, dass dieselben Pruefungen gelten. Der IRunLoop ruft die Host-Funktionen des Tests auf.
#pragma once
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include <clap/clap.h>
#include <cstring>
#include <dlfcn.h>
namespace vst3 {
using namespace Steinberg; using namespace Steinberg::Vst;
inline void* lib = nullptr;
struct Plug : IPlugFrame, Linux::IRunLoop, IComponentHandler, IComponentHandler2 {
	clap_plugin_t api {}; const clap_host_t* h; IComponent* c = nullptr; IPlugView* v = nullptr;
	const clap_host_timer_support_t* ht = nullptr; const clap_host_posix_fd_support_t* hf = nullptr; const clap_host_gui_t* hg = nullptr; const clap_host_state_t* hs = nullptr;
	Linux::ITimerHandler* timer = nullptr; clap_id id = 0; Linux::IEventHandler* ev = nullptr; int fd = -1;
	tresult PLUGIN_API resizeView (IPlugView* w, ViewRect* r) override { return hg->request_resize (h, r->getWidth (), r->getHeight ()) ? w->onSize (r) : kResultFalse; }
	tresult PLUGIN_API registerTimer (Linux::ITimerHandler* t, Linux::TimerInterval ms) override { if (timer || !ht || !ht->register_timer (h, (uint32_t)ms, &id)) return kResultFalse; timer = t; t->addRef (); return kResultTrue; }
	tresult PLUGIN_API unregisterTimer (Linux::ITimerHandler* t) override { if (t != timer || !t) return kResultFalse; ht->unregister_timer (h, id); timer = nullptr; t->release (); return kResultTrue; }
	tresult PLUGIN_API registerEventHandler (Linux::IEventHandler* e, int f) override { if (ev || !hf || !hf->register_fd (h, f, 1)) return kResultFalse; ev = e; fd = f; e->addRef (); return kResultTrue; }
	tresult PLUGIN_API unregisterEventHandler (Linux::IEventHandler* e) override { if (e != ev || !e) return kResultFalse; hf->unregister_fd (h, fd); ev = nullptr; e->release (); return kResultTrue; }
	tresult PLUGIN_API beginEdit (ParamID) override { return kResultOk; } tresult PLUGIN_API performEdit (ParamID, ParamValue) override { return kResultOk; } tresult PLUGIN_API endEdit (ParamID) override { return kResultOk; } tresult PLUGIN_API restartComponent (int32) override { return kResultOk; }
	tresult PLUGIN_API setDirty (TBool on) override { if (on) hs->mark_dirty (h); return kResultOk; } tresult PLUGIN_API requestOpenEditor (FIDString) override { return kResultFalse; } tresult PLUGIN_API startGroupEdit () override { return kResultOk; } tresult PLUGIN_API finishGroupEdit () override { return kResultOk; }
	tresult PLUGIN_API queryInterface (const TUID i, void** o) override
	{
		QUERY_INTERFACE (i, o, FUnknown::iid, IPlugFrame) QUERY_INTERFACE (i, o, IPlugFrame::iid, IPlugFrame) QUERY_INTERFACE (i, o, Linux::IRunLoop::iid, Linux::IRunLoop) QUERY_INTERFACE (i, o, IComponentHandler::iid, IComponentHandler) QUERY_INTERFACE (i, o, IComponentHandler2::iid, IComponentHandler2)
		*o = nullptr; return kNoInterface;
	}
	uint32 PLUGIN_API addRef () override { return 1000; } uint32 PLUGIN_API release () override { return 1000; }
};
inline Plug& P (const clap_plugin_t* p) { return *(Plug*)p->plugin_data; }
inline const clap_plugin_state_t state {[] (const clap_plugin_t* p, const clap_ostream_t* s) { MemoryStream m; return P (p).c->getState (&m) == kResultOk && s->write (s, m.getData (), m.getSize ()) == m.getSize (); },
	[] (const clap_plugin_t* p, const clap_istream_t* s) { MemoryStream m; char b[4096]; int64_t n; while ((n = s->read (s, b, sizeof b)) > 0) m.write (b, (int32)n, nullptr); m.seek (0, IBStream::kIBSeekSet, nullptr); return P (p).c->setState (&m) == kResultOk; }};
inline const clap_plugin_timer_support_t timer {[] (const clap_plugin_t* p, clap_id i) { if (P (p).timer && P (p).id == i) P (p).timer->onTimer (); }};
inline const clap_plugin_posix_fd_support_t fds {[] (const clap_plugin_t* p, int f, clap_posix_fd_flags_t) { if (P (p).ev && P (p).fd == f) P (p).ev->onFDIsSet (f); }};
inline bool api (const clap_plugin_t*, const char* a, bool f) { return !strcmp (a, "x11") && !f; }
inline const clap_plugin_gui_t gui {api, [] (const clap_plugin_t*, const char** a, bool* f) { *a = "x11"; *f = false; return true; },
	[] (const clap_plugin_t* p, const char*, bool) { FUnknownPtr<IEditController> e (P (p).c); P (p).v = e->createView ("editor"); return P (p).v && P (p).v->isPlatformTypeSupported (kPlatformTypeX11EmbedWindowID) == kResultTrue && P (p).v->isPlatformTypeSupported (kPlatformTypeHWND) != kResultTrue && P (p).v->setFrame (&P (p)) == kResultTrue; },
	[] (const clap_plugin_t* p) { auto*& v = P (p).v; if (!v) return; v->removed (); v->setFrame (nullptr); v->release (); v = nullptr; },
	[] (const clap_plugin_t* p, double s) { FUnknownPtr<IPlugViewContentScaleSupport> x (P (p).v); return x && x->setContentScaleFactor ((float)s) == kResultTrue; },
	[] (const clap_plugin_t* p, uint32_t* w, uint32_t* h) { ViewRect r; if (!P (p).v || P (p).v->getSize (&r) != kResultTrue) return false; *w = r.getWidth (); *h = r.getHeight (); return true; },
	[] (const clap_plugin_t* p) { return P (p).v->canResize () == kResultTrue; }, [] (const clap_plugin_t*, clap_gui_resize_hints_t*) { return false; },
	[] (const clap_plugin_t* p, uint32_t* w, uint32_t* h) { ViewRect r (0, 0, *w, *h); if (P (p).v->checkSizeConstraint (&r) != kResultTrue) return false; *w = r.getWidth (); *h = r.getHeight (); return true; },
	[] (const clap_plugin_t* p, uint32_t w, uint32_t h) { ViewRect r (0, 0, w, h); return P (p).v->onSize (&r) == kResultTrue; },
	[] (const clap_plugin_t* p, const clap_window_t* w) { return P (p).v->attached (w->ptr, kPlatformTypeX11EmbedWindowID) == kResultTrue; },
	[] (const clap_plugin_t*, const clap_window_t*) { return false; }, [] (const clap_plugin_t*, const char*) {}, [] (const clap_plugin_t*) { return true; }, [] (const clap_plugin_t*) { return true; }};
inline const clap_plugin_t* create (const clap_plugin_factory_t*, const clap_host_t* h, const char*)
{
	auto* x = new Plug; x->h = h; x->api.plugin_data = x;
	x->api.init = [] (const clap_plugin_t* p) {
		Plug& x = P (p); auto ext = [&] (const char* n) { return x.h->get_extension (x.h, n); };
		x.ht = (const clap_host_timer_support_t*)ext (CLAP_EXT_TIMER_SUPPORT); x.hf = (const clap_host_posix_fd_support_t*)ext (CLAP_EXT_POSIX_FD_SUPPORT); x.hg = (const clap_host_gui_t*)ext (CLAP_EXT_GUI); x.hs = (const clap_host_state_t*)ext (CLAP_EXT_STATE);
		auto* f = ((IPluginFactory * (PLUGIN_API*)())dlsym (lib, "GetPluginFactory")) (); PClassInfo ci; f->getClassInfo (0, &ci); static HostApplication app;
		if (f->createInstance (ci.cid, IComponent::iid, (void**)&x.c) != kResultOk || x.c->initialize (&app) != kResultOk) return false;
		f->release (); FUnknownPtr<IEditController> e (x.c); return e && e->setComponentHandler (&x) == kResultOk;
	};
	x->api.destroy = [] (const clap_plugin_t* p) { gui.destroy (p); { FUnknownPtr<IEditController> e (P (p).c); e->setComponentHandler (nullptr); } P (p).c->terminate (); P (p).c->release (); delete &P (p); };
	x->api.get_extension = [] (const clap_plugin_t*, const char* n) -> const void* { return !strcmp (n, CLAP_EXT_GUI) ? (const void*)&gui : !strcmp (n, CLAP_EXT_STATE) ? (const void*)&state : !strcmp (n, CLAP_EXT_TIMER_SUPPORT) ? (const void*)&timer : (const void*)&fds; };
	return &x->api;
}
inline const clap_plugin_entry_t* entry (void* l)
{
	lib = l;
	static const clap_plugin_factory_t f {[] (const clap_plugin_factory_t*) { return 1u; }, nullptr, create};
	static const clap_plugin_entry_t e {CLAP_VERSION_INIT, [] (const char*) { return ((bool (*) (void*))dlsym (lib, "ModuleEntry")) (lib); }, [] { ((bool (*) ())dlsym (lib, "ModuleExit")) (); }, [] (const char*) -> const void* { return &f; }};
	return &e;
}
} // namespace vst3
