#pragma once

#include <vector>
#include <functional>
#include <algorithm>

namespace Engivix::UI {

// ============================================================================
// Collection change notification types
// ============================================================================
enum class ECollectionChange {
    Add,        // Item added
    Insert,     // Item inserted at index
    Remove,     // Item removed at index
    Replace,    // Item replaced at index
    Move,       // Item moved from one index to another
    Reset       // Collection cleared or bulk replaced
};

struct FCollectionChangeArgs {
    ECollectionChange action;
    int index = -1;
    int count = 1;
    int oldIndex = -1;  // For Move operations
};

// ============================================================================
// TObservableArray<T> - Observable collection with change notifications
// ============================================================================
template<typename T>
class TObservableArray {
public:
    using ChangeCallback = std::function<void(const FCollectionChangeArgs&)>;
    using ItemCallback = std::function<void(const FCollectionChangeArgs&, const T*)>;
    
    TObservableArray() = default;
    
    TObservableArray(std::initializer_list<T> items) : m_items(items) {}
    
    explicit TObservableArray(const std::vector<T>& items) : m_items(items) {}
    
    // ========== Mutations (all notify) ==========
    
    void Add(const T& item) {
        m_items.push_back(item);
        Notify({ECollectionChange::Add, static_cast<int>(m_items.size() - 1)}, &m_items.back());
    }
    
    void Add(T&& item) {
        m_items.push_back(std::move(item));
        Notify({ECollectionChange::Add, static_cast<int>(m_items.size() - 1)}, &m_items.back());
    }
    
    template<typename... Args>
    T& Emplace(Args&&... args) {
        m_items.emplace_back(std::forward<Args>(args)...);
        Notify({ECollectionChange::Add, static_cast<int>(m_items.size() - 1)}, &m_items.back());
        return m_items.back();
    }
    
    void Insert(int index, const T& item) {
        if (index < 0 || index > static_cast<int>(m_items.size())) return;
        m_items.insert(m_items.begin() + index, item);
        Notify({ECollectionChange::Insert, index}, &m_items[index]);
    }
    
    void RemoveAt(int index) {
        if (index < 0 || index >= static_cast<int>(m_items.size())) return;
        m_items.erase(m_items.begin() + index);
        Notify({ECollectionChange::Remove, index}, nullptr);
    }
    
    void Remove(const T& item) {
        auto it = std::find(m_items.begin(), m_items.end(), item);
        if (it != m_items.end()) {
            int index = static_cast<int>(std::distance(m_items.begin(), it));
            m_items.erase(it);
            Notify({ECollectionChange::Remove, index}, nullptr);
        }
    }
    
    template<typename Predicate>
    void RemoveIf(Predicate pred) {
        for (int i = static_cast<int>(m_items.size()) - 1; i >= 0; --i) {
            if (pred(m_items[i])) {
                m_items.erase(m_items.begin() + i);
                Notify({ECollectionChange::Remove, i}, nullptr);
            }
        }
    }
    
    void Replace(int index, const T& item) {
        if (index < 0 || index >= static_cast<int>(m_items.size())) return;
        m_items[index] = item;
        Notify({ECollectionChange::Replace, index}, &m_items[index]);
    }
    
    void Move(int fromIndex, int toIndex) {
        if (fromIndex < 0 || fromIndex >= static_cast<int>(m_items.size())) return;
        if (toIndex < 0 || toIndex >= static_cast<int>(m_items.size())) return;
        if (fromIndex == toIndex) return;
        
        T item = std::move(m_items[fromIndex]);
        m_items.erase(m_items.begin() + fromIndex);
        m_items.insert(m_items.begin() + toIndex, std::move(item));
        
        FCollectionChangeArgs args;
        args.action = ECollectionChange::Move;
        args.index = toIndex;
        args.oldIndex = fromIndex;
        Notify(args, &m_items[toIndex]);
    }
    
    void Clear() {
        if (!m_items.empty()) {
            m_items.clear();
            Notify({ECollectionChange::Reset, -1, 0}, nullptr);
        }
    }
    
    void Reset(const std::vector<T>& newItems) {
        m_items = newItems;
        Notify({ECollectionChange::Reset, -1, static_cast<int>(m_items.size())}, nullptr);
    }
    
    void Reset(std::vector<T>&& newItems) {
        m_items = std::move(newItems);
        Notify({ECollectionChange::Reset, -1, static_cast<int>(m_items.size())}, nullptr);
    }
    
    // ========== Modify in-place ==========
    
    template<typename Func>
    void ModifyAt(int index, Func&& modifier) {
        if (index < 0 || index >= static_cast<int>(m_items.size())) return;
        modifier(m_items[index]);
        Notify({ECollectionChange::Replace, index}, &m_items[index]);
    }
    
    // ========== Read access ==========
    
    const T& operator[](int index) const { return m_items[index]; }
    const T& At(int index) const { return m_items.at(index); }
    
    int Size() const { return static_cast<int>(m_items.size()); }
    bool IsEmpty() const { return m_items.empty(); }
    
    const T& Front() const { return m_items.front(); }
    const T& Back() const { return m_items.back(); }
    
    // ========== Iteration ==========
    
    auto begin() const { return m_items.begin(); }
    auto end() const { return m_items.end(); }
    auto cbegin() const { return m_items.cbegin(); }
    auto cend() const { return m_items.cend(); }
    
    // ========== Search ==========
    
    int IndexOf(const T& item) const {
        auto it = std::find(m_items.begin(), m_items.end(), item);
        if (it != m_items.end()) {
            return static_cast<int>(std::distance(m_items.begin(), it));
        }
        return -1;
    }
    
    template<typename Predicate>
    int FindIndex(Predicate pred) const {
        auto it = std::find_if(m_items.begin(), m_items.end(), pred);
        if (it != m_items.end()) {
            return static_cast<int>(std::distance(m_items.begin(), it));
        }
        return -1;
    }
    
    bool Contains(const T& item) const {
        return IndexOf(item) >= 0;
    }
    
    // ========== Raw access (for binding) ==========
    
    const std::vector<T>& GetItems() const { return m_items; }
    
    // ========== Subscription ==========
    
    size_t Subscribe(ItemCallback callback) {
        size_t id = m_nextId++;
        m_subscribers.push_back({id, std::move(callback)});
        return id;
    }
    
    void Unsubscribe(size_t id) {
        m_subscribers.erase(
            std::remove_if(m_subscribers.begin(), m_subscribers.end(),
                [id](const Subscriber& s) { return s.id == id; }),
            m_subscribers.end()
        );
    }
    
    size_t GetSubscriberCount() const { return m_subscribers.size(); }

private:
    void Notify(const FCollectionChangeArgs& args, const T* item) {
        for (const auto& sub : m_subscribers) {
            sub.callback(args, item);
        }
    }
    
    struct Subscriber {
        size_t id;
        ItemCallback callback;
    };
    
    std::vector<T> m_items;
    std::vector<Subscriber> m_subscribers;
    size_t m_nextId = 0;
};

} // namespace Engivix::UI
