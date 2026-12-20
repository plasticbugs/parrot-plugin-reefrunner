// models.h -- Reef Runner's solids, built from boxes, prisms and diamonds
// at the start (models.c). Model units are 1/16 m.
#pragma once
#include "render.h"

enum { MD_SKIFF, MD_JELLY, MD_CRAB, MD_BOAT, MD_ROCK_S, MD_ROCK_M, MD_ROCK_L, MD_ARCH, MD_ISLAND,
       MD_RING, MD_GRING, MD_PICK, MD_DREDGER, MD_ARM, MD_HATCH, MD_N };
extern model_t models[MD_N];
void models_init(void);
