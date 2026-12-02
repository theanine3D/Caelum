/* voice_panel.h - the Voice Chat settings panel shared by the overlay and the launcher (voice_panel.cpp). */
#pragma once
#include <string>

namespace voice_panel {
std::string rml();                     /* the panel's current RML (rebuild while open) */
bool click(const std::string& id);     /* a "vc-" button was clicked; true when handled */
void closed();                         /* the panel was closed (stops the microphone test) */
}
