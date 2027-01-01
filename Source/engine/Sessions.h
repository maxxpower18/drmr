#pragma once
#include "Performer.h"

namespace drm::sessions
{
const char* genreName (int genre);
const char* playerName (int genre, int player);
const char* title (const Slot&);
const char* info (const Slot&);
Performance render (const Slot&, int bars, double bpm, int occasion, bool fillOnly);
Lanes preview (const Slot&);
float swing (const Slot&);
}
