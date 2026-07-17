#ifndef ORBITS_BACKEND_H
#define ORBITS_BACKEND_H

#include "Renderer.h"

// Defined by exactly one backend translation unit (MetalRenderer.mm or GLRenderer.cpp).
Renderer* makeRenderer();

#endif
