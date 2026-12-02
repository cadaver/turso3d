// For conditions of distribution and use, see copyright notice in License.txt

#include "Allocator.h"
#include "RefPtr.h"

static Allocator<WeakRefCount> weakRefCountAllocator;

void WeakRefCount::AddRef()
{
    ++weakRefs;
}

void WeakRefCount::ReleaseRef()
{
    --weakRefs;
    if (!ptr && weakRefs == 0)
        weakRefCountAllocator.Free(this);
}

WeakRefCounted::WeakRefCounted() :
    refCount(nullptr)
{
}

WeakRefCounted::~WeakRefCounted()
{
    if (refCount)
    {
        // If weak refs remain, mark the object expired; the last weak ref will free the refcount
        if (refCount->weakRefs == 0)
            weakRefCountAllocator.Free(refCount);
        else
            refCount->ptr = nullptr;
    }
}

WeakRefCount* WeakRefCounted::RefCount()
{
    if (!refCount)
    {
        refCount = weakRefCountAllocator.Allocate();
        refCount->ptr = this;
        refCount->weakRefs = 0;
    }

    return refCount;
}
