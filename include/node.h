#ifndef NODE_H
#define NODE_H

// intrusive doubly linked list nodes
/* 
1. A detached node always points to itself
2. A node cannot belong to more than one list simultaneously
3. Sentinel nodes cannot be removed
4. Intrusive nodes cannot be copied or moved
*/
template<typename OwnerT>
class node_t {
private:
    node_t* next = nullptr;
    node_t* prev = nullptr;
    OwnerT* owner = nullptr;

public:
    // no args constructor for sentinel node creation
    node_t() : next(this), prev(this), owner(nullptr) {}

    // constructor for both idle and user tasks
    node_t(OwnerT* owner) {
        this->owner = owner;
        this->next = this;
        this->prev = this;
    }

    bool is_sentinel() {
        return this->owner == nullptr;
    }

    bool is_empty() {
        return (next == this) && (prev == this);
    }

    node_t* get_next() const {
        return next;
    }

    node_t* get_prev() const {
        return prev;
    }

    OwnerT* get_owner() const {
        return owner;
    }

    node_t* unlink() {
        this->prev->next = this->next;
        this->next->prev = this->prev;
        // explicitly pointing next/prev to itself to avoid setting them to nullptr
        this->next = this->next;
        this->prev = this->prev;
        return this;
    }

    node_t* link(node_t* insert_after) {
        node_t* next = insert_after->next;
        insert_after->next = this;
        this->next = next;
        this->prev = insert_after;
        next->prev = this;
        return this;
    }

    node_t* link_before(node_t* insert_before) {
        node_t* prev = insert_before->prev;
        insert_before->prev = this;
        this->prev = prev;
        this->next = insert_before;
        prev->next = this;
        return this;
    }

};

#endif
