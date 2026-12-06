#ifndef QUARK_ENGINE_EXPORT_H
#define QUARK_ENGINE_EXPORT_H

#if defined(_WIN32) && defined(QUARKENGINE_RUNTIME_BUILD)
#define QUARK_ENGINE_API __declspec(dllexport)
#elif defined(_WIN32) && defined(QUARKENGINE_RUNTIME_USE)
#define QUARK_ENGINE_API __declspec(dllimport)
#elif defined(__GNUC__) && defined(QUARKENGINE_RUNTIME_BUILD)
#define QUARK_ENGINE_API __attribute__((visibility("default")))
#else
#define QUARK_ENGINE_API
#endif

#endif // QUARK_ENGINE_EXPORT_H

