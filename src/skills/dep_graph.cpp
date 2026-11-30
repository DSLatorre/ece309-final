// src/skills/dep_graph.cpp — YOU IMPLEMENT. Spec §6.2.

#include "skills/dep_graph.h"

#include <algorithm>
#include <queue>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

bool DepGraph::add_node(const std::string& name) {
    // Only keys in requires_ count as registered nodes. A name in required_by_
    // can point to a skill that was never added yet.
    if (requires_.find(name) != requires_.end()) {
        return false;
    }
    requires_.emplace(name, std::vector<std::string>{});
    return true;
}

bool DepGraph::add_edge(const std::string& from, const std::string& to) {
    // The source node must exist in requires_, though the target node can be
    // missing or registered later.
    const auto it = requires_.find(from);
    if (it == requires_.end()) {
        return false;
    }

    // Reject duplicate edges in O(deg(from)) so the insertion order stays
    // clean and deterministic for DFS.
    std::vector<std::string>& reqs = it->second;
    for (const std::string& existing : reqs) {
        if (existing == to) {
            return false;
        }
    }

    reqs.push_back(to);
    required_by_[to].push_back(from);
    return true;
}

bool DepGraph::has_node(const std::string& name) const {
    return requires_.find(name) != requires_.end();
}

std::size_t DepGraph::node_count() const noexcept {
    return requires_.size();
}

const std::vector<std::string>& DepGraph::requirements(const std::string& name) const {
    // Return the stored list for known nodes, or a static empty vector for
    // unknown names so the reference stays valid after the call returns.
    const auto it = requires_.find(name);
    if (it == requires_.end()) {
        static const std::vector<std::string> kNone;
        return kNone;
    }
    return it->second;
}

bool DepGraph::dfs_order(const std::string& node,
                           std::unordered_map<std::string, Color>& colors,
                           std::vector<std::string>& path,
                           std::vector<std::string>* out,
                           std::string* error) const {
    // Mark the current node gray to show it is active on the recursion stack,
    // and push it onto path so any back edge can extract the exact cycle.
    colors[node] = Color::Gray;
    path.push_back(node);

    const auto it = requires_.find(node);
    if (it != requires_.end()) {
        for (const std::string& dep : it->second) {
            // Check whether the dependency is registered before checking its color
            // so missing nodes report the exact missing error string.
            if (requires_.find(dep) == requires_.end()) {
                if (error != nullptr) {
                    *error = "missing: " + dep + " (required by " + node + ")";
                }
                return false;
            }

            Color dep_color = Color::White;
            const auto color_it = colors.find(dep);
            if (color_it != colors.end()) {
                dep_color = color_it->second;
            }

            if (dep_color == Color::Gray) {
                // Reaching a gray node means we found a cycle. Slice path from the
                // first appearance of dep to the end, then append dep once more.
                if (error != nullptr) {
                    std::string cycle_str = "cycle:";
                    bool in_cycle = false;
                    for (const std::string& p : path) {
                        if (p == dep) {
                            in_cycle = true;
                        }
                        if (in_cycle) {
                            cycle_str += " " + p + " ->";
                        }
                    }
                    cycle_str += " " + dep;
                    *error = cycle_str;
                }
                return false;
            }

            if (dep_color == Color::White) {
                if (!dfs_order(dep, colors, path, out, error)) {
                    return false;
                }
            }
            // Black nodes are already finished, so skipping them is safe and
            // handles shared diamond dependencies without repeating work.
        }
    }

    // Pop from path and turn black after all dependencies finish. Appending
    // here puts every dependency into out before the skill that needs it.
    path.pop_back();
    colors[node] = Color::Black;
    if (out != nullptr) {
        out->push_back(node);
    }
    return true;
}

bool DepGraph::order_from(const std::string& root, std::vector<std::string>* out,
                          std::string* error) const {
    if (requires_.find(root) == requires_.end()) {
        if (error != nullptr) {
            *error = "unknown: " + root;
        }
        return false;
    }

    std::unordered_map<std::string, Color> colors;
    std::vector<std::string> path;

    if (out != nullptr) {
        out->clear();
    }

    return dfs_order(root, colors, path, out, error);
}

std::vector<std::string> DepGraph::dependents(const std::string& name) const {
    std::vector<std::string> result;
    std::unordered_set<std::string> visited;
    std::queue<std::string> q;

    // Mark the starting node as visited right away so a cycle back to name
    // never adds it into the returned list.
    visited.insert(name);
    q.push(name);

    // Traverse reverse edges in required_by_ one BFS level at a time. Sorting
    // each level alphabetically keeps closer dependents first while breaking
    // ties at the same distance in alphabetical order.
    while (!q.empty()) {
        const std::size_t level_size = q.size();
        std::vector<std::string> next_level;

        for (std::size_t i = 0; i < level_size; ++i) {
            const std::string current = q.front();
            q.pop();

            const auto rev_it = required_by_.find(current);
            if (rev_it == required_by_.end()) {
                continue;
            }

            for (const std::string& dep : rev_it->second) {
                if (visited.insert(dep).second) {
                    next_level.push_back(dep);
                }
            }
        }

        if (!next_level.empty()) {
            std::sort(next_level.begin(), next_level.end());
            for (const std::string& dep : next_level) {
                q.push(dep);
                result.push_back(dep);
            }
        }
    }

    return result;
}