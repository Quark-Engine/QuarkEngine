#ifndef __SHARED_MODEL_CACHE_H__
#define __SHARED_MODEL_CACHE_H__

#include "QuarkCore/QuarkCore.hpp"

class CModelAsset;

class CSharedModelCache
{
public:
    static bool Acquire(const CModelAsset& asset, int segments, Model& model);
    static void Release(Model& model);
    static void MakeUnique(Model& model);
};

#endif // __SHARED_MODEL_CACHE_H__
