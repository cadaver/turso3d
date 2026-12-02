// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstddef>
#include <mutex>
#include <new>
#include <vector>

struct AllocatorBlock;
struct AllocatorNode;

static const size_t DEFAULT_ALLOCATOR_INITIAL_CAPACITY = 16;

/// %Allocator block, chains free nodes and next allocator blocks.
struct AllocatorBlock
{
    size_t nodeSize;
    size_t capacity;
    AllocatorNode* free;
    AllocatorBlock* next;
    // Nodes follow
};

/// %Allocator node, contains a next pointer when unallocated, or an object instance.
struct AllocatorNode
{
    AllocatorNode* next;
    // Data overlaps; next pointer is not used on allocated nodes
};

/// Create a block allocator for nodes of the given size.
AllocatorBlock* AllocatorInitialize(size_t nodeSize, size_t initialCapacity = DEFAULT_ALLOCATOR_INITIAL_CAPACITY);
/// Free all blocks of an allocator. Objects that are still allocated are not destructed.
void AllocatorUninitialize(AllocatorBlock* allocator);
/// Return a free node, allocating a new block that grows total capacity by 50% if necessary. Does not construct an object.
void* AllocatorGet(AllocatorBlock* allocator);
/// Return a node to the free list. Does not destruct an object.
void AllocatorFree(AllocatorBlock* allocator, void* node);

/// Base class for fixed-size block allocators.
class AllocatorBase
{
public:
    AllocatorBase() :
        allocator(nullptr)
    {
    }

    virtual ~AllocatorBase()
    {
        Reset();
    }

    virtual void Reserve(size_t capacity) = 0;
    
    void Reset()
    {
        AllocatorUninitialize(allocator);
        allocator = nullptr;
    }

    virtual void* AllocateUntyped() = 0;
    virtual void FreeUntyped(void* object) = 0;

protected:
    AllocatorBlock* allocator;
};

/// Template allocator class for allocating and instantiating objects of specific type.
template <class T> class Allocator : public AllocatorBase
{
public:
    Allocator(size_t capacity = DEFAULT_ALLOCATOR_INITIAL_CAPACITY) :
        AllocatorBase()
    {
        if (capacity)
            Reserve(capacity);
    }
    
    void Reserve(size_t capacity) override
    {
        if (!allocator)
            allocator = AllocatorInitialize(sizeof(T), capacity);
    }

    void* AllocateUntyped() override
    {
        if (!allocator)
            allocator = AllocatorInitialize(sizeof(T));
        T* newObject = static_cast<T*>(AllocatorGet(allocator));
        new(newObject) T();
        
        return newObject;
    }
    
    void FreeUntyped(void* object) override
    {
        static_cast<T*>(object)->~T();
        AllocatorFree(allocator, object);
    }

    T* Allocate() { return static_cast<T*>(AllocateUntyped()); }
    void Free(T* object) { return FreeUntyped(object); }
};

/// Threadsafe version of allocator, where allocations and frees are protected by mutex.
template <class T> class ThreadSafeAllocator : public AllocatorBase
{
public:
    ThreadSafeAllocator(size_t capacity = DEFAULT_ALLOCATOR_INITIAL_CAPACITY) :
        AllocatorBase()
    {
        if (capacity)
            Reserve(capacity);
    }

    void Reserve(size_t capacity) override
    {
        std::lock_guard<std::mutex> lock(allocatorMutex);
        if (!allocator)
            allocator = AllocatorInitialize(sizeof(T), capacity);
    }

    void* AllocateUntyped() override
    {
        T* newObject;

        {
            std::lock_guard<std::mutex> lock(allocatorMutex);
            if (!allocator)
                allocator = AllocatorInitialize(sizeof(T));

            newObject = static_cast<T*>(AllocatorGet(allocator));
        }

        new(newObject) T();
        return newObject;
    }

    void FreeUntyped(void* object) override
    {
        static_cast<T*>(object)->~T();

        {
            std::lock_guard<std::mutex> lock(allocatorMutex);
            AllocatorFree(allocator, object);
        }
    }

    T* Allocate() { return static_cast<T*>(AllocateUntyped()); }
    void Free(T* object) { return FreeUntyped(object); }

private:
    std::mutex allocatorMutex;
};
