// Export macro for AstroCore.
//
// In Unreal modular (editor) builds, UBT defines ASTROCORE_API as DLLEXPORT or
// DLLIMPORT. Those come from Unreal's platform headers, which AstroCore never
// includes, so define them here with the exact tokens Unreal uses
// (Windows/WindowsPlatform.h); an identical later redefinition is harmless.
// The standalone test build defines neither, so ASTROCORE_API expands to nothing.
#pragma once

#if defined(_WIN32)
#ifndef DLLEXPORT
#define DLLEXPORT __declspec(dllexport)
#endif
#ifndef DLLIMPORT
#define DLLIMPORT __declspec(dllimport)
#endif
#endif

#ifndef ASTROCORE_API
#define ASTROCORE_API
#endif
