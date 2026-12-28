// Verfahren: Der Song wird in Rasterschritte zerlegt. Eine dynamische Programmierung sucht die
// Aufteilung in Abschnitte und je Abschnitt den Akkord, die zusammen am besten zu den klingenden
// Tonklassen passen; Wechsel auf leichten Zaehlzeiten kosten mehr als auf der Eins. Die Akkordtiefe
// wird erst danach angewandt - die Harmonie bleibt also in allen Tiefen dieselbe.
#include "chords.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace akf {
namespace {

using Prof = std::array<double, 12>;

enum Q { Maj, Min, Dim, Aug, Sus4, Sus2, Five, Dom7, Maj7, Min7, HDim, Dim7, MinMaj, Sus7, Six, Min6, Aug7, kNumQ };

struct Tone { int iv; double miss; };
struct Quality { const char* suffix; double cost; std::vector<Tone> tones; };

const std::vector<Quality>& qualities ()
{
	static const std::vector<Quality> q = {
		{"", 0, {{0, .15}, {4, .10}, {7, .03}}},
		{"m", 0, {{0, .15}, {3, .10}, {7, .03}}},
		{"dim", .06, {{0, .15}, {3, .15}, {6, .15}}},
		{"aug", .10, {{0, .15}, {4, .15}, {8, .15}}},
		{"sus4", .16, {{0, .15}, {5, .20}, {7, .10}}},
		{"sus2", .18, {{0, .15}, {2, .20}, {7, .10}}},
		{"5", .09, {{0, .20}, {7, .20}}},
		{"7", .15, {{0, .15}, {4, .10}, {7, .03}, {10, .20}}},
		{"maj7", .15, {{0, .15}, {4, .12}, {7, .03}, {11, .20}}},
		{"m7", .15, {{0, .15}, {3, .10}, {7, .03}, {10, .20}}},
		{"m7b5", .17, {{0, .15}, {3, .15}, {6, .15}, {10, .20}}},
		{"dim7", .17, {{0, .15}, {3, .15}, {6, .15}, {9, .20}}},
		{"m(maj7)", .22, {{0, .15}, {3, .15}, {7, .05}, {11, .20}}},
		{"7sus4", .24, {{0, .15}, {5, .20}, {7, .05}, {10, .20}}},
		{"6", .20, {{0, .15}, {4, .15}, {7, .08}, {9, .20}}},
		{"m6", .20, {{0, .15}, {3, .15}, {7, .08}, {9, .20}}},
		{"7#5", .25, {{0, .15}, {4, .15}, {8, .20}, {10, .20}}},
	};
	return q;
}

constexpr int kMajScale = 0b101010110101; // Bits 0,2,4,5,7,9,11

bool inScale (int pc, int majTonic) { return kMajScale >> ((pc - majTonic + 12) % 12) & 1; }

// ---- Notennamen ---------------------------------------------------------
const int kLetterPc[7] = {0, 2, 4, 5, 7, 9, 11};
const char kLetters[] = "CDEFGAB";

struct Spelled { int letter; int acc; };

Spelled spellRoot (int pc, int majTonic, bool dimLike)
{
	for (int l = 0; l < 7; ++l) if (kLetterPc[l] == pc) return {l, 0};
	bool flatKey = majTonic == 5 || majTonic == 10 || majTonic == 3 || majTonic == 8 || majTonic == 1;
	bool flat;
	if (inScale (pc, majTonic)) flat = flatKey;
	else {
		int d = (pc - majTonic + 12) % 12;
		flat = d != 6 && !dimLike;
	}
	for (int l = 0; l < 7; ++l)
		if ((kLetterPc[l] + (flat ? 11 : 1)) % 12 == pc) return {l, flat ? -1 : 1};
	return {0, 0};
}
// Deutsch: Cis, Des, Es, As; H = engl. B, B = engl. Bb. Englisch: C#, Db, Eb, Ab, B, Bb
std::string str (Spelled s, bool german)
{
	if (!german) return std::string (1, kLetters[s.letter]) + (s.acc > 0 ? "#" : s.acc < 0 ? "b" : "");
	if (s.letter == 6) return s.acc < 0 ? "B" : s.acc > 0 ? "His" : "H";
	std::string r (1, kLetters[s.letter]);
	if (s.acc > 0) return r + "is";
	if (s.acc < 0) return r + (r == "E" || r == "A" ? "s" : "es");
	return r;
}
Spelled spellFixed (int pc, bool flat)
{
	for (int l = 0; l < 7; ++l) if (kLetterPc[l] == pc) return {l, 0};
	for (int l = 0; l < 7; ++l) if ((kLetterPc[l] + (flat ? 11 : 1)) % 12 == pc) return {l, flat ? -1 : 1};
	return {0, 0};
}
std::string bassName (Spelled root, int iv, int pc, int majTonic, bool german)
{
	static const int step[12] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
	int l = (root.letter + step[iv]) % 7;
	int acc = ((pc - kLetterPc[l]) % 12 + 18) % 12 - 6;
	if (acc < -1 || acc > 1) return str (spellRoot (pc, majTonic, false), german);
	return str ({l, acc}, german);
}

// ---- Tonart -------------------------------------------------------------
struct KeyHint { int root; int third; double len; std::vector<int> pcs; }; // third: 3, 4 oder 0

void findKey (const Prof& p, const std::vector<KeyHint>& hints, int& root, bool& minor)
{
	static const double mj[12] = {6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
	static const double mn[12] = {6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
	double best = -1e9, pm = 0;
	for (double x : p) pm += x / 12;
	for (int m = 0; m < 2; ++m) {
		const double* k = m ? mn : mj;
		double km = 0; for (int i = 0; i < 12; ++i) km += k[i] / 12;
		for (int r = 0; r < 12; ++r) {
			double a = 0, b = 0, c = 0;
			for (int i = 0; i < 12; ++i) {
				double x = p[(size_t)((r + i) % 12)] - pm, y = k[i] - km;
				a += x * y; b += x * x; c += y * y;
			}
			double s = b > 0 ? a / std::sqrt (b * c) : 0;
			if (!hints.empty ()) { // zweiter Durchgang: Akkorde mitentscheiden lassen
				int mt = m ? (r + 3) % 12 : r;
				double all = 0, good = 0;
				for (auto& h : hints) {
					all += h.len;
					bool ok = true;
					for (int pc : h.pcs) ok = ok && (inScale (pc, mt) || (m && h.root == (r + 7) % 12 && pc == (r + 11) % 12));
					if (ok) good += h.len;
				}
				s += .8 * good / all;
				auto isTonic = [&] (const KeyHint& h) { return h.root == r && h.third == (m ? 3 : 4); };
				if (isTonic (hints.front ())) s += .10;
				if (isTonic (hints.back ())) s += .20;
			}
			if (s > best) { best = s; root = r; minor = m; }
		}
	}
}

// ---- Raster -------------------------------------------------------------
struct Unit { double on, off; double changeCost; Prof w {}; Prof bass {}; double sound = 0; int low = 999; };

void buildGrid (const Song& s, int grid, std::vector<Unit>& units, std::vector<double>& bars)
{
	const double end = s.end ();
	double pos = 0;
	size_t si = 0;
	while (pos < end - 1e-6) {
		while (si + 1 < s.sigs.size () && s.sigs[si + 1].pos <= pos + 1e-6) ++si;
		const TimeSig& sg = s.sigs[si];
		double bar = 4.0 * sg.num / sg.den;
		double barEnd = pos + bar;
		if (si + 1 < s.sigs.size ()) barEnd = std::min (barEnd, s.sigs[si + 1].pos);
		bool compound = sg.den >= 8 && sg.num % 3 == 0 && sg.num > 3;
		double beat = compound ? 12.0 / sg.den : 4.0 / sg.den;
		if (sg.den >= 8 && !compound) beat = std::min (bar, 1.0);
		double half = 0; // Halbtakt nur bei gerader Schlagzahl
		int beats = (int)std::lround (bar / beat);
		if (beats >= 2 && beats % 2 == 0) half = bar / 2;
		double step = grid == kBar ? bar : grid == kHalfBar ? (half > 0 ? half : bar)
		            : grid == kQuarter ? beat : (compound ? beat / 3 : beat / 2);
		bars.push_back (pos);
		for (int i = 0;; ++i) {
			double a = pos + i * step, b = std::min (a + step, barEnd), rel = a - pos;
			if (a >= barEnd - 1e-6) break;
			auto on = [&] (double g) { return g > 0 && std::fabs (rel / g - std::round (rel / g)) < 1e-6; };
			Unit u {a, b, i == 0 ? .2 : on (half) ? .35 : on (beat) ? .65 : 1.0};
			units.push_back (u);
		}
		pos = barEnd;
	}
	bars.push_back (pos);
}

void fillUnits (const Song& s, std::vector<Unit>& units)
{
	size_t start = 0;
	for (auto& n : s.notes) {
		while (start < units.size () && units[start].off <= n.on) ++start;
		double reg = n.pitch >= 72 ? .75 : 1.0;
		double g = reg * (.5 + .5 * n.vel / 127.0);
		for (size_t i = start; i < units.size () && units[i].on < n.off; ++i) {
			double d = std::min (n.off, units[i].off) - std::max (n.on, units[i].on);
			// Ueberhaenge (z. B. unsauber gespielte Enden/Anfaenge) nicht werten
			if (d < .06 && d < .5 * (n.off - n.on)) continue;
			// Vorgezogene Toene (Synkopen) gehoeren harmonisch zum naechsten Rasterschritt
			if (n.on > (units[i].on + units[i].off) / 2 - .05 && n.off > units[i].off + .1) d *= .35;
			units[i].w[(size_t)(n.pitch % 12)] += d * g;
			units[i].low = std::min (units[i].low, n.pitch);
		}
	}
	// Bassprofil: tiefster klingender Ton, an 8 Stellen je Rasterschritt
	std::vector<const Note*> act;
	size_t ni = 0;
	for (auto& u : units) {
		for (int k = 0; k < 8; ++k) {
			double t = u.on + (u.off - u.on) * (k + .5) / 8;
			while (ni < s.notes.size () && s.notes[ni].on <= t) act.push_back (&s.notes[ni++]);
			act.erase (std::remove_if (act.begin (), act.end (), [&] (auto* n) { return n->off <= t; }), act.end ());
			if (act.empty ()) continue;
			u.sound += 1.0 / 8;
			int lo = 999;
			for (auto* n : act) lo = std::min (lo, n->pitch);
			double w = act.size () >= 2 || lo < 55 ? 1.0 : .3;
			u.bass[(size_t)(lo % 12)] += w * (u.off - u.on) / 8;
		}
	}
}

struct Seg { size_t a, b; int root, q; };

double fit (const Prof& w, double sum, const Prof& bass, double bassSum, int lowPc, int startPc,
            int root, int qi, int majTonic, int tonic)
{
	const Quality& q = qualities ()[(size_t)qi];
	double in = 0, miss = 0, bassIn = 0, soft = 0;
	bool diat = true;
	for (auto& t : q.tones) {
		size_t pc = (size_t)((root + t.iv) % 12);
		double sh = w[pc] / sum;
		in += sh;
		if (sh < .04) miss += t.miss * (1 - sh / .04);
		if (t.iv) bassIn += bass[pc];
		diat = diat && inScale ((int)pc, majTonic);
	}
	// Beide Terzen zugleich: Dominante mit #9, nicht Moll
	if (q.tones[1].iv == 3 && q.tones[2].iv == 7 && w[(size_t)((root + 4) % 12)] / sum > .08) miss += .10;
	// None und Tredezime sind ueber Septakkorden uebliche Farbtoene und zaehlen weniger dagegen
	if (qi == Dom7 || qi == Maj7 || qi == Min7) {
		soft += w[(size_t)((root + 2) % 12)] / sum;
		if (qi != Min7) soft += w[(size_t)((root + 9) % 12)] / sum;
	}
	double s = in - (1 - in - .35 * soft) - miss - q.cost;
	if (bassSum > 0) s += .12 * bass[(size_t)root] / bassSum + .04 * bassIn / bassSum;
	if (lowPc == root) s += .08;
	if (startPc == root) s += .08;
	if (diat) s += .04 + (root == tonic ? .01 : 0);
	return s;
}

// ---- Akkordtiefe --------------------------------------------------------
bool hasMajThird (int q) { return q == Maj || q == Dom7 || q == Maj7 || q == Six; }

int baseTriad (int q)
{
	switch (q) {
		case Maj: case Dom7: case Maj7: case Six: return Maj;
		case Min: case Min7: case MinMaj: case Min6: return Min;
		case Dim: case HDim: case Dim7: return Dim;
		case Aug: case Aug7: return Aug;
		case Five: return Five;
		default: return -1; // sus: Terz fehlt
	}
}

void applyExtensions (int q, const Prof& w, int root, std::vector<int>& tones, std::string& suffix)
{
	double mean = 0;
	for (auto& t : qualities ()[(size_t)q].tones) mean += w[(size_t)((root + t.iv) % 12)];
	mean /= (double)qualities ()[(size_t)q].tones.size ();
	auto on = [&] (int iv) { return mean > 0 && w[(size_t)((root + iv) % 12)] >= .45 * mean; };

	bool dom = q == Dom7 || q == Aug7;
	bool minor = q == Min || q == Min7 || q == MinMaj || q == Min6 || q == HDim;
	bool maj3 = hasMajThird (q);
	bool sus = q == Sus4 || q == Sus7;
	bool sev = dom || q == Maj7 || q == Min7 || q == MinMaj || q == HDim || q == Sus7;
	if (q == Five || q == Dim || q == Dim7 || q == Aug || q == Sus2) return;

	bool n9 = on (2), n11 = minor && on (5), n13 = sev && q != Aug7 && q != HDim && on (9);
	bool b9 = dom && on (1), s9 = dom && on (3), s11 = maj3 && on (6), b13 = q == Dom7 && on (8);
	std::vector<std::string> alt;
	if (b9) { tones.push_back (13); alt.push_back ("b9"); }
	if (n9) tones.push_back (14);
	if (s9) { tones.push_back (15); alt.push_back ("#9"); }
	if (n11) tones.push_back (17);
	if (s11) { tones.push_back (18); alt.push_back ("#11"); }
	if (b13) { tones.push_back (20); alt.push_back ("b13"); }
	if (n13) tones.push_back (21);

	if (sev) {
		std::string num = n13 ? "13" : n11 ? "11" : n9 ? "9" : "";
		if (!num.empty ()) {
			size_t p = suffix.find ('7');
			if (p != std::string::npos) suffix.replace (p, 1, num);
		}
	} else if (q == Six || q == Min6) {
		if (n9) suffix += "/9";
		if (n11) alt.push_back ("add11");
	} else if (sus) {
		if (n9) alt.push_back ("add9");
	} else {
		if (n9) alt.insert (alt.begin (), "add9");
		if (n11) alt.push_back ("add11");
	}
	if (!alt.empty ()) {
		std::string j;
		for (auto& a : alt) j += (j.empty () ? "" : ",") + a;
		suffix += (alt.size () == 1 && suffix.empty () && j[0] == 'a') ? j : "(" + j + ")";
	}
}

} // namespace

std::string noteName (int pc, int majTonic, int names, bool german)
{
	return str (names == kNamesByKey ? spellRoot (pc, majTonic, false) : spellFixed (pc, names == kNamesFlat), german);
}

std::string chordName (int root, int bass, const std::string& suffix, int majTonic, int names, bool german)
{
	if (names != kNamesByKey) {
		std::string n = noteName (root, majTonic, names, german) + suffix;
		return bass == root ? n : n + "/" + noteName (bass, majTonic, names, german);
	}
	bool dimLike = suffix.compare (0, 3, "dim") == 0 || (suffix[0] == 'm' && suffix.find ("b5") != std::string::npos);
	Spelled r = spellRoot (root, majTonic, dimLike);
	std::string n = str (r, german) + suffix;
	if (bass != root) n += "/" + bassName (r, (bass - root + 12) % 12, bass, majTonic, german);
	return n;
}

Analysis analyze (const Song& song, const Settings& set)
{
	Analysis A;
	if (song.notes.empty ()) return A;
	std::vector<Unit> U;
	buildGrid (song, set.grid, U, A.bars);
	fillUnits (song, U);
	for (auto& u : U) A.grid.push_back (u.on);
	A.grid.push_back (A.bars.back ());
	const size_t N = U.size ();

	Prof total {};
	for (auto& u : U) for (size_t i = 0; i < 12; ++i) total[i] += u.w[i];
	findKey (total, {}, A.keyRoot, A.keyMinor);
	int majTonic = A.keyMinor ? (A.keyRoot + 3) % 12 : A.keyRoot;

	// Pausen ab einem Takt Laenge trennen; kuerzere ueberbrueckt der laufende Akkord
	std::vector<Seg> segs;
	auto silent = [&] (size_t i) { return U[i].low == 999; };
	auto barLenAt = [&] (double t) {
		auto it = std::upper_bound (A.bars.begin (), A.bars.end (), t + 1e-6);
		if (it == A.bars.end () || it == A.bars.begin ()) return 4.0;
		return *it - *(it - 1);
	};
	auto solve = [&] {
	segs.clear ();
	size_t i0 = 0;
	while (i0 < N) {
		while (i0 < N && silent (i0)) ++i0;
		if (i0 >= N) break;
		size_t i1 = i0;
		for (size_t j = i0; j < N;) {
			if (!silent (j)) { i1 = ++j; continue; }
			size_t k = j;
			while (k < N && silent (k)) ++k;
			if (k >= N || U[k - 1].off - U[j].on >= barLenAt (U[j].on) - 1e-6) break;
			j = k;
		}
		// DP ueber [i0, i1)
		const size_t M = i1 - i0;
		std::vector<double> best (M + 1, -1e18);
		std::vector<Seg> from (M + 1);
		best[0] = 0;
		for (size_t a = 0; a < M; ++a) {
			const Unit& ua = U[i0 + a];
			if (a && silent (i0 + a)) continue; // Abschnitte beginnen auf klingenden Schritten
			double maxLen = 2 * barLenAt (ua.on) + 1e-6;
			Prof w {}, bs {};
			double len = 0;
			int low = 999, startPc = ua.low % 12;
			for (size_t b = a; b < M; ++b) {
				const Unit& u = U[i0 + b];
				if ((u.off - ua.on > maxLen || b - a >= 48) && b > a) break;
				for (size_t i = 0; i < 12; ++i) { w[i] += u.w[i]; bs[i] += u.bass[i]; }
				if (!silent (i0 + b)) len += u.off - u.on;
				low = std::min (low, u.low);
				double sum = 0, bsum = 0;
				for (size_t i = 0; i < 12; ++i) { sum += w[i]; bsum += bs[i]; }
				if (sum <= 0) continue;
				double top = -1e18; int tr = 0, tq = 0;
				for (int r = 0; r < 12; ++r) {
					if (w[(size_t)r] / sum < .02) continue; // Grundton muss klingen
					for (int q = 0; q < kNumQ; ++q) {
						double f = fit (w, sum, bs, bsum, low % 12, startPc, r, q, majTonic, A.keyRoot);
						if (f > top) { top = f; tr = r; tq = q; }
					}
				}
				double sc = best[a] + top * len - ua.changeCost;
				if (sc > best[b + 1]) { best[b + 1] = sc; from[b + 1] = {i0 + a, i0 + b + 1, tr, tq}; }
			}
		}
		std::vector<Seg> path;
		for (size_t e = M; e > 0;) { path.push_back (from[e]); e = from[e].a - i0; }
		std::reverse (path.begin (), path.end ());
		segs.insert (segs.end (), path.begin (), path.end ());
		i0 = i1;
	}
	};
	solve ();
	std::vector<KeyHint> hints;
	for (auto& sg : segs) {
		KeyHint h {sg.root, 0, U[sg.b - 1].off - U[sg.a].on, {}};
		for (auto& t : qualities ()[(size_t)sg.q].tones) { h.pcs.push_back ((sg.root + t.iv) % 12); if (t.iv == 3 || t.iv == 4) h.third = t.iv; }
		hints.push_back (h);
	}
	const int before = majTonic, beforeRoot = A.keyRoot;
	findKey (total, hints, A.keyRoot, A.keyMinor);
	majTonic = A.keyMinor ? (A.keyRoot + 3) % 12 : A.keyRoot;
	A.keyName = noteName (A.keyRoot, majTonic, set.names, set.german != 0) + (A.keyMinor ? "m" : "");
	if (majTonic != before || A.keyRoot != beforeRoot) solve ();

	if (set.depth == kTriads) {
		// Sus-Akkorde aufloesen: Terz vom Nachbarn gleichen Grundtons, sonst leitereigen
		std::vector<int> q2 (segs.size ());
		for (size_t i = 0; i < segs.size (); ++i) q2[i] = baseTriad (segs[i].q);
		for (size_t i = 0; i < segs.size (); ++i) {
			if (q2[i] >= 0) continue;
			auto same = [&] (size_t j) { return segs[j].root == segs[i].root && q2[j] >= 0 && q2[j] != Five; };
			if (i + 1 < segs.size () && same (i + 1)) q2[i] = q2[i + 1];
			else if (i && same (i - 1)) q2[i] = q2[i - 1];
			else q2[i] = !inScale ((segs[i].root + 4) % 12, majTonic) && inScale ((segs[i].root + 3) % 12, majTonic) ? Min : Maj;
		}
		for (size_t i = 0; i < segs.size (); ++i) segs[i].q = q2[i];
	}

	auto bassOf = [&] (const Seg& s) {
		Prof b {}; double sum = 0;
		for (size_t i = s.a; i < s.b; ++i) for (size_t k = 0; k < 12; ++k) { b[k] += U[i].bass[k]; sum += U[i].bass[k]; }
		int low = 999;
		for (size_t i = s.a; i < s.b; ++i) low = std::min (low, U[i].low);
		if (low % 12 == s.root || U[s.a].low % 12 == s.root) return s.root; // z. B. gebrochene Akkorde
		size_t m = (size_t)(std::max_element (b.begin (), b.end ()) - b.begin ());
		return sum > 0 && b[m] > .55 * sum && b[(size_t)s.root] < .25 * sum ? (int)m : s.root;
	};
	// Gleiche Nachbarn verschmelzen (Umkehrungswechsel bleiben bei aktivem Bass erhalten)
	std::vector<Seg> merged;
	for (auto& s : segs) {
		if (!merged.empty ()) {
			Seg& m = merged.back ();
			if (m.b == s.a && m.root == s.root && m.q == s.q && (!set.bass || bassOf (m) == bassOf (s))) { m.b = s.b; continue; }
		}
		merged.push_back (s);
	}

	for (size_t i = 0; i < merged.size (); ++i) {
		const Seg& s = merged[i];
		Chord c;
		c.on = U[s.a].on; c.off = U[s.b - 1].off;
		c.root = s.root;
		c.bass = set.bass ? bassOf (s) : s.root;
		const Quality& q = qualities ()[(size_t)s.q];
		for (auto& t : q.tones) c.tones.push_back (t.iv);
		std::string suf = q.suffix;
		if (set.depth == kExtended) {
			Prof w {};
			for (size_t k = s.a; k < s.b; ++k) for (size_t p = 0; p < 12; ++p) w[p] += U[k].w[p];
			applyExtensions (s.q, w, s.root, c.tones, suf);
		}
		std::sort (c.tones.begin (), c.tones.end ());
		c.suffix = suf;
		c.ownBass = c.bass;
		c.name = chordName (c.root, c.bass, suf, majTonic, set.names, set.german != 0);
		// Erweiterungen koennen gleiche Nachbarn erzeugen, die schon gleich hiessen
		if (!A.chords.empty () && A.chords.back ().name == c.name && std::fabs (A.chords.back ().off - c.on) < 1e-6)
			A.chords.back ().off = c.off;
		else A.chords.push_back (std::move (c));
	}
	return A;
}

std::vector<OutNote> voice (const Analysis& a, const Settings& set)
{
	std::vector<OutNote> out;
	std::vector<int> prev;
	for (auto& c : a.chords) {
		std::vector<int> v;
		if (set.voicing == kRootPosition) {
			int base = 48 + c.root;             // C3..B3 (MIDI 48-59)
			for (int t : c.tones) v.push_back (base + t);
		} else {
			// Enge Lage; Umkehrung mit der geringsten Bewegung zum vorigen Akkord
			std::vector<int> pcs;
			for (int t : c.tones) pcs.push_back ((c.root + t) % 12);
			std::sort (pcs.begin (), pcs.end ());
			pcs.erase (std::unique (pcs.begin (), pcs.end ()), pcs.end ());
			double best = 1e18;
			for (size_t rot = 0; rot < pcs.size (); ++rot)
				for (int oct = 48; oct <= 72; oct += 12) {
					std::vector<int> cand;
					int last = oct + pcs[rot];
					cand.push_back (last);
					for (size_t k = 1; k < pcs.size (); ++k) {
						int p = pcs[(rot + k) % pcs.size ()];
						while (p <= last) p += 12;
						cand.push_back (last = p);
					}
					double mean = 0; for (int x : cand) mean += x; mean /= (double)cand.size ();
					double cost = std::fabs (mean - 62) * (prev.empty () ? 1 : .35);
					auto nearest = [] (int x, const std::vector<int>& y) {
						int d = 99; for (int z : y) d = std::min (d, std::abs (x - z)); return d;
					};
					if (!prev.empty ()) {
						for (int x : cand) cost += nearest (x, prev);
						for (int x : prev) cost += nearest (x, cand);
					} else cost += rot ? .5 : 0;
					if (cost < best) { best = cost; v = cand; }
				}
			prev = v;
		}
		for (int p : v) out.push_back ({c.on, c.off, p, 90});
		if (set.bass) out.push_back ({c.on, c.off, 36 + c.bass, 90}); // C2..B2
	}
	return out;
}

Bytes chordsToMidi (const Song& song, const Analysis& a, const Settings& set)
{
	std::vector<OutText> tx;
	for (auto& c : a.chords) tx.push_back ({c.on, c.name});
	return writeMidi (song, voice (a, set), tx, set.lang ? "Chords" : "Akkorde", set.extras != 0);
}

} // namespace akf
