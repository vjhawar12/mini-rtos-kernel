#ifndef NODE_H
#define NODE_H

#include "kernel_fault.h"

/*
intrusive doubly linked list nodes
1. A detached node always points to itself
2. A node cannot belong to more than one list simultaneously
3. Sentinel nodes cannot be removed
4. Intrusive nodes cannot be copied or moved (that would change their memory address but the neighbouring nodes don't see that change)
*/
template<typename OwnerT>
class node_t {
private:
    node_t* next = nullptr;
    node_t* prev = nullptr;
    OwnerT* owner = nullptr;

    // no copying or moving
    node_t(const node_t& other) = delete;
    node_t(node_t&& other) = delete;
    node_t& operator=(const node_t& other) = delete;
    node_t& operator=(node_t&& other) = delete;

public:
    // no args constructor for sentinel node creation
    node_t() : next(this), prev(this), owner(nullptr) {}

    // constructor for both idle and user tasks
    node_t(OwnerT* owner) {
        this->owner = owner;
        this->next = this;
        this->prev = this;
    }

    bool is_sentinel() const noexcept {
        return this->owner == nullptr;
    }

    bool is_detached() const noexcept {
        return this->next == this && this->prev == this && this->owner != nullptr;
    }

    bool is_empty() const noexcept {
        return (next == this) && (prev == this);
    }

    node_t* get_next() const noexcept {
        return next;
    }

    node_t* get_prev() const noexcept {
        return prev;
    }

    OwnerT* get_owner() const noexcept {
        return owner;
    }

    [[nodiscard]] kernel_fault_t unlink() noexcept {
        if (!this->is_sentinel() && !this->is_detached()) {
            this->prev->next = this->next;
            this->next->prev = this->prev;
            // explicitly pointing next/prev to itself to avoid setting them to nullptr
            this->next = this;
            this->prev = this;
            return kernel_fault_t::ALL_OK;
        }
        return kernel_fault_t::INVALID_NODE_UNLINK;
    }

    [[nodiscard]] kernel_fault_t link(node_t* insert_after) noexcept {
        if (
            insert_after != nullptr && this->is_detached()
            && !insert_after->is_detached() && insert_after != this
        ) {
            node_t* next = insert_after->next;
            insert_after->next = this;
            this->next = next;
            this->prev = insert_after;
            next->prev = this;
            return kernel_fault_t::ALL_OK;
        }
        return kernel_fault_t::INVALID_NODE_LINK;
    }

    [[nodiscard]] kernel_fault_t link_before(node_t* insert_before) noexcept {
        if (
            insert_before != nullptr && this->is_detached() 
            && !insert_before->is_detached() && insert_before != this
        ) {
            node_t* prev = insert_before->prev;
            insert_before->prev = this;
            this->prev = prev;
            this->next = insert_before;
            prev->next = this;
            return kernel_fault_t::ALL_OK;
        }
        return kernel_fault_t::INVALID_NODE_LINK;
    }

};

#endif
