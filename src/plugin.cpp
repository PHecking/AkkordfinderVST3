// VST3-Huelle: Instrument mit einem Event-Eingang und stummem Stereo-Ausgang.
#include "model.h"
#include "platform.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "public.sdk/source/vst/vstaudioprocessoralgo.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/base/ibstream.h"
#include "pluginterfaces/base/ustring.h"
#include "pluginterfaces/vst/ivstevents.h"
#include <cstring>
#include <memory>

#define AKF_VERSION "2.3.0"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

const FUID kUid (0x6B1D4F2A, 0x93C84E17, 0xA05E7D31, 0x4C8F26B9);

class Akkordfinder : public SingleComponentEffect
{
public:
	Akkordfinder () : model_ (std::make_shared<akf::Model> ())
	{
		processContextRequirements.needTransportState ().needProjectTimeMusic ()
		    .needTempo ();
	}
	static FUnknown* create (void*) { return (IAudioProcessor*)new Akkordfinder; }

	tresult PLUGIN_API initialize (FUnknown* ctx) SMTG_OVERRIDE
	{
		tresult r = SingleComponentEffect::initialize (ctx);
		if (r != kResultOk) return r;
		model_->loadSettings (); // gespeicherter Standard; ein Projekt ueberschreibt ihn per setState
		addEventInput (STR16 ("MIDI In"), 16);
		addEventOutput (STR16 ("Akkorde"), 16);
		addAudioOutput (STR16 ("Stereo Out"), SpeakerArr::kStereo);
		return kResultOk;
	}

	tresult PLUGIN_API setBusArrangements (SpeakerArrangement*, int32 numIns, SpeakerArrangement* outs, int32 numOuts) SMTG_OVERRIDE
	{
		return numIns == 0 && numOuts == 1 && outs[0] == SpeakerArr::kStereo ? kResultTrue : kResultFalse;
	}
	tresult PLUGIN_API canProcessSampleSize (int32 s) SMTG_OVERRIDE { return s == kSample32 || s == kSample64 ? kResultTrue : kResultFalse; }

	tresult PLUGIN_API process (ProcessData& d) SMTG_OVERRIDE
	{
		for (int32 b = 0; b < d.numOutputs; ++b) {
			void** ch = getChannelBuffersPointer (processSetup, d.outputs[b]);
			uint32 bytes = getSampleFramesSizeInBytes (processSetup, d.numSamples);
			if (ch) for (int32 c = 0; c < d.outputs[b].numChannels; ++c) if (ch[c]) memset (ch[c], 0, bytes);
			d.outputs[b].silenceFlags = (1ull << d.outputs[b].numChannels) - 1;
		}
		if (const ProcessContext* c = d.processContext) {
			bool ok = c->state & ProcessContext::kProjectTimeMusicValid;
			if ((c->state & ProcessContext::kTempoValid) && c->tempo > 0) model_->hostTempo.store (c->tempo, std::memory_order_relaxed);
			if (ok) model_->hostPos.store (c->projectTimeMusic, std::memory_order_relaxed);
			model_->hostPlaying.store (ok && (c->state & ProcessContext::kPlaying), std::memory_order_relaxed);
			if (ok) model_->hostValid.store (true, std::memory_order_relaxed);
		}
		sendChords (d);
		return kResultOk;
	}

	// Sonst setzt Cubase stumme Plugins aus, und Playhead und MIDI-Ausgang blieben stehen
	uint32 PLUGIN_API getTailSamples () SMTG_OVERRIDE { return kInfiniteTail; }

	tresult PLUGIN_API setState (IBStream* s) SMTG_OVERRIDE
	{
		if (!s) return kInvalidArgument;
		akf::Bytes b;
		uint8_t tmp[4096];
		for (;;) {
			int32 n = 0;
			if (s->read (tmp, sizeof tmp, &n) != kResultOk || n <= 0) break;
			b.insert (b.end (), tmp, tmp + n);
			if (b.size () > (64u << 20)) return kResultFalse;
		}
		return model_->loadState (b.data (), b.size ()) ? kResultOk : kResultFalse;
	}
	tresult PLUGIN_API getState (IBStream* s) SMTG_OVERRIDE
	{
		if (!s) return kInvalidArgument;
		akf::Bytes b = model_->saveState ();
		int32 n = 0;
		return s->write (b.data (), (int32)b.size (), &n) == kResultOk && n == (int32)b.size () ? kResultOk : kResultFalse;
	}

	IPlugView* PLUGIN_API createView (FIDString name) SMTG_OVERRIDE
	{
		if (!name || strcmp (name, ViewType::kEditor) != 0) return nullptr;
		// Haelt den Controller am Leben, solange die Ansicht existiert
		IPtr<IEditController> self (static_cast<IEditController*> (this));
		return akf::createPlugView (model_, [self, this] { setDirty (true); });
	}

	OBJ_METHODS (Akkordfinder, SingleComponentEffect)
	REFCOUNT_METHODS (SingleComponentEffect)

	tresult PLUGIN_API setActive (TBool on) SMTG_OVERRIDE
	{
		if (!on) out_.reset ();
		return SingleComponentEffect::setActive (on);
	}

private:
	void sendChords (ProcessData& d)
	{
		if (d.numSamples <= 0) return; // reine Parameter-Aufrufe
		bool changed = false;
		const akf::Schedule* s = model_->schedule.acquire (changed);
		const ProcessContext* c = d.processContext;
		const bool playing = c && (c->state & ProcessContext::kPlaying) && (c->state & ProcessContext::kProjectTimeMusicValid)
		    && c->sampleRate > 0;
		const double tempo = c && (c->state & ProcessContext::kTempoValid) && c->tempo > 0 ? c->tempo : 120.0;
		IEventList* list = d.outputEvents;
		out_.process (s, changed, playing, c ? c->projectTimeMusic : 0, d.numSamples, playing ? tempo / 60.0 / c->sampleRate : 0,
		              [list] (const akf::ChordOut::Ev& e) {
			if (!list) return;
			Event v {};
			v.sampleOffset = e.offset;
			v.ppqPosition = e.ppq;
			if (e.on) {
				v.type = Event::kNoteOnEvent;
				v.noteOn.pitch = (int16)e.pitch; v.noteOn.velocity = e.vel / 127.f; v.noteOn.noteId = e.id;
			} else {
				v.type = Event::kNoteOffEvent;
				v.noteOff.pitch = (int16)e.pitch; v.noteOff.noteId = e.id;
			}
			list->addEvent (v);
		});
	}

	std::shared_ptr<akf::Model> model_;
	akf::ChordOut out_;
};

} // namespace

BEGIN_FACTORY_DEF ("Akkordfinder", "", "")
	DEF_CLASS2 (INLINE_UID_FROM_FUID (kUid), PClassInfo::kManyInstances, kVstAudioEffectClass, "Akkordfinder", 0,
	            "Instrument|Tools", AKF_VERSION, kVstVersionString, Akkordfinder::create)
END_FACTORY
