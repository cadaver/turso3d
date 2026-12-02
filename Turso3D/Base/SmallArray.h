// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <cstdint>
#include <cstddef>
#include <new>

/// Small array template class that can use either inline or heap storage.
template <class T, uint32_t N> class SmallArray
{
    static_assert(N > 0, "SmallArray inline capacity must be nonzero");

public:
    SmallArray() :
        size(0)
    {
    }

    ~SmallArray()
    {
        Free();
    }

    SmallArray(const SmallArray&) = delete;
    SmallArray& operator = (const SmallArray&) = delete;

    void Resize(uint32_t newSize)
    {
        if (newSize > N)
        {
            // Allocate before freeing so that a throwing allocation leaves the array intact
            T* newPtr = new T[newSize]();
            Free();
            ptr = newPtr;
            size = (uint32_t)newSize;
        }
        else
        {
            Free();
            size = 0;
            T* elements = reinterpret_cast<T*>(storage);
            for (; size < newSize; ++size)
                new(elements + size) T();
        }
    }

    uint32_t Size() const { return size; }
    bool Empty() const { return !size; }

    T& operator[] (size_t idx) { return Data()[idx]; }
    const T& operator[] (size_t idx) const { return Data()[idx]; }

    T* Data() { return size > N ? ptr : reinterpret_cast<T*>(storage); }
    const T* Data() const { return size > N ? ptr : reinterpret_cast<const T*>(storage); }

private:
    void Free()
    {
        if (size > N)
            delete[] ptr;
        else
        {
            T* elements = reinterpret_cast<T*>(storage);
            for (uint32_t i = 0; i < size; ++i)
                (elements + i)->~T();
        }
    }

    // Union guarantees room and alignment for the heap pointer even when the inline storage is smaller than a pointer
    union
    {
        T* ptr;
        alignas(T) uint8_t storage[N * sizeof(T)];
    };

    uint32_t size;
};
