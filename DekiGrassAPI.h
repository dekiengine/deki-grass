#pragma once

// Defines only DEKI_GRASS_API. Package headers include this rather than the
// package's entry point.

#ifdef DEKI_EDITOR
#ifdef _WIN32
#ifdef DEKI_GRASS_EXPORTS
#define DEKI_GRASS_API __declspec(dllexport)
#else
#define DEKI_GRASS_API __declspec(dllimport)
#endif
#else
#define DEKI_GRASS_API
#endif
#else
#define DEKI_GRASS_API
#endif
