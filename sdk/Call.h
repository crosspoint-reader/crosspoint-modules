#pragma once

// The part of the runtime that Book.cpp and audio/Audio.cpp share: what a module's function table is built from.

#include "Runtime.h"

namespace cpm {

extern const CpmHost* host;

// Runs the constructors. False when the firmware speaks another version of the interface.
bool start(const CpmHost* hostApi);

// Runs `call` so that fail() and abort() end it with an error. A failed call can leave the module's state half
// updated, so every later call returns CPM_DAMAGED. Guarded calls may nest: a decoder can wait inside one.
CpmStatus guard(CpmStatus (*call)(void* context), void* context);

template <typename Call>
CpmStatus guarded(Call&& call) {
  return guard([](void* context) { return (*static_cast<Call*>(context))(); }, &call);
}

void releaseEverything();

}  // namespace cpm
