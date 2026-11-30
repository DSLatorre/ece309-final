// src/policy/policy_chain.cpp — YOU IMPLEMENT. Spec §5.3.

#include "policy/policy_chain.h"

#include <optional>
#include <utility>

bool PolicyChain::add(std::unique_ptr<Policy> child) {
    // Reject null pointers and move valid unique_ptr ownership into the chain.
    if (!child) {
        return false;
    }
    children_.push_back(std::move(child));
    return true;
}

std::size_t PolicyChain::size() const noexcept { return children_.size(); }

Decision PolicyChain::evaluate(const CommandRequest& req) {
    // An empty chain has no policies to approve the request, so deny it immediately.
    if (children_.empty()) {
        return Decision::deny("policy chain is empty", name());
    }

    std::optional<Decision> first_ask;

    // Return Deny right away if any policy denies, but keep scanning after Ask
    // in case a later policy returns Deny.
    for (const auto& child : children_) {
        Decision d = child->evaluate(req);
        if (d.kind == Decision::Kind::Deny) {
            return d;
        }
        if (d.kind == Decision::Kind::Ask && !first_ask.has_value()) {
            first_ask = std::move(d);
        }
    }

    if (first_ask.has_value()) {
        return *first_ask;
    }

    return Decision::allow("all policies allowed command", name());
}