// Export macro for VesselCore (same scheme as Astro/AstroApi.h).
#pragma once

#if defined(_WIN32)
#ifndef DLLEXPORT
#define DLLEXPORT __declspec(dllexport)
#endif
#ifndef DLLIMPORT
#define DLLIMPORT __declspec(dllimport)
#endif
#endif

#ifndef VESSELCORE_API
#define VESSELCORE_API
#endif
