// src/memory/context_builder.cpp — YOU IMPLEMENT. Spec §4.4.

#include "memory/context_builder.h"
#include "util/min_heap.h"

#include <utility>
#include <vector>

ContextPlan select_context(const std::vector<ContextItem>& items,
                           std::size_t budget, std::size_t keep_recent) {
    ContextPlan plan;

    std::size_t total_tokens = 0;
    for (const auto& item : items) {
        total_tokens += item.tokens;
    }

    const std::size_t n = items.size();
    std::vector<bool> keep(n, true);

    // Protect the trailing keep_recent items without underflowing size_t.
    const std::size_t protected_start = (keep_recent >= n) ? 0 : (n - keep_recent);

    if (total_tokens <= budget) {
        plan.keep.reserve(n);
        for (std::size_t i = 0; i < n; ++i) {
            plan.keep.push_back(i);
        }
        plan.total_tokens = total_tokens;
        plan.over_budget = false;
        return plan;
    }

    MinHeap<std::pair<int, std::size_t>> heap;
    for (std::size_t i = 0; i < n; ++i) {
        if (i >= protected_start) {
            continue;
        }
        if (items[i].pinned || items[i].role == Role::System) {
            continue;
        }
        heap.push({drop_rank(items[i].role), i});
    }

    while (total_tokens > budget && !heap.empty()) {
        const auto top = heap.top();
        heap.pop();

        const std::size_t idx = top.second;
        keep[idx] = false;
        total_tokens -= items[idx].tokens;
    }

    for (std::size_t i = 0; i < n; ++i) {
        if (keep[i]) {
            plan.keep.push_back(i);
        }
    }

    plan.total_tokens = total_tokens;
    plan.over_budget = total_tokens > budget;
    return plan;
}