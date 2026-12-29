#include "song.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace akf {

double Song::end () const
{
	double e = 0;
	for (auto& n : notes) e = std::max (e, n.off);
	return e;
}

void Song::normalize ()
{
	std::stable_sort (notes.begin (), notes.end (), [] (const Note& a, const Note& b) {
		return a.on != b.on ? a.on < b.on : a.pitch < b.pitch;
	});
	std::stable_sort (sigs.begin (), sigs.end (), [] (auto& a, auto& b) { return a.pos < b.pos; });
	std::stable_sort (tempos.begin (), tempos.end (), [] (auto& a, auto& b) { return a.pos < b.pos; });
	sigs.erase (std::remove_if (sigs.begin (), sigs.end (), [] (const TimeSig& s) {
		return s.num < 1 || s.num > 64 || s.den < 1 || s.den > 64 || !(s.pos >= 0);
	}), sigs.end ());
	if (sigs.empty () || sigs[0].pos > 1e-6) sigs.insert (sigs.begin (), TimeSig {});
}

namespace {

struct Reader {
	const uint8_t* p; const uint8_t* e;
	bool ok = true;
	int u8 () { if (p >= e) { ok = false; return 0; } return *p++; }
	uint32_t be (int n) { uint32_t v = 0; while (n--) v = (v << 8) | (uint32_t)u8 (); return v; }
	uint32_t var () {
		uint32_t v = 0;
		for (int i = 0; i < 4; ++i) { int b = u8 (); v = (v << 7) | (b & 0x7f); if (!(b & 0x80)) break; }
		return v;
	}
	void skip (uint32_t n) { if ((size_t)(e - p) < n) { p = e; ok = false; } else p += n; }
};

struct RawEv { double t; int kind; int ch; int pitch; int vel; }; // kind 0=off 1=pedal 2=on

void finishNotes (std::vector<RawEv>& evs, double endT, std::vector<Note>& out)
{
	std::stable_sort (evs.begin (), evs.end (), [] (const RawEv& a, const RawEv& b) {
		return a.t != b.t ? a.t < b.t : a.kind < b.kind;
	});
	struct Active { Note n; bool released; };
	std::vector<Active> act;
	bool pedal[16] = {};
	auto close = [&] (size_t i, double t) {
		act[i].n.off = t;
		if (act[i].n.off - act[i].n.on > 1e-4) out.push_back (act[i].n);
		act.erase (act.begin () + (long)i);
	};
	for (auto& ev : evs) {
		if (ev.kind == 0) {
			for (size_t i = 0; i < act.size (); ++i)
				if (!act[i].released && act[i].n.ch == ev.ch && act[i].n.pitch == ev.pitch) {
					if (pedal[ev.ch]) act[i].released = true; else close (i, ev.t);
					break;
				}
		} else if (ev.kind == 1) {
			bool down = ev.vel >= 64;
			if (pedal[ev.ch] && !down)
				for (size_t i = act.size (); i-- > 0;)
					if (act[i].released && act[i].n.ch == ev.ch) close (i, ev.t);
			pedal[ev.ch] = down;
		} else {
			for (size_t i = act.size (); i-- > 0;)
				if (act[i].released && act[i].n.ch == ev.ch && act[i].n.pitch == ev.pitch) close (i, ev.t);
			Note n; n.on = ev.t; n.pitch = ev.pitch; n.vel = ev.vel; n.ch = ev.ch;
			act.push_back ({n, false});
		}
	}
	while (!act.empty ()) close (act.size () - 1, std::max (endT, act.back ().n.on + 0.25));
}

} // namespace

bool parseMidi (const uint8_t* data, size_t size, Song& out)
{
	static const char kHd[] = "MThd";
	auto it = std::search (data, data + size, kHd, kHd + 4);
	if (it == data + size) return false;
	Reader r {it + 4, data + size};
	uint32_t hl = r.be (4);
	const uint8_t* hs = r.p;
	r.be (2); r.be (2);
	uint32_t div = r.be (2);
	if (!r.ok || hl < 6 || div == 0) return false;
	r.p = hs; r.skip (hl);
	double tpq = div;
	if (div & 0x8000) { // SMPTE: Ticks pro Sekunde, als 120 BPM interpretiert
		int fps = 256 - (int)(div >> 8);
		tpq = fps * (double)(div & 0xff) / 2.0;
		if (tpq <= 0) return false;
	}

	Song s;
	while (r.ok && r.e - r.p >= 8) {
		bool isTrk = memcmp (r.p, "MTrk", 4) == 0;
		r.p += 4;
		uint32_t len = r.be (4);
		Reader t {r.p, r.p + std::min<size_t> (len, (size_t)(r.e - r.p))};
		r.p = t.e;
		if (!isTrk) continue;
		uint64_t tick = 0;
		int status = 0;
		std::vector<RawEv> evs;
		while (t.ok && t.p < t.e) {
			tick += t.var ();
			double q = (double)tick / tpq;
			int b = t.u8 ();
			if (!t.ok) break;
			if (b == 0xff) {
				int type = t.u8 ();
				uint32_t n = t.var ();
				const uint8_t* m = t.p;
				t.skip (n);
				if (!t.ok) break;
				if (type == 0x51 && n >= 3) {
					double us = (m[0] << 16) | (m[1] << 8) | m[2];
					if (us > 0) s.tempos.push_back ({q, 6e7 / us});
				} else if (type == 0x58 && n >= 2 && m[1] <= 6)
					s.sigs.push_back ({q, m[0], 1 << m[1]});
				else if (type == 0x2f) break;
				continue;
			}
			if (b == 0xf0 || b == 0xf7) { t.skip (t.var ()); continue; }
			int d1;
			if (b & 0x80) { status = b; d1 = t.u8 (); }
			else { if (!status) break; d1 = b; }
			int hi = status & 0xf0, ch = status & 15;
			if (hi == 0xf0) { status = 0; continue; }
			int d2 = (hi == 0xc0 || hi == 0xd0) ? 0 : t.u8 ();
			if (!t.ok) break;
			d1 &= 127; d2 &= 127;
			if (hi == 0x90 && d2) evs.push_back ({q, 2, ch, d1, d2});
			else if (hi == 0x80 || hi == 0x90) evs.push_back ({q, 0, ch, d1, 0});
			else if (hi == 0xb0 && d1 == 64) evs.push_back ({q, 1, ch, 0, d2});
		}
		finishNotes (evs, (double)tick / tpq, s.notes);
	}
	// GM-Schlagzeug (Kanal 10) ignorieren, ausser es gibt nichts anderes
	bool melodic = std::any_of (s.notes.begin (), s.notes.end (), [] (auto& n) { return n.ch != 9; });
	if (melodic)
		s.notes.erase (std::remove_if (s.notes.begin (), s.notes.end (),
		                               [] (auto& n) { return n.ch == 9; }), s.notes.end ());
	if (s.notes.empty () || s.end () > 40000) return false; // 10000 Takte: offensichtlich defekt
	s.normalize ();
	s.name = out.name;
	out = std::move (s);
	return true;
}

namespace {
void putBe (Bytes& b, uint32_t v, int n) { while (n--) b.push_back ((uint8_t)(v >> (8 * n))); }
void putVar (Bytes& b, uint32_t v)
{
	uint8_t tmp[5]; int n = 0;
	do { tmp[n++] = v & 0x7f; v >>= 7; } while (v);
	while (n--) b.push_back ((uint8_t)(tmp[n] | (n ? 0x80 : 0)));
}
} // namespace

Bytes writeMidi (const Song& src, const std::vector<OutNote>& notes,
                 const std::vector<OutText>& texts, const std::string& trackName, bool extras)
{
	const int ppq = 960;
	struct E { uint32_t t; int prio; Bytes d; };
	std::vector<E> ev;
	auto tk = [&] (double q) { return (uint32_t)std::llround (std::max (0.0, q) * ppq); };
	auto meta = [&] (double pos, int prio, int type, const Bytes& d) {
		E e {tk (pos), prio, {0xff, (uint8_t)type}};
		putVar (e.d, (uint32_t)d.size ());
		e.d.insert (e.d.end (), d.begin (), d.end ());
		ev.push_back (std::move (e));
	};
	auto str = [] (const std::string& s) { return Bytes (s.begin (), s.end ()); };
	meta (0, 0, 0x03, str (trackName));
	if (extras) for (auto& s : src.sigs) {
		int l = 0; while ((1 << l) < s.den) ++l;
		meta (s.pos, 1, 0x58, {(uint8_t)s.num, (uint8_t)l, 24, 8});
	}
	if (extras) for (auto& t : src.tempos) {
		uint32_t us = (uint32_t)std::llround (6e7 / std::clamp (t.bpm, 4.0, 1000.0));
		Bytes d; putBe (d, us, 3);
		meta (t.pos, 1, 0x51, d);
	}
	if (extras) for (auto& t : texts) meta (t.pos, 3, 0x01, str (t.text));
	for (auto& n : notes) {
		uint32_t a = tk (n.on), b = std::max (tk (n.off), a + 1);
		ev.push_back ({a, 4, {0x90, (uint8_t)n.pitch, (uint8_t)n.vel}});
		ev.push_back ({b, 2, {0x80, (uint8_t)n.pitch, 0}});
	}
	std::stable_sort (ev.begin (), ev.end (), [] (const E& a, const E& b) {
		return a.t != b.t ? a.t < b.t : a.prio < b.prio;
	});
	Bytes trk;
	uint32_t last = 0;
	for (auto& e : ev) {
		putVar (trk, e.t - last);
		last = e.t;
		trk.insert (trk.end (), e.d.begin (), e.d.end ());
	}
	putVar (trk, 0);
	trk.insert (trk.end (), {0xff, 0x2f, 0});
	Bytes out {'M', 'T', 'h', 'd'};
	// Format 1: Cubase loest die Datei nicht auf, es bleibt bei einer Spur.
	// Format 0: Cubase trennt beim Import die Zusatzdaten ab und legt dafuer die SysEx-Spur an.
	putBe (out, 6, 4); putBe (out, extras ? 0 : 1, 2); putBe (out, 1, 2);
	putBe (out, ppq, 2);
	out.insert (out.end (), {'M', 'T', 'r', 'k'});
	putBe (out, (uint32_t)trk.size (), 4);
	out.insert (out.end (), trk.begin (), trk.end ());
	return out;
}

namespace {
template <class T> void put (Bytes& b, T v)
{
	uint8_t t[sizeof (T)]; memcpy (t, &v, sizeof (T)); b.insert (b.end (), t, t + sizeof (T));
}
template <class T> bool get (const uint8_t*& p, const uint8_t* e, T& v)
{
	if ((size_t)(e - p) < sizeof (T)) return false;
	memcpy (&v, p, sizeof (T)); p += sizeof (T); return true;
}
} // namespace

void serializeSong (const Song& s, Bytes& o)
{
	put<uint32_t> (o, (uint32_t)s.name.size ());
	o.insert (o.end (), s.name.begin (), s.name.end ());
	put<uint32_t> (o, (uint32_t)s.notes.size ());
	for (auto& n : s.notes) {
		put (o, n.on); put (o, n.off);
		put<uint8_t> (o, (uint8_t)n.pitch); put<uint8_t> (o, (uint8_t)n.vel); put<uint8_t> (o, (uint8_t)n.ch);
	}
	put<uint32_t> (o, (uint32_t)s.sigs.size ());
	for (auto& t : s.sigs) { put (o, t.pos); put<int32_t> (o, t.num); put<int32_t> (o, t.den); }
	put<uint32_t> (o, (uint32_t)s.tempos.size ());
	for (auto& t : s.tempos) { put (o, t.pos); put (o, t.bpm); }
}

bool deserializeSong (const uint8_t*& p, const uint8_t* e, Song& s)
{
	uint32_t n;
	if (!get (p, e, n) || (size_t)(e - p) < n) return false;
	s.name.assign ((const char*)p, n); p += n;
	if (!get (p, e, n) || (size_t)(e - p) / 19 < n) return false;
	s.notes.resize (n);
	for (auto& x : s.notes) {
		uint8_t a = 0, b = 0, c = 0;
		if (!get (p, e, x.on) || !get (p, e, x.off) || !get (p, e, a) || !get (p, e, b) || !get (p, e, c)) return false;
		if (!(x.on >= 0 && x.off > x.on && x.off < 1e6)) return false;
		x.pitch = a & 127; x.vel = b & 127; x.ch = c & 15;
	}
	if (!get (p, e, n) || (size_t)(e - p) / 16 < n) return false;
	s.sigs.resize (n);
	for (auto& t : s.sigs) { int32_t a, b; if (!get (p, e, t.pos) || !get (p, e, a) || !get (p, e, b)) return false; t.num = a; t.den = b; }
	if (!get (p, e, n) || (size_t)(e - p) / 16 < n) return false;
	s.tempos.resize (n);
	for (auto& t : s.tempos) if (!get (p, e, t.pos) || !get (p, e, t.bpm)) return false;
	s.normalize ();
	return true;
}

} // namespace akf
