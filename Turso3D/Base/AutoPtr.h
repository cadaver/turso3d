// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include "Object.h"

#include <cassert>
#include <type_traits>
#include <utility>

/// Pointer that takes ownership of an object and frees it when the pointer goes out of scope. Objects derived from Object are freed through their allocator, others with delete.
template <class T> class AutoPtr
{
public:
    AutoPtr() :
        ptr(nullptr)
    {
    }

    AutoPtr(const AutoPtr<T>& ptr_) :
        ptr(ptr_.ptr)
    {
        const_cast<AutoPtr<T>&>(ptr_).ptr = nullptr;
    }

    AutoPtr(AutoPtr<T>&& ptr_) noexcept :
        ptr(ptr_.ptr)
    {
        ptr_.ptr = nullptr;
    }

    AutoPtr(T* ptr_) :
       ptr(ptr_)
    {
    }

    ~AutoPtr()
    {
        Free(typename std::is_base_of<Object, T>::type());
    }

    /// Transfer ownership from another pointer, which becomes null.
    AutoPtr<T>& operator = (const AutoPtr<T>& rhs)
    {
        return *this = std::move(const_cast<AutoPtr<T>&>(rhs));
    }

    /// Transfer ownership from another pointer, which becomes null.
    AutoPtr<T>& operator = (AutoPtr<T>&& rhs) noexcept
    {
        if (this != &rhs)
        {
            if (ptr != rhs.ptr)
                Free(typename std::is_base_of<Object, T>::type());

            ptr = rhs.ptr;
            rhs.ptr = nullptr;
        }
        return *this;
    }

    AutoPtr<T>& operator = (T* rhs)
    {
        if (ptr != rhs)
            Free(typename std::is_base_of<Object, T>::type());

        ptr = rhs;
        return *this;
    }

    /// Release ownership without freeing and return the object.
    T* Detach()
    {
        T* ret = ptr;
        ptr = nullptr;
        return ret;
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

private:
    void Free(std::true_type)
    {
        T* obj = ptr;
        ptr = nullptr;
        if (obj)
            obj->Free();
    }

    void Free(std::false_type)
    {
        T* obj = ptr;
        ptr = nullptr;
        delete obj;
    }

    T* ptr;
};

/// Pointer that takes ownership of an array and frees it when the pointer goes out of scope.
template <class T> class AutoArrayPtr
{
public:
    AutoArrayPtr() :
        array(nullptr)
    {
    }

    AutoArrayPtr(const AutoArrayPtr<T>& ptr) :
        array(ptr.array)
    {
        const_cast<AutoArrayPtr<T>&>(ptr).array = nullptr;
    }

    AutoArrayPtr(AutoArrayPtr<T>&& ptr) noexcept :
        array(ptr.array)
    {
        ptr.array = nullptr;
    }

    AutoArrayPtr(T* array_) :
       array(array_)
    {
    }

    ~AutoArrayPtr()
    {
        delete[] array;
    }

    /// Transfer ownership from another array pointer, which becomes null.
    AutoArrayPtr<T>& operator = (const AutoArrayPtr<T>& rhs)
    {
        return *this = std::move(const_cast<AutoArrayPtr<T>&>(rhs));
    }

    /// Transfer ownership from another array pointer, which becomes null.
    AutoArrayPtr<T>& operator = (AutoArrayPtr<T>&& rhs) noexcept
    {
        if (this != &rhs)
        {
            if (array != rhs.array)
                delete[] array;

            array = rhs.array;
            rhs.array = nullptr;
        }
        return *this;
    }

    AutoArrayPtr<T>& operator = (T* rhs)
    {
        if (array != rhs)
            delete[] array;

        array = rhs;
        return *this;
    }

    /// Release ownership without freeing and return the array.
    T* Detach()
    {
        T* ret = array;
        array = nullptr;
        return ret;
    }

    void Reset()
    {
        *this = nullptr;
    }

    T* operator -> () const { assert(array); return array; }
    T& operator * () const { assert(array); return *array; }
    // Note: no conversion to T&, as for arithmetic T it would be preferred over T* in boolean context (if (array) ...), testing the first element's value instead of the pointer
    operator T* () const { return array; }

    T* Get() const { return array; }
    bool IsNull() const { return array == nullptr; }

private:
    T* array;
};
