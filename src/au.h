// Verbindung zwischen der Audio Unit (au.cpp) und ihrem Fenster (au_view.cpp).
#pragma once
#include "model.h"
#include <AudioToolbox/AudioToolbox.h>
#include <functional>
#include <memory>

namespace akf {

// Private Eigenschaft (ab 64000 frei verfuegbar): liefert einen Zeiger auf AuLink
constexpr AudioUnitPropertyID kAuLinkProperty = 64021;

struct AuLink {
	std::shared_ptr<Model> model;
	std::function<void ()> changed; // im Hauptthread aufrufen; darf die Audio Unit ueberleben
};

// Klasse und Bundle der Cocoa-Oberflaeche; der Aufrufer besitzt beide Referenzen
bool auCocoaView (AudioUnitCocoaViewInfo& out);

} // namespace akf
