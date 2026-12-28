#include "edits.h"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace akf {
namespace { constexpr double kEps = 1e-6; }

const std::vector<ChordType>& chordTypes ()
{
	static const std::vector<ChordType> t = {
		{"Dur", "", {0, 4, 7}}, {"m", "m", {0, 3, 7}}, {"dim", "dim", {0, 3, 6}}, {"aug", "aug", {0, 4, 8}},
		{"sus2", "sus2", {0, 2, 7}}, {"sus4", "sus4", {0, 5, 7}}, {"5", "5", {0, 7}}, {"6", "6", {0, 4, 7, 9}},
		{"m6", "m6", {0, 3, 7, 9}}, {"add9", "add9", {0, 4, 7, 14}}, {"m(add9)", "m(add9)", {0, 3, 7, 14}},

		{"7", "7", {0, 4, 7, 10}}, {"maj7", "maj7", {0, 4, 7, 11}}, {"m7", "m7", {0, 3, 7, 10}}, {"m7b5", "m7b5", {0, 3, 6, 10}},
		{"dim7", "dim7", {0, 3, 6, 9}}, {"m(maj7)", "m(maj7)", {0, 3, 7, 11}}, {"7sus4", "7sus4", {0, 5, 7, 10}},
		{"7#5", "7#5", {0, 4, 8, 10}}, {"7(#11)", "7(#11)", {0, 4, 7, 10, 18}}, {"maj7(#11)", "maj7(#11)", {0, 4, 7, 11, 18}},
		{"6/9", "6/9", {0, 4, 7, 9, 14}},

		{"9", "9", {0, 4, 7, 10, 14}}, {"maj9", "maj9", {0, 4, 7, 11, 14}}, {"m9", "m9", {0, 3, 7, 10, 14}}, {"9sus4", "9sus4", {0, 5, 7, 10, 14}},
		{"m11", "m11", {0, 3, 7, 10, 14, 17}}, {"13", "13", {0, 4, 7, 10, 14, 21}}, {"maj13", "maj13", {0, 4, 7, 11, 14, 21}},
		{"m13", "m13", {0, 3, 7, 10, 14, 21}}, {"7(b9)", "7(b9)", {0, 4, 7, 10, 13}}, {"7(#9)", "7(#9)", {0, 4, 7, 10, 15}},
		{"7(b13)", "7(b13)", {0, 4, 7, 10, 20}},
	};
	return t;
}

Edit editFrom (const Chord& c)
{
	Edit e;
	e.on = c.on; e.off = c.off; e.root = c.root; e.bass = c.ownBass; e.tones = c.tones; e.suffix = c.suffix;
	return e;
}

void cutEdits (std::vector<Edit>& v, double a, double b)
{
	std::vector<Edit> out;
	for (auto& e : v) {
		if (e.off <= a + kEps || e.on >= b - kEps) { out.push_back (e); continue; }
		if (e.on < a - kEps) { Edit l = e; l.off = a; out.push_back (l); }
		if (e.off > b + kEps) { Edit r = e; r.on = b; out.push_back (r); }
	}
	v = std::move (out);
}

void paintEdit (std::vector<Edit>& v, const Edit& e)
{
	if (e.off - e.on < kEps) return;
	cutEdits (v, e.on, e.off);
	v.insert (std::upper_bound (v.begin (), v.end (), e.on, [] (double q, const Edit& x) { return q < x.on; }), e);
}

Analysis applyEdits (const Analysis& base, const std::vector<Edit>& v, const Settings& set)
{
	if (v.empty () || base.bars.empty ()) return base;
	Analysis A = base;
	A.chords.clear ();
	// automatische Akkorde ausserhalb der bearbeiteten Bereiche
	for (auto& c : base.chords) {
		double a = c.on;
		for (auto& e : v) {
			if (e.off <= a + kEps) continue;
			if (e.on >= c.off - kEps) break;
			if (e.on > a + kEps) { Chord p = c; p.on = a; p.off = e.on; A.chords.push_back (std::move (p)); }
			a = std::max (a, e.off);
		}
		if (c.off > a + kEps) { Chord p = c; p.on = a; A.chords.push_back (std::move (p)); }
	}
	const int majTonic = base.keyMinor ? (base.keyRoot + 3) % 12 : base.keyRoot;
	for (auto& e : v) {
		if (e.none) continue;
		Chord c;
		c.on = e.on; c.off = std::min (e.off, base.bars.back ());
		if (c.off - c.on < kEps) continue;
		c.root = e.root; c.ownBass = e.bass; c.bass = set.bass ? e.bass : e.root;
		c.tones = e.tones; c.suffix = e.suffix; c.edited = true;
		c.name = chordName (c.root, c.bass, c.suffix, majTonic, set.names, set.german != 0);
		A.chords.push_back (std::move (c));
	}
	std::stable_sort (A.chords.begin (), A.chords.end (), [] (const Chord& x, const Chord& y) { return x.on < y.on; });
	return A;
}

void serializeEdits (const std::vector<Edit>& v, Bytes& o)
{
	auto raw = [&] (const void* p, size_t n) { auto* b = static_cast<const uint8_t*> (p); o.insert (o.end (), b, b + n); };
	uint32_t n = (uint32_t)v.size ();
	raw (&n, 4);
	for (auto& e : v) {
		raw (&e.on, 8); raw (&e.off, 8);
		o.push_back (e.none); o.push_back ((uint8_t)e.root); o.push_back ((uint8_t)e.bass);
		o.push_back ((uint8_t)e.suffix.size ()); raw (e.suffix.data (), (uint8_t)e.suffix.size ());
		o.push_back ((uint8_t)e.tones.size ()); for (int t : e.tones) o.push_back ((uint8_t)t);
	}
}

bool deserializeEdits (const uint8_t*& p, const uint8_t* end, std::vector<Edit>& v)
{
	auto left = [&] { return (size_t)(end - p); };
	uint32_t n = 0;
	if (left () < 4) return false;
	memcpy (&n, p, 4); p += 4;
	if (n > left () / 21) return false;
	double last = 0;
	for (uint32_t i = 0; i < n; ++i) {
		Edit e;
		if (left () < 20) return false;
		memcpy (&e.on, p, 8); memcpy (&e.off, p + 8, 8);
		e.none = p[16] != 0; e.root = p[17]; e.bass = p[18];
		size_t k = p[19]; p += 20;
		if (!(e.on >= last - 1e-3 && e.off > e.on && e.off < 1e6) || e.root > 11 || e.bass > 11 || left () < k + 1) return false;
		last = e.off;
		e.suffix.assign ((const char*)p, k); p += k;
		for (char c : e.suffix) if (c < 32 || c > 126) return false;
		k = *p++;
		if (k > 12 || left () < k) return false;
		for (size_t j = 0; j < k; ++j) { if (p[j] > 24) return false; e.tones.push_back (p[j]); }
		p += k;
		v.push_back (std::move (e));
	}
	return true;
}

} // namespace akf
