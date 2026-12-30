// Kleiner VST3-Host fuer Linux: laedt das Plugin per dlopen, geht die Factory
// durch, erzeugt Controller + Audio-Komponente und initialisiert sie. Dient der
// Diagnose, warum Reaper beim Scan 0 Effekte meldet.
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ipluginbase.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/base/funknown.h"
#include <dlfcn.h>
#include <cstdio>
using namespace Steinberg; using namespace Steinberg::Vst;
int main (int argc, char** argv)
{
	setvbuf (stdout, nullptr, _IONBF, 0);
	const char* path = argc > 1 ? argv[1] : "~/.vst3/Akkordfinder.vst3/Contents/x86_64-linux/Akkordfinder";
	void* h = dlopen (path, RTLD_NOW);
	if (!h) { printf ("dlopen FEHLER: %s\n", dlerror ()); return 1; }
	printf ("dlopen ok\n");
	auto init = (bool (*) (void*))dlsym (h, "ModuleEntry"); auto done = (bool (*) ())dlsym (h, "ModuleExit");
	auto getf = (IPluginFactory * (*) ())dlsym (h, "GetPluginFactory");
	if (!getf) { printf ("GetPluginFactory fehlt\n"); return 1; }
	if (init && !init (nullptr)) { printf ("ModuleEntry gab false\n"); return 1; }
	printf ("ModuleEntry ok\n");
	IPluginFactory* fac = getf ();
	if (!fac) { printf ("Factory ist null\n"); return 1; }
	printf ("countClasses=%u\n", fac->countClasses ());
	for (uint32 i = 0; i < fac->countClasses (); i++) {
		PClassInfo ci;
		if (fac->getClassInfo (i, &ci) != kResultOk) { printf ("getClassInfo %u FEHLER\n", i); continue; }
		printf ("Klasse %u: cid=%s cat=%s name=%s\n", i, ci.cid, ci.category, ci.name);
		FUnknownPtr<IPluginFactory> facPtr (fac);
		FUnknownPtr<IPluginFactory2> f2 (facPtr.get ());
		if (f2) { PClassInfo2 ci2; if (f2->getClassInfo2 (i, &ci2) == kResultOk) printf ("  class2: vendor=%s sub=%s ver=%s\n", ci2.vendor, ci2.subCategories, ci2.version); }
	}
	PClassInfo ci; if (fac->getClassInfo (0, &ci) != kResultOk) return 1;
	IComponent* c = nullptr;
	tresult r = fac->createInstance (ci.cid, IComponent::iid, (void**)&c);
	printf ("createInstance(IComponent)=%d\n", (int)r);
	if (r != kResultOk || !c) return 1;
	r = c->initialize (nullptr);
	printf ("initialize=%d\n", (int)r);
	FUnknownPtr<IEditController> ec (c);
	printf ("IEditController=%s\n", ec ? "ja" : "NEIN");
	if (ec) {
		IComponent* ec2 = (IComponent*)ec.get (); // Controller-Komponente getrennt erzeugen
		IComponent* cc = nullptr;
		r = fac->createInstance (ci.cid, IComponent::iid, (void**)&cc);
		printf ("createInstance Component 2=%d\n", (int)r);
		if (cc) { cc->initialize (nullptr); FUnknownPtr<IAudioProcessor> ap (cc); printf ("IAudioProcessor=%s\n", ap ? "ja" : "NEIN"); cc->terminate (); cc->release (); }
	}
	c->terminate (); c->release ();
	if (done) done ();
	printf ("FERTIG\n");
	dlclose (h);
	return 0;
}
