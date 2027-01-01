// Plattformunabhaengige Oberflaeche: zeichnet ueber Canvas, liefert Aktionen an die Plattform.
#pragma once
#include "model.h"
#include <functional>

namespace akf {

struct Rect { double x, y, w, h; bool has (double px, double py) const { return px >= x && py >= y && px < x + w && py < y + h; } };

// Umriss aus M(oveTo), L(ineTo), C(urveTo, drei Punkte) und Z (schliessen), gefuellt nach der Nonzero-Regel
struct Outline { std::string ops; std::vector<std::pair<double, double>> pts; };

struct Canvas {
	double pixel = 1;                          // Bildpunkte je Einheit
	virtual ~Canvas () = default;
	virtual void fill (Rect r, uint32_t rgba, double radius = 0) = 0;
	virtual void stroke (Rect r, uint32_t rgba, double radius, double width, bool dashed = false) = 0;
	virtual void line (double x0, double y0, double x1, double y1, uint32_t rgba, double width) = 0;
	virtual void circle (double cx, double cy, double r, uint32_t rgba) = 0;
	virtual void fillOutline (const Outline& o, uint32_t rgba) = 0;
	// Verlauf von der linken oberen zur rechten unteren Ecke
	virtual void gradient (Rect r, uint32_t from, uint32_t to, double radius = 0) = 0;
	// Unveraenderliche Ebene in Fenstergroesse. Die Plattform darf sie als Bild aufheben, solange key gleich bleibt.
	virtual void layer (double w, double h, const std::string& key, const std::function<void (Canvas&)>& paint) { (void)w; (void)h; (void)key; paint (*this); }
	virtual void text (const std::string& s, double x, double y, double size, bool bold, uint32_t rgba) = 0; // x,y = oben links
	virtual double textWidth (const std::string& s, double size, bool bold) = 0;
	// Schriftzug in Academico Bold, auf allen Systemen gleich (font.cpp)
	void title (const std::string& s, double x, double y, double size, uint32_t rgba);
	static double titleWidth (const std::string& s, double size);
	virtual void pushClip (Rect r) = 0;
	virtual void popClip () = 0;
};

enum class Action { None, OpenFile, SaveFile, BeginDrag, Changed, SaveSettings, LoadSettings, OpenUpdates };

class Ui {
public:
	static constexpr int kW = 840, kH = 470;          // Entwurfsgroesse (100 %)
	static constexpr int kMinW = 630, kMinH = 353, kMaxW = 3360, kMaxH = 1880;
	static constexpr int kFps = 60;                    // so oft ruft die Plattform tick() auf
	std::function<double ()> clock;                    // Sekunden, fuer Tests austauschbar
	explicit Ui (Model& m) : m_ (m) { setSize (kW, kH); }
	// Skaliert alles gleichmaessig; ueberzaehlige Breite/Hoehe bekommt die Notenansicht.
	// draw() und Mausmethoden rechnen in logischen Einheiten (Pixel / scale()).
	void setSize (double w, double h);
	double scale () const { return scale_; }
	static void clampSize (int& w, int& h);
	Rect gripRect () const { return {w_ - 16, h_ - 16, 16, 16}; }
	void draw (Canvas& c);
	Action mouseDown (double x, double y);
	Action mouseDragged (double x, double y);  // BeginDrag, sobald aus der Zugflaeche gezogen wird
	Action mouseUp (double x, double y);
	bool wheel (double dx, double dy);
	// Pfeiltasten: Fokus zum vorigen (-1) / naechsten (+1) Akkord. true = Taste verbraucht.
	// Aenderungen muessen dabei nicht gesichert werden, jeder Klick im Editor gilt sofort.
	bool moveFocus (int dir);
	bool editing () const { return sel_ >= 0; }
	bool magnify (double x, double y, double amount); // Pinch: amount > 0 vergroessert, Punkt unter dem Zeiger bleibt stehen
	bool resetZoom (double x, double y);
	bool tick ();                              // true = neu zeichnen
	void setDropHover (bool h) { hover_ = h; }
	void setMessage (const char* de, const char* en) { msg_[0] = de; msg_[1] = en; msgTicks_ = 5 * kFps; }
	const char* tr (const char* de, const char* en) const { return set_.lang ? en : de; }
	void clearMessage () { msgTicks_ = 0; }
	Rect dragRect () const;
	bool overBorder () const { return hoverQ_ >= 0; }  // Zeiger ueber einer ziehbaren Akkordgrenze
	bool mouseMoved (double x, double y);              // true = neu zeichnen
	bool hasSong () const { return !song_.notes.empty () && !ana_.bars.empty (); }
	bool hasChords () const { return !ana_.chords.empty (); }
private:
	struct Seg { const char* label; std::vector<const char*> items; int Settings::*field; Rect r; };
	std::vector<Seg> segs () const;
	void drawBackdrop (Canvas& c);             // Hintergrund und Felder mit Farbverlauf
	void drawSettings (Canvas& c);
	Rect swatch (int i) const;
	Rect langRect (int i) const { return {main_.x + main_.w - 16 - 180 + i * 90., main_.y + 6, 90, 23}; }
	Rect germanRect (int i) const { return {main_.x + 574 + i * 105., main_.y + 117, 105, 24}; }
	Rect extrasRect () const { return {main_.x + 146, main_.y + 146, 400, 24}; }
	Rect namesRect (int i) const { return {main_.x + 146 + i * 140., main_.y + 117, 140, 24}; }
	Rect fileButton (int i) const;
	Rect updateRect () const { return {main_.x + main_.w - 16 - 150, main_.y + 177, 150, 28}; }
	// --- Akkorde bearbeiten ---
	enum class Ed { Root, Type, Bass, Split, Join, Remove, Auto, Undo, Done };
	struct EdBtn { Ed what; int val; Rect r; std::string label; bool on, enabled; };
	static constexpr double kKeys = 46;        // Klaviatur links neben der Notenansicht
	Rect tl () const { return {main_.x + 8 + kKeys, main_.y + 4, main_.w - 16 - kKeys, main_.h - 8}; }
	Rect lane () const { return {tl ().x, main_.y + main_.h - 50, tl ().w, 40}; }
	Rect editor () const { return {main_.x + 8, main_.y + main_.h - 56 - 158, main_.w - 16, 158}; }
	std::vector<EdBtn> editorButtons () const;
	void drawEditor (Canvas& c);
	Action editorClick (double x, double y);
	// Grundzoom: passt das Stueck fast hinein, wird es ganz gezeigt, sonst 26 Punkte je Viertel
	static double baseZoom (double fit) { return fit >= 22 ? fit : 26; }
	double qAt (double x) const { return (x - tl ().x + scroll_) / ppq (tl ().w); }
	int chordAt (double q) const;
	int selected () const { return sel_ < 0 ? -1 : chordAt (sel_); }
	int borderAt (double x, double y) const;   // Index in borders_-Reihenfolge: 2*i linker, 2*i+1 rechter Rand
	void beginBorder (int b);
	bool moveBorder (double q);
	void clickLane (double x);
	double hoverQ_ = -1;                       // Zeitpunkt der Grenze unter dem Zeiger
	double sel_ = -1;                          // Zeitpunkt im gewaehlten Akkord, -1 = Editor zu
	struct Border { bool l = false, r = false, moved = false, selR = false; Chord L, R; double t = 0, at = 0, lo = 0, hi = 0; std::vector<Edit> base; } bd_;

	void sync ();
	void drawTimeline (Canvas& c, Rect r);
	double ppq (double width) const;
	double playQ () const { return pos_ - song_.origin; }  // Playhead relativ zum Stueck
	bool playInSong () const { return m_.hostValid && !ana_.bars.empty () && playQ () >= 0 && playQ () < ana_.bars.back (); }
	bool playVisible () const;
	double playX () const { return playQ () * ppq (tl ().w) - scroll_; }
	void drawKeys (Canvas& c, double top, double nh, int lo, int hi, bool sounding);
	void stepBar ();
	double repeat_ = 0;                        // naechste Wiederholung bei gehaltener Taste
	double now () const;
	void updateClock ();
	void userScrolled ();
	bool trackPlayhead ();
	// Zeile unter der Export-Flaeche, auf Hoehe der untersten Einstellung
	Rect outRect () const { return {drag_.x, drag_.y + 114, 116, 28}; }
	Rect originRect () const { return {drag_.x + 124, drag_.y + 114, 116, 28}; }
	Model& m_;
	double w_ = kW, h_ = kH, scale_ = 1;
	Rect main_, open_, clear_, setR_, drag_, save_;
	bool showSettings_ = false;
	Song song_; Analysis ana_; Settings set_;
	int ver_ = -1;
	double scroll_ = 0, zoom_ = 1;
	double lastPos_ = -1e9, drawnX_ = -1e9; bool lastPlay_ = false, follow_ = true;
	bool engaged_ = false, hold_ = false;      // Playhead steht in der Mitte / wartet nach Scrollen von Hand
	double ease_ = 0;                          // Restabstand zur Mitte, klingt weich ab
	double pos_ = 0, clkT_ = 0, clkRaw_ = 0, clkRawT_ = 0; bool clkPlay_ = false; // geglaettete Projektposition
	bool hover_ = false;
	const char* msg_[2] = {"", ""}; int msgTicks_ = 0;
	enum class Press { None, Drag, Panel, Open, Save, Clear, Settings, BarDown, BarUp, Default, SaveSet, LoadSet, Updates, Lane, Border } press_ = Press::None;
	double px_ = 0, py_ = 0;
};

} // namespace akf
