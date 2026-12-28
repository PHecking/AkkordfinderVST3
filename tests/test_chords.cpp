// Testet Parser, Erkennung und Export ohne DAW.
#include "../src/chords.h"
#include <cstdio>
#include <cstring>
#include <chrono>
using namespace akf;
int fails = 0, total = 0;
void add (Song& s, double on, double len, std::initializer_list<int> ps, int vel = 90) { for (int p : ps) s.notes.push_back ({on, on + len, p, vel, 0}); }
std::string run (Song s, int depth, int grid = kQuarter, int bass = 1)
{
	s.normalize ();
	Settings st; st.depth = depth; st.grid = grid; st.bass = bass;
	// immer ueber den MIDI-Umweg, damit auch Parser/Writer geprueft werden
	std::vector<OutNote> o; for (auto& n : s.notes) o.push_back ({n.on, n.off, n.pitch, n.vel});
	Bytes b = writeMidi (s, o, {}, "x", true); Song p; if (!parseMidi (b.data (), b.size (), p)) return "PARSE!";
	auto a = analyze (p, st); std::string r;
	for (auto& c : a.chords) { char t[64]; snprintf (t, 64, "%s%s@%g", r.empty () ? "" : " ", c.name.c_str (), c.on); r += t; }
	return r;
}
void eq (const char* what, const std::string& got, const std::string& want)
{ ++total; bool ok = got == want; if (!ok) ++fails; printf ("%s %-28s %s\n", ok ? "ok  " : "FAIL", what, got.c_str ()); if (!ok) printf ("     erwartet                    %s\n", want.c_str ()); }
int main ()
{
	setvbuf (stdout, nullptr, _IOLBF, 0);
	{ Song s; add (s,0,4,{48,60,64,67}); add (s,4,4,{45,60,64,69}); add (s,8,4,{41,60,65,69}); add (s,12,4,{43,59,62,67});
	  for (int d=0;d<3;++d) eq ("Pop C-Am-F-G", run (s,d), "C@0 Am@4 F@8 G@12"); }
	{ Song s; add (s,0,4,{50,60,65,69}); add (s,4,4,{43,59,65,71}); add (s,8,8,{48,59,64,67});
	  eq ("ii-V-I Grund", run (s,0), "Dm@0 G@4 C@8"); eq ("ii-V-I 7", run (s,1), "Dm7@0 G7@4 Cmaj7@8"); }
	{ Song s; add (s,0,4,{38,53,57,60,64}); add (s,4,4,{43,53,57,59,64}); add (s,8,4,{36,52,55,59,62}); add (s,12,4,{45,55,60,61,64,70});
	  eq ("Jazz Grund", run (s,0).substr (0,14), "Dm@0 G@4 C@8 A");
	  eq ("Jazz ext", run (s,2), "Dm9@0 G13@4 Cmaj9@8 A7(b9,#9)@12"); }
	{ Song s; add (s,0,4,{52,60,67}); add (s,4,4,{41,60,65,69}); add (s,8,4,{47,62,67}); add (s,12,4,{48,60,64,67}); 
	  eq ("Umkehrungen", run (s,1), "C/E@0 F@4 G/H@8 C@12"); eq ("ohne Bass", run (s,1,kQuarter,0), "C@0 F@4 G@8 C@12"); }
	{ Song s; int ch[4][3]={{48,52,55},{45,48,52},{41,45,48},{43,47,50}}; for (int b=0;b<4;++b) for (int i=0;i<8;++i) { int o[4]={0,2,1,2}; add (s,b*4+i*.5,.5,{ch[b][o[i%4]]}); }
	  eq ("Alberti", run (s,1), "C@0 Am@4 F@8 G@12"); }
	{ Song s; int ch[4][4]={{48,55,60,64},{43,50,59,62},{45,52,57,60},{41,48,57,60}}; for (int b=0;b<8;++b) for (int i=0;i<8;++i) { int o[8]={0,1,2,3,2,1,2,3}; add (s,b*4+i*.5,.45,{ch[b%4][o[i]]}); }
	  eq ("Zerlegt", run (s,1), "C@0 G@4 Am@8 F@12 C@16 G@20 Am@24 F@28"); }
	{ Song s; add (s,0,2,{48,60,64,67}); add (s,2,2,{45,60,64,69}); add (s,4,2,{50,57,62,65}); add (s,6,2,{43,59,62,67}); 
	  int m[]={76,74,72,76,77,76,74,71}; for(int i=0;i<8;++i) add (s,i,1,{m[i]},100);
	  eq ("Halbtakt+Melodie", run (s,1), "C@0 Am@2 Dm@4 G@6"); }
	{ Song s; add (s,0,2,{43,60,62,67}); add (s,2,2,{43,59,62,67}); add (s,4,4,{48,60,64,67});
	  eq ("sus", run (s,1), "Gsus4@0 G@2 C@4"); eq ("sus Grund", run (s,0), "G@0 C@4"); }
	{ Song s; add (s,0,4,{45,57,60,64}); add (s,4,4,{40,56,59,64}); add (s,8,4,{44,56,59,62,65}); add (s,12,4,{45,57,60,64});
	  eq ("Moll+dim7", run (s,1), "Am@0 E@4 Gisdim7@8 Am@12"); }
	{ Song s; add (s,0,4,{46,62,65,70}); add (s,4,4,{51,63,67,70}); add (s,8,4,{41,60,65,69}); add (s,12,4,{46,62,65,70});
	  eq ("B-Tonart", run (s,1), "B@0 Es@4 F@8 B@12"); }
	{ Song s; s.sigs={{0,3,4}}; for (int b=0;b<4;++b){ int r[4]={48,41,43,48}; int t[4][2]={{64,67},{69,72},{65,71},{64,67}}; add (s,b*3,1,{r[b]}); add (s,b*3+1,1,{t[b][0],t[b][1]}); add (s,b*3+2,1,{t[b][0],t[b][1]}); }
	  eq ("Walzer", run (s,1), "C@0 F@3 G7@6 C@9"); }
	{ Song s; s.sigs={{0,6,8}}; int r[4][3]={{45,52,60},{41,48,57},{48,55,64},{43,50,59}}; for(int b=0;b<4;++b) for(int i=0;i<6;++i){int o[6]={0,1,2,2,2,1}; add(s,b*3+i*.5,.5,{r[b][o[i]]});}
	  eq ("6/8", run (s,1), "Am@0 F@3 C@6 G@9"); }
	{ Song s; add (s,8,4,{48,60,64,67}); add (s,20,4,{41,57,60,65}); eq ("Pausen", run (s,1), "C@8 F@20"); }
	{ Song s; add (s,0,3.5,{48,60,64,67}); add (s,3.5,4.5,{41,60,65,69}); eq ("Vorgezogen 1/4", run (s,1), "C@0 F@4"); eq ("Vorgezogen 1/8", run (s,1,kEighth), "C@0 F@3.5"); }
	{ Song s; add (s,0,4,{40,47,52}); add (s,4,4,{45,52,57}); eq ("Powerchords", run (s,1), "E5@0 A5@4"); }
	{ Song s; for (int b=0;b<4;++b){int r[4]={48,45,41,43}; int t[4][3]={{60,64,67},{60,64,69},{60,65,69},{59,62,67}}; for(int k=0;k<4;++k) add(s,b*4+k,.2,{r[b],t[b][0],t[b][1],t[b][2]}); } eq ("Staccato", run (s,1), "C@0 Am@4 F@8 G@12"); }
	{ Song s; int bl[16]={36,40,43,45, 41,45,48,47, 43,47,50,53, 36,43,40,36}; for(int i=0;i<16;++i) add(s,i,1,{bl[i]}); add(s,0,4,{60,64,67}); add(s,4,4,{60,65,69}); add(s,8,4,{59,62,65}); add(s,12,4,{60,64,67});
	  eq ("Walking Bass", run (s,1), "C@0 F@4 G7@8 C@12"); }
	{ Song s; add (s,0,4,{48,60,62,64,67}); add (s,4,4,{45,57,59,60,64}); eq ("add9", run (s,2), "Cadd9@0 Am(add9)@4"); eq ("add9 Grund", run (s,0), "C@0 Am@4"); }
	{ Song s; add (s,0,2,{48,60,64,67}); add (s,2,2,{40,56,59,62}); add (s,4,4,{45,57,60,64}); eq ("Zwischendominante", run (s,1), "C@0 E7@2 Am@4"); }
	{ Song s; add (s,0,4,{48,58,62,65,67}); add (s,4,4,{41,57,60,64,67}); eq ("sus9/maj9", run (s,2), "C9sus4@0 Fmaj9@4"); }
	{ Song s; add (s,0,2,{48,60,64,67}); add (s,2,2,{47,60,64,67}); add (s,4,4,{45,60,64,69}); eq ("Basslinie", run (s,0), "C@0 Am@4"); }
	{ Song s; int m[]={60,64,67,64, 65,69,72,69, 67,71,74,71, 72,67,64,60}; for(int i=0;i<16;++i) add(s,i,1,{m[i]}); eq ("Nur Melodie", run (s,0), "C@0 F@4 G@8 C@12"); }
	{ Song s; for(int b=0;b<8;++b){ add(s,b*4,4,{57,60,64}); add(s,b*4,4,{b%2?41:45}); } eq ("Am / Fmaj7 Pad", run (s,1), "Am@0 Fmaj7@4 Am@8 Fmaj7@12 Am@16 Fmaj7@20 Am@24 Fmaj7@28"); }
	{ Song s; add (s,0,4,{38,53,57,60,64}); add (s,4,4,{43,53,57,59,64}); add (s,8,4,{36,52,55,59,62}); int m[]={77,81,76,72,79,77,81,76,83,76,79,74}; for(int i=0;i<12;++i) add(s,i,1,{m[i]});
	  eq ("G13 mit Melodie", run (s,2), "Dm9@0 G13@4 Cmaj9@8"); s.normalize (); eq ("Tonart", analyze (s,Settings{}).keyName, "C"); }
	{ Song s; add (s,0,4,{45,57,60,64}); add (s,4,4,{41,57,60,65}); add (s,8,4,{40,56,59,64}); add (s,12,4,{45,57,60,64}); s.normalize (); eq ("Tonart Moll", analyze (s,Settings{}).keyName, "Am"); }
	{ Song s; add (s,0,4,{42,58,61,66}); add (s,4,4,{39,58,63,66}); add (s,8,4,{35,59,63,66}); add (s,12,4,{37,56,61,65}); eq ("Kreuztonart", run (s,0), "Fis@0 Dism@4 H@8 Cis@12"); }
	{ Song s; add (s,0,4,{47,59,62,65,69}); add (s,4,4,{40,56,59,62,64}); add (s,8,4,{45,57,60,64}); add (s,12,4,{46,58,62,65,69}); eq ("Deutsch H/B", run (s,1), "Hm7b5@0 E7@4 Am@8 Bmaj7@12"); }
	{ Song s; s.tempos={{0,97}}; add (s,0,4,{48,60,64,67}); add (s,4,4,{41,60,65,69}); s.normalize (); Settings st; std::string got;
	  for (int ex=0;ex<2;++ex) { st.extras=ex; Bytes b=chordsToMidi (s, analyze (s,st), st); std::string m; for (size_t i=22;i+1<b.size();++i) if (b[i]==0xff) { char h[8]; snprintf (h,8,"%02x ",b[i+1]); m+=h; } Song q; got += std::to_string (b[9]) + ": " + m + (parseMidi (b.data(),b.size(),q) && q.notes.size()==8 ? "| " : "FEHLT "); }
	  eq ("Meta-Events ohne/mit", got, "1: 03 2f | 1: 03 58 51 01 01 2f | "); }
	{ Song s; add (s,0,4,{49,61,65,68}); add (s,4,4,{51,58,63,67}); add (s,8,4,{54,58,61,66}); add (s,12,4,{48,56,60,63}); add (s,16,4,{46,58,62,65}); s.normalize (); std::string g;
	  for (int n=1;n<3;++n) { Settings st; st.names=n; for (auto& c : analyze (s,st).chords) g += c.name + " "; g += "| "; } eq ("es / is", g, "Des Es Ges As/C B | Cis Dis Fis Gis/C Ais | ");
	  std::string e; for (int i=0;i<12;++i) e += noteName (i,0,1,false) + noteName (i,0,2,false) + " "; eq ("englisch", e, "CC DbC# DD EbD# EE FF GbF# GG AbG# AA BbA# BB "); eq ("englisch nach Tonart", chordName (11,3,"",4,0,false) + " " + chordName (10,2,"",10,0,false) + " " + chordName (8,11,"m",3,0,false), "B/D# Bb/D Abm/Cb");
	  std::string a; for (int i=0;i<12;++i) a += noteName (i,0,1) + noteName (i,0,2) + " "; eq ("alle Namen", a, "CC DesCis DD EsDis EE FF GesFis GG AsGis AA BAis HH "); eq ("nach Tonart", chordName (8,11,"m",11,0) + " " + chordName (8,11,"m",3,0) + " " + chordName (1,5,"",11,0), "Gism/H Asm/Ces Cis/Eis"); }
	// Pedal, Schlagzeug, Running Status
	{ Bytes b={'M','T','h','d',0,0,0,6,0,1,0,1,0,96,'M','T','r','k',0,0,0,0}; Bytes t={0,0xb0,64,127, 0,0x90,48,90, 24,48,0, 0,64,90, 24,64,0, 0,67,90, 24,67,0, 0,0x99,36,100, 0x82,0x50,0xb0,64,0, 0,0xff,0x2f,0}; b[21]=(uint8_t)t.size(); b.insert(b.end(),t.begin(),t.end()); Song s; bool ok=parseMidi(b.data(),b.size(),s); Settings st; auto a=analyze(s,st);
	  eq ("Pedal/Running", ok && a.chords.size()==1 && s.notes.size()==3 && s.notes[0].off>4 ? a.chords[0].name : "?", "C"); }
	// Fuzz: kaputte Dateien duerfen nicht abstuerzen
	{ Song s; add (s,0,4,{48,60,64,67}); std::vector<OutNote> o; for(auto&n:s.notes)o.push_back({n.on,n.off,n.pitch,n.vel}); s.normalize(); Bytes g=writeMidi(s,o,{{0,"C"}},"x",true); unsigned r=1; for(int i=0;i<30000;++i){ Bytes b=g; for(int k=0;k<3;++k){ r=r*1103515245u+12345u; b[(r>>16)%b.size()]=(uint8_t)(r>>8);} b.resize(b.size()-(r>>20)%8); Song q; if(parseMidi(b.data(),b.size(),q) && q.end()<100) analyze(q,Settings{}); } eq("Fuzz","ueberlebt","ueberlebt"); 
	  Bytes z; serializeSong(s,z); const uint8_t*p=z.data(); Song q; bool ok=deserializeSong(p,p+z.size(),q)&&q.notes.size()==4&&q.name==s.name; eq("Zustand",ok?"ok":"?","ok"); 
	  for(size_t n=0;n<z.size();++n){ Bytes c(z.begin(),z.begin()+(long)n); const uint8_t*p2=c.data(); Song q2; if(deserializeSong(p2,p2+n,q2)) ++fails; } }
	{ Song s; for(int b=0;b<400;++b){int r=(b*5)%12; for(int k=0;k<8;++k) add(s,b*4+k*.5,.5,{36+r,60+r,64+r,67+r,72+(r+k*2)%12});} auto t0=std::chrono::steady_clock::now(); s.normalize(); Settings st; st.grid=kEighth; auto a=analyze(s,st); printf("400 Takte im 1/8-Raster: %.0f ms, %zu Akkorde\n", std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t0).count(), a.chords.size()); }
	printf ("%d/%d bestanden\n", total - fails, total); return fails != 0;
}
