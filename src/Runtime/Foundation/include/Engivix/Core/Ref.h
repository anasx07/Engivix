#pragma once
#include <utility>
#include <memory>
#include "RefCounted.h"

namespace Engivix {

    struct AdoptRefTag {};

    template<typename T>
    class WeakRef;

    template<typename T>
    class Ref {
        template<typename U>
        friend class Ref;
    public:
        Ref() noexcept : m_Ptr(nullptr) {}
        Ref(T* ptr) : m_Ptr(ptr) {
            if (m_Ptr) {
                m_Ptr->Reference();
            }
        }

        Ref(T* ptr, AdoptRefTag) : m_Ptr(ptr) {}

        Ref(const Ref<T>& other) : m_Ptr(other.m_Ptr) {
            if (m_Ptr) {
                m_Ptr->Reference();
            }
        }

        Ref(Ref<T>&& other) noexcept : m_Ptr(other.m_Ptr) {
            other.m_Ptr = nullptr;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref(const Ref<U>& other) : m_Ptr(other.GetPtr()) {
            if (m_Ptr) {
                m_Ptr->Reference();
            }
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref(Ref<U>&& other) noexcept : m_Ptr(other.m_Ptr) {
            other.m_Ptr = nullptr;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref(const std::shared_ptr<U>&) = delete;

        ~Ref() {
            Reset();
        }

        Ref<T>& operator=(T* ptr) {
            if (m_Ptr == ptr) return *this;
            if (ptr) {
                ptr->Reference();
            }
            Reset();
            m_Ptr = ptr;
            return *this;
        }

        Ref<T>& operator=(const Ref<T>& other) {
            return operator=(other.m_Ptr);
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref<T>& operator=(const Ref<U>& other) {
            return operator=(other.GetPtr());
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref<T>& operator=(const std::shared_ptr<U>&) = delete;

        Ref<T>& operator=(Ref<T>&& other) noexcept {
            if (this != &other) {
                T* oldPtr = std::exchange(m_Ptr, other.m_Ptr);
                other.m_Ptr = nullptr;
                if (oldPtr && oldPtr->Unreference()) {
                    delete oldPtr;
                }
            }
            return *this;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        Ref<T>& operator=(Ref<U>&& other) noexcept {
            T* oldPtr = std::exchange(m_Ptr, other.m_Ptr);
            other.m_Ptr = nullptr;
            if (oldPtr && oldPtr->Unreference()) {
                delete oldPtr;
            }
            return *this;
        }

        void Reset() noexcept {
            if (T* oldPtr = std::exchange(m_Ptr, nullptr); oldPtr != nullptr) {
                if (oldPtr->Unreference()) {
                    delete oldPtr;
                }
            }
        }

        void reset() noexcept { Reset(); }

        [[nodiscard]] T* GetPtr() const noexcept { return m_Ptr; }
        [[nodiscard]] T* get() const noexcept { return GetPtr(); }
        T* operator->() const noexcept { return m_Ptr; }
        T& operator*() const noexcept { return *m_Ptr; }

        [[nodiscard]] explicit operator bool() const noexcept { return m_Ptr != nullptr; }
        [[nodiscard]] bool IsValid() const noexcept { return m_Ptr != nullptr; }

        bool operator==(const Ref<T>& other) const { return m_Ptr == other.m_Ptr; }
        bool operator!=(const Ref<T>& other) const { return m_Ptr != other.m_Ptr; }
        bool operator<(const Ref<T>& other) const { return m_Ptr < other.m_Ptr; }

        template<typename U>
        bool operator==(const Ref<U>& other) const { return m_Ptr == other.GetPtr(); }
        template<typename U>
        bool operator!=(const Ref<U>& other) const { return m_Ptr != other.GetPtr(); }

        template<typename U>
        bool operator==(U* other) const { return m_Ptr == other; }
        template<typename U>
        bool operator!=(U* other) const { return m_Ptr != other; }

        bool operator==(std::nullptr_t) const { return m_Ptr == nullptr; }
        bool operator!=(std::nullptr_t) const { return m_Ptr != nullptr; }

        template<typename U>
        Ref<U> As() const {
            if (!m_Ptr) return nullptr;
            try {
                return Ref<U>(dynamic_cast<U*>(m_Ptr));
            } catch (...) {
                return nullptr;
            }
        }

        template<typename U>
        static Ref<T> Cast(const Ref<U>& other) {
            if (!other) return nullptr;
            try {
                return Ref<T>(dynamic_cast<T*>(other.GetPtr()));
            } catch (...) {
                return nullptr;
            }
        }

    private:
        T* m_Ptr = nullptr;
    };

    template<typename T>
    class WeakRef {
    public:
        WeakRef() : m_Block(nullptr) {}
        WeakRef(std::nullptr_t) : m_Block(nullptr) {}

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        WeakRef(U* ptr) {
            if (ptr) {
                m_Block = ptr->GetWeakBlock();
                m_Block->WeakCount.fetch_add(1, std::memory_order_relaxed);
            } else {
                m_Block = nullptr;
            }
        }

        WeakRef(const Ref<T>& ref) {
            if (ref) {
                m_Block = ref.GetPtr()->GetWeakBlock();
                m_Block->WeakCount.fetch_add(1, std::memory_order_relaxed);
            } else {
                m_Block = nullptr;
            }
        }

        WeakRef(const WeakRef<T>& other) : m_Block(other.m_Block) {
            if (m_Block) {
                m_Block->WeakCount.fetch_add(1, std::memory_order_relaxed);
            }
        }

        WeakRef(WeakRef<T>&& other) noexcept : m_Block(other.m_Block) {
            other.m_Block = nullptr;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        WeakRef(const WeakRef<U>& other) : m_Block(other.GetBlock()) {
            if (m_Block) {
                m_Block->WeakCount.fetch_add(1, std::memory_order_relaxed);
            }
        }

        ~WeakRef() {
            Reset();
        }

        WeakRef<T>& operator=(const Ref<T>& ref) {
            WeakRefBlock* newBlock = ref ? ref.GetPtr()->GetWeakBlock() : nullptr;
            if (newBlock) {
                newBlock->WeakCount.fetch_add(1, std::memory_order_relaxed);
            }
            Reset();
            m_Block = newBlock;
            return *this;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        WeakRef<T>& operator=(U* ptr) {
            WeakRefBlock* newBlock = ptr ? ptr->GetWeakBlock() : nullptr;
            if (newBlock) {
                newBlock->WeakCount.fetch_add(1, std::memory_order_relaxed);
            }
            Reset();
            m_Block = newBlock;
            return *this;
        }

        WeakRef<T>& operator=(const WeakRef<T>& other) {
            if (this != &other) {
                WeakRefBlock* newBlock = other.m_Block;
                if (newBlock) {
                    newBlock->WeakCount.fetch_add(1, std::memory_order_relaxed);
                }
                Reset();
                m_Block = newBlock;
            }
            return *this;
        }

        template<typename U>
        requires std::is_convertible_v<U*, T*>
        WeakRef<T>& operator=(const WeakRef<U>& other) {
            WeakRefBlock* newBlock = other.GetBlock();
            if (newBlock) {
                newBlock->WeakCount.fetch_add(1, std::memory_order_relaxed);
            }
            Reset();
            m_Block = newBlock;
            return *this;
        }

        WeakRef<T>& operator=(WeakRef<T>&& other) noexcept {
            if (this != &other) {
                Reset();
                m_Block = other.m_Block;
                other.m_Block = nullptr;
            }
            return *this;
        }

        void Reset() {
            if (m_Block) {
                if (m_Block->WeakCount.fetch_sub(1, std::memory_order_acq_rel) == 1) {
                    delete m_Block;
                }
                m_Block = nullptr;
            }
        }

        void reset() { Reset(); }

        Ref<T> Lock() const {
            if (m_Block) {
                std::lock_guard<std::mutex> lock(m_Block->Mutex);
                RefCounted* target = m_Block->Target.load(std::memory_order_acquire);
                if (target) {
                    T* ptr = static_cast<T*>(target);
                    if (ptr->TryReference()) {
                        return Ref<T>(ptr, AdoptRefTag{});
                    }
                }
            }
            return Ref<T>();
        }

        Ref<T> lock() const { return Lock(); }

        bool IsExpired() const {
            if (!m_Block) return true;
            return m_Block->Target.load(std::memory_order_acquire) == nullptr;
        }

        bool expired() const { return IsExpired(); }

        WeakRefBlock* GetBlock() const { return m_Block; }

    private:
        WeakRefBlock* m_Block = nullptr;
    };

    // Helper to create intrusive Ref-counted objects (like std::make_shared)
    template<typename T, typename... Args>
    Ref<T> CreateRef(Args&&... args) {
        return Ref<T>(new T(std::forward<Args>(args)...));
    }

    // Intrusive casting helpers
    template<typename T, typename U>
    Ref<T> dynamic_pointer_cast(const Ref<U>& other) {
        if (!other) return nullptr;
        try {
            return Ref<T>(dynamic_cast<T*>(other.GetPtr()));
        } catch (...) {
            return nullptr;
        }
    }

    template<typename T, typename U>
    Ref<T> static_pointer_cast(const Ref<U>& other) {
        return Ref<T>(static_cast<T*>(other.GetPtr()));
    }

} // namespace Engivix
