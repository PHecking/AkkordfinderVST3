// Sendet die Akkord-Noten synchron zum Transport. Laeuft im Audio-Thread: keine Locks, kein Speicher.
#pragma once
#include "song.h"
#include <algorithm>
#include <atomic>
#include <cmath>

namespace akf {

struct Schedule { std::vector<OutNote> notes; double maxLen = 0; bool enabled = true; }; // Projektzeit, nach on sortiert

// Uebergabe UI -> Audio. publish() nur unter dem Model-Mutex, acquire() nur im Audio-Thread.
class ScheduleSlot {
public:
	~ScheduleSlot () { delete pending_.load (); delete retired_.load (); delete cur_; }
	void publish (Schedule* s) { delete retired_.exchange (nullptr); delete pending_.exchange (s); }
	const Schedule* acquire (bool& changed)
	{
		changed = false;
		if (pending_.load (std::memory_order_relaxed) && !retired_.load ())
			if (Schedule* n = pending_.exchange (nullptr)) { retired_.store (cur_); cur_ = n; changed = true; }
		return cur_;
	}
private:
	std::atomic<Schedule*> pending_ {nullptr}, retired_ {nullptr};
	Schedule* cur_ = nullptr;
};

class ChordOut {
public:
	struct Ev { int offset; bool on; int pitch, vel, id; double ppq; };

	void reset () { resetSeq_.fetch_add (1, std::memory_order_release); } // Host-seitig beendet; Hauptthread-dsafe: schreibt nur ein Atomic,
	// das Raeumen der internen Arrays uebernimmt der naechste process()-Aufruf (Audio-Thread) selbst.

	// emit (const Ev&) wird zeitlich sortiert aufgerufen, Note-Offs vor Note-Ons
	template <class F> void process (const Schedule* s, bool changed, bool playing, double t0, int samples, double perSample, F&& emit)
	{
		const int64_t r = resetSeq_.load (std::memory_order_acquire);
		if (r != seen_) { seen_ = r; nAct_ = 0; pos_ = kNone; } // von reset() (fremder Thread) angefordert
		n_ = 0;
		if (!playing || !s || !s->enabled || samples <= 0 || perSample <= 0) { allOff (0, t0); pos_ = kNone; flush (emit); return; }
		const double t1 = t0 + samples * perSample;
		const bool jump = pos_ == kNone || std::fabs (t0 - pos_) > .02;
		const double from = jump ? t0 : pos_;
		if (jump) allOff (0, t0);
		if (jump || changed) chase (*s, from);
		pos_ = std::max (from, t1);
		auto off = [&] (double q) { return std::clamp ((int)std::lround ((q - t0) / perSample), 0, samples - 1); };
		for (int i = nAct_; i-- > 0;) if (act_[i].off < t1) { add ({off (act_[i].off), false, act_[i].pitch, 0, act_[i].id, act_[i].off}); act_[i] = act_[--nAct_]; }
		auto it = std::lower_bound (s->notes.begin (), s->notes.end (), from, [] (const OutNote& n, double q) { return n.on < q; });
		for (; it != s->notes.end () && it->on < t1; ++it) {
			start (*it, off (it->on), it->on);
			if (it->off < t1 && nAct_ && act_[nAct_ - 1].off == it->off) { --nAct_; add ({off (it->off), false, it->pitch, 0, act_[nAct_].id, it->off}); }
		}
		flush (emit);
	}

private:
	struct Act { int pitch; double off; int id; };
	std::atomic<int64_t> resetSeq_ {0}; // von reset() (Hauptthread) erhoeht; process() (Audio-Thread) holt es nach
	int64_t seen_ = 0;
	static constexpr double kNone = -1e18;
	static constexpr int kMaxAct = 64, kMaxEv = 512;

	void add (const Ev& e) { if (n_ < kMaxEv) ev_[n_++] = e; }
	void start (const OutNote& n, int offset, double ppq)
	{
		if (nAct_ >= kMaxAct || n_ > kMaxEv - kMaxAct - 2) return; // Platz fuer die Note-Offs freihalten
		act_[nAct_++] = {n.pitch, n.off, id_};
		add ({offset, true, n.pitch, n.vel, id_, ppq});
		id_ = id_ >= 1000000 ? 1 : id_ + 1;
	}
	void allOff (int offset, double ppq)
	{
		for (int i = 0; i < nAct_; ++i) add ({offset, false, act_[i].pitch, 0, act_[i].id, ppq});
		nAct_ = 0;
	}
	// Klingende Toene an den Sollzustand bei q angleichen; gleiche Toene klingen ohne Neuanschlag weiter
	void chase (const Schedule& s, double q)
	{
		bool keep[kMaxAct] = {};
		const int old = nAct_;
		const OutNote* fresh[kMaxAct]; int nf = 0;
		auto it = std::lower_bound (s.notes.begin (), s.notes.end (), q - s.maxLen - 1e-6, [] (const OutNote& n, double x) { return n.on < x; });
		for (; it != s.notes.end () && it->on < q; ++it) {
			if (it->off <= q + .05) continue;
			bool found = false;
			for (int i = 0; i < old && !found; ++i) if (!keep[i] && act_[i].pitch == it->pitch) { keep[i] = found = true; act_[i].off = it->off; }
			if (!found && nf < kMaxAct) fresh[nf++] = &*it;
		}
		int k = 0;
		for (int i = 0; i < old; ++i) {
			if (keep[i]) act_[k++] = act_[i];
			else add ({0, false, act_[i].pitch, 0, act_[i].id, q});
		}
		nAct_ = k;
		for (int i = 0; i < nf; ++i) start (*fresh[i], 0, q);
	}
	template <class F> void flush (F&& emit)
	{
		// Einfuegesortieren: stabil, ohne Speicheranforderung
		auto less = [] (const Ev& a, const Ev& b) { return a.offset != b.offset ? a.offset < b.offset : a.on < b.on; };
		for (int i = 1; i < n_; ++i) { Ev e = ev_[i]; int j = i; while (j > 0 && less (e, ev_[j - 1])) { ev_[j] = ev_[j - 1]; --j; } ev_[j] = e; }
		for (int i = 0; i < n_; ++i) emit (ev_[i]);
		n_ = 0;
	}

	Act act_[kMaxAct]; int nAct_ = 0;
	Ev ev_[kMaxEv]; int n_ = 0;
	int id_ = 1;
	double pos_ = kNone;
};

} // namespace akf
