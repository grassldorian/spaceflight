// Export macro for EngineCore (same scheme as Astro/AstroApi.h).
#pragma once

#if defined(_WIN32)
#ifndef DLLEXPORT
#define DLLEXPORT __declspec(dllexport)
#endif
#ifndef DLLIMPORT
#define DLLIMPORT __declspec(dllimport)
#endif
#endif

#ifndef ENGINECORE_API
#define ENGINECORE_API
#endif
