// src/skills/skill_index.cpp — YOU IMPLEMENT. Spec §6.3.

#include "skills/skill_index.h"
#include "util/min_heap.h"
#include "util/text.h"

#include <unordered_map>
#include <vector>

void SkillIndex::add(std::size_t doc_id, std::string_view text) {
    // Use unique_tokens so repeated words in one document only record doc_id once.
    for (const std::string& token : unique_tokens(text)) {
        postings_[token].push_back(doc_id);
    }
}

const std::vector<std::size_t>* SkillIndex::postings(std::string_view word) const {
    // Convert string_view to std::string for C++17 lookup without inserting a new key.
    const auto it = postings_.find(std::string(word));
    if (it == postings_.end()) {
        return nullptr;
    }
    return &it->second;
}

std::size_t SkillIndex::word_count() const noexcept {
    // Each key in postings_ is one distinct indexed word.
    return postings_.size();
}

std::vector<std::size_t> SkillIndex::search(std::string_view query, std::size_t k) const {
    if (k == 0) {
        return {};
    }

    // Count matching unique query words per document using posting lists.
    std::unordered_map<std::size_t, std::size_t> scores;
    for (const std::string& token : unique_tokens(query)) {
        const auto it = postings_.find(token);
        if (it == postings_.end()) {
            continue;
        }
        for (std::size_t doc_id : it->second) {
            ++scores[doc_id];
        }
    }

    if (scores.empty()) {
        return {};
    }

    struct DocScore {
        std::size_t score;
        std::size_t doc_id;
    };

    std::vector<DocScore> candidates;
    candidates.reserve(scores.size());
    for (const auto& entry : scores) {
        candidates.push_back(DocScore{entry.second, entry.first});
    }

    // Lower score or larger doc_id is worse so top_k keeps higher scores and smaller doc_ids.
    auto worse = [](const DocScore& a, const DocScore& b) {
        if (a.score != b.score) {
            return a.score < b.score;
        }
        return a.doc_id > b.doc_id;
    };

    const std::vector<DocScore> ranked = top_k(candidates, k, worse);

    std::vector<std::size_t> result;
    result.reserve(ranked.size());
    for (const DocScore& item : ranked) {
        result.push_back(item.doc_id);
    }
    return result;
}