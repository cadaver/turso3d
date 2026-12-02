// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <atomic>
#include <cassert>

/// Base class for intrusively reference counted objects.
class RefCounted
{
public:
    RefCounted() :
        refs(0)
    {
    }

    virtual ~RefCounted() {}

    void AddRef()
    {
        refs.fetch_add(1);
    }

    /// Release a reference and destroy the object when the count reaches zero.
    virtual void ReleaseRef()
    {
        assert(Refs() > 0);
        if (refs.fetch_sub(1) == 1)
            delete this;
    }

    uint32_t Refs() const { return refs.load(); }

protected:
    std::atomic<uint32_t> refs;
};

/// Reference counting pointer that keeps the object alive.
template <class T> class RefPtr
{
public:
    RefPtr() :
        ptr(nullptr)
    {
    }

    RefPtr(const RefPtr<T>& ptr_) :
        ptr(ptr_.ptr)
    {
        if (ptr)
            ptr->AddRef();
    }

    RefPtr(T* ptr_) :
        ptr(ptr_)
    {
        if (ptr)
            ptr->AddRef();
    } 

    ~RefPtr()
    {
        if (ptr)
            ptr->ReleaseRef();
    }

    RefPtr<T>& operator = (const RefPtr<T>& rhs)
    {
        return *this = rhs.ptr;
    }

    RefPtr<T>& operator = (T* rhs)
    {
        if (ptr == rhs)
            return *this;

        // Add the new ref before releasing the old, in case the new object is owned by the old
        if (rhs)
            rhs->AddRef();

        T* oldPtr = ptr;
        ptr = rhs;
        if (oldPtr)
            oldPtr->ReleaseRef();

        return *this;
    }

    void Reset()
    {
        *this = nullptr;
    }

    T* operator -> () const { assert(ptr); return ptr; }
    T& operator * () const { assert(ptr); return *ptr; }
    operator T& () const { assert(ptr); return *ptr; }
    operator T* () const { return ptr; }

    T* Get() const { return ptr; }
    bool IsNull() const { return ptr == nullptr; }
    uint32_t Refs() const { return ptr ? ptr->Refs() : 0; }

private:
    T* ptr;
};

class WeakRefCounted;

/// Weak ref count structure. Intentionally not atomic; weak refs should only be acquired in the main thread while object creation or destruction is not simultaneously happening.
struct WeakRefCount
{
    void AddRef();
    void ReleaseRef();

    static WeakRefCount* Allocate(WeakRefCounted* object);

    WeakRefCounted* ptr;
    uint32_t weakRefs;
};

/// Base class for weak reference counted objects. Used sparingly for resources and logic components to track existence.
class WeakRefCounted
{
public:
    WeakRefCounted();
    virtual ~WeakRefCounted();

    /// Return the weak ref count structure, allocating it on first use. The structure outlives the object as long as weak pointers to it exist.
    WeakRefCount* RefCount();
    uint32_t WeakRefs() const { return refCount ? refCount->weakRefs : 0; }

private:
    WeakRefCount* refCount;
};

/// Weak pointer. Does not keep the object alive, but can be used to track its existence.
template <class T> class WeakPtr
{
public:
    WeakPtr() :
        refCount(nullptr)
    {
    }

    WeakPtr(const WeakPtr<T>& ptr_) :
        refCount(ptr_.refCount)
    {
        if (refCount)
            refCount->AddRef();
    }

    WeakPtr(T* ptr) :
        refCount(nullptr)
    {
        if (ptr)
        {
            refCount = ptr->RefCount();
            refCount->AddRef();
        }
    }

    ~WeakPtr()
    {
        if (refCount)
            refCount->ReleaseRef();
    }

    WeakPtr<T>& operator = (const WeakPtr<T>& rhs)
    {
        if (this == &rhs)
            return *this;

        if (refCount)
            refCount->ReleaseRef();

        refCount = rhs.refCount;
        if (refCount)
            refCount->AddRef();

        return *this;
    }

    WeakPtr<T>& operator = (T* rhs)
    {
        if (refCount && refCount->ptr == rhs)
            return *this;

        if (refCount)
            refCount->ReleaseRef();

        if (rhs)
        {
            refCount = rhs->RefCount();
            refCount->AddRef();
        }
        else
            refCount = nullptr;

        return *this;
    }

    void Reset()
    {
        *this = nullptr;
    }

    T* operator -> () const { assert(refCount && refCount->ptr); return static_cast<T*>(refCount->ptr); }
    T& operator * () const { assert(refCount && refCount->ptr); return *static_cast<T*>(refCount->ptr); }
    operator T& () const { assert(refCount && refCount->ptr); return *static_cast<T*>(refCount->ptr); }
    operator T* () const { return refCount ? static_cast<T*>(refCount->ptr) : nullptr; }

    /// Return the object, or null if not assigned or the object has been destroyed.
    T* Get() const { return refCount ? static_cast<T*>(refCount->ptr) : nullptr; }
    /// Return whether no object has been assigned. Remains false after the object is destroyed; use IsAlive() to check existence.
    bool IsNull() const { return refCount == nullptr; }
    /// Return whether an object is assigned and still exists.
    bool IsAlive() const { return refCount && refCount->ptr; }
    uint32_t WeakRefs() const { return refCount ? refCount->weakRefs : 0; }

private:
    WeakRefCount* refCount;
};

/// Reference counting array pointer that keeps the array alive. Is not intrusively counted, so be careful to not create several pointers from the same raw array pointer.
template <class T> class RefArrayPtr
{
public:
    RefArrayPtr() :
        ptr(nullptr),
        refCount(nullptr)
    {
    }

    RefArrayPtr(const RefArrayPtr<T>& ptr_) :
        ptr(nullptr),
        refCount(nullptr)
    {
        *this = ptr_;
    }

    explicit RefArrayPtr(T* ptr_) :
        ptr(nullptr),
        refCount(nullptr)
    {
        *this = ptr_;
    }

    ~RefArrayPtr()
    {
        Reset();
    }

    RefArrayPtr<T>& operator = (const RefArrayPtr<T>& rhs)
    {
        if (*this == rhs)
            return *this;

        Reset();
        ptr = rhs.ptr;
        refCount = rhs.refCount;
        if (refCount)
            refCount->fetch_add(1);

        return *this;
    }

    RefArrayPtr<T>& operator = (T* rhs)
    {
        if (Get() == rhs)
            return *this;

        Reset();

        if (rhs)
        {
            ptr = rhs;
            refCount = new std::atomic<uint32_t>();
            refCount->store(1);
        }

        return *this;
    }

    bool operator == (const RefArrayPtr<T>& rhs) const { return ptr == rhs.ptr; }
    bool operator != (const RefArrayPtr<T>& rhs) const { return !(*this == rhs); }
    T* operator -> () const { assert(ptr); return ptr; }
    T& operator * () const { assert(ptr); return *ptr; }
    operator T* () const { return Get(); }

    void Reset()
    {
        if (refCount)
        {
            if (refCount->fetch_sub(1) == 1)
            {
                delete[] ptr;
                delete refCount;
            }
        }

        ptr = nullptr;
        refCount = nullptr;
    }

    T* Get() const { return ptr; }
    uint32_t Refs() const { return refCount ? refCount->load() : 0; }
    bool IsNull() const { return ptr == nullptr; }

private:
    template <class U> RefArrayPtr<T>& operator = (const RefArrayPtr<U>& rhs);

    T* ptr;
    std::atomic<uint32_t>* refCount;
};
