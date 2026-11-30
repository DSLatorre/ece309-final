// src/memory/memory_index.cpp — YOU IMPLEMENT. Spec §4.3.

#include "memory/memory_index.h"
#include <utility>

MemoryIndex::~MemoryIndex() {
    clear();
}

bool MemoryIndex::insert(MemoryRecord rec) {
    // Walk down from root_ (smaller ids left, larger right). Equal id:
    // return false and change nothing. Otherwise attach a new Node where the
    // walk fell off the tree, ++count_, return true.
    if (!root_) {
        root_ = new Node{std::move(rec), nullptr, nullptr};
        ++count_;
        return true;
    }

    Node* curr = root_;
    while (curr) {
        if (rec.id < curr->rec.id) {
            if (!curr->left) {
                curr->left = new Node{std::move(rec), nullptr, nullptr};
                ++count_;
                return true;
            }
            curr = curr->left;
        } else if (rec.id > curr->rec.id) {
            if (!curr->right) {
                curr->right = new Node{std::move(rec), nullptr, nullptr};
                ++count_;
                return true;
            }
            curr = curr->right;
        } else {
            return false;
        }
    }

    return false;
}

const MemoryRecord* MemoryIndex::find(std::uint64_t id) const {
    const Node* curr = root_;
    while (curr != nullptr) {
        if (id == curr->rec.id) {
            return &curr->rec;
        }
        if (id < curr->rec.id) {
            curr = curr->left;
        } else {
            curr = curr->right;
        }
    }

    return nullptr;
}

MemoryIndex::Node* MemoryIndex::remove_node(Node* node, std::uint64_t id, bool& removed) {
    if (!node) {
        return nullptr;
    }

    if (id < node->rec.id) {
        node->left = remove_node(node->left, id, removed);
        return node;
    }
    if (id > node->rec.id) {
        node->right = remove_node(node->right, id, removed);
        return node;
    }

    removed = true;

    if (!node->left) {
        Node* right_child = node->right;
        delete node;
        return right_child;
    }
    if (!node->right) {
        Node* left_child = node->left;
        delete node;
        return left_child;
    }

    // Grab the smallest node in the right subtree so we can swap its record in
    // and clean up its old spot.
    Node* succ_parent = node;
    Node* succ = node->right;
    while (succ->left) {
        succ_parent = succ;
        succ = succ->left;
    }

    node->rec = std::move(succ->rec);

    if (succ_parent == node) {
        succ_parent->right = remove_node(succ, succ->rec.id, removed);
    } else {
        succ_parent->left = remove_node(succ, succ->rec.id, removed);
    }

    return node;
}

bool MemoryIndex::remove(std::uint64_t id) {
    bool removed = false;
    root_ = remove_node(root_, id, removed);
    if (removed) {
        --count_;
    }
    return removed;
}

std::size_t MemoryIndex::size() const noexcept { return count_; }

std::size_t MemoryIndex::height() const {
    return height_of(root_);
}

void MemoryIndex::for_each_in_order(const std::function<void(const MemoryRecord&)>& fn) const {
    in_order(root_, fn);
}

void MemoryIndex::clear() {
    destroy(root_);
    root_ = nullptr;
    count_ = 0;
}

std::size_t MemoryIndex::height_of(const Node* node) const {
    if (!node) {
        return 0;
    }

    const std::size_t left_h = height_of(node->left);
    const std::size_t right_h = height_of(node->right);
    return 1 + (left_h > right_h ? left_h : right_h);
}

void MemoryIndex::in_order(const Node* node, const std::function<void(const MemoryRecord&)>& fn) {
    if (!node) {
        return;
    }

    in_order(node->left, fn);
    fn(node->rec);
    in_order(node->right, fn);
}

void MemoryIndex::destroy(Node* node) {
    if (!node) {
        return;
    }

    destroy(node->left);
    destroy(node->right);
    delete node;
}