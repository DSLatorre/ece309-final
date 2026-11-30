// tests/final/test_final.cpp — YOUR TEST SUITE (spec §8).
//
// You need at least 20 tests. The 8 examples below are given and count:
//   Memory  (4): heap, lru, bst, ctx
//   Policy  (2): pol x2
//   Skills  (2): graph, index
// Write at least 12 more of your own, covering the list in spec §8.
// Name tests <area>_<what> with the areas heap, lru, bst, ctx, pol, graph,
// index, so the summary groups them.
//
//   ./build/test_final              run everything
//   ./build/test_final lru_         only tests whose names start with lru_
//   ./build/test_final =lru_evicts_least_recently_used    one test, exactly
//   ./build/test_final --list       list test names
//
// If a sanitizer error (ASan/UBSan) aborts the run, the tests after it do
// not run: rerun the failing test alone with =its_name and read the FIRST
// stack frame that is in your own file.
//
// CHECK_EQ(a, b) prints both values when it fails (vectors too), so prefer
// it over CHECK(a == b).
//
// Helpers you can use (tests/test_helpers.h): TempDir, write_text,
// write_skill, FixedPolicy, ScriptedConfirmer, LinesInput, StringOutput,
// parse_ok, args1. ManualClock is in policy/policy.h.

#include "../mini_test.h"
#include "../test_helpers.h"

#include "memory/context_builder.h"
#include "memory/memory_index.h"
#include "memory/memory_store.h"
#include "policy/policies.h"
#include "policy/policy_chain.h"
#include "skills/dep_graph.h"
#include "skills/skill_catalog.h"
#include "skills/skill_index.h"
#include "util/lru_cache.h"
#include "util/min_heap.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// =========================================================================
// Memory — 4 examples
// =========================================================================

// Example 1 (heap): items come back smallest first, duplicates included.
TEST(heap_pops_in_order) {
    MinHeap<int> h;
    for (int x : {5, 1, 4, 1, 3}) h.push(x);
    CHECK_EQ(h.size(), std::size_t{5});
    CHECK_EQ(h.top(), 1);
    std::vector<int> got;
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, (std::vector<int>{1, 1, 3, 4, 5}));
}

// Example 2 (lru): the least recently USED entry is evicted, and get()
// counts as a use.
TEST(lru_evicts_least_recently_used) {
    LruCache<std::string, int> c(2);
    c.put("a", 1);
    c.put("b", 2);
    REQUIRE(c.get("a") != nullptr);   // "a" is now the most recent
    c.put("c", 3);                    // full: "b" must go
    CHECK(c.contains("a"));
    CHECK(!c.contains("b"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"c", "a"}));
    CHECK_EQ(c.stats().evictions, std::size_t{1});
}

// Example 3 (bst): removing a node with two children keeps the tree sorted,
// keeps every other record, and lowers size() by exactly one.
TEST(bst_remove_two_children) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 60, 80}) REQUIRE(t.insert(MemoryRecord{id, "m" + std::to_string(id)}));
    REQUIRE(t.remove(70));
    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{30, 50, 60, 80}));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("m80"));
    CHECK_EQ(t.size(), std::size_t{4});
}

// Example 4 (ctx): the worked example in spec §4.4.
TEST(ctx_spec_example) {
    std::vector<ContextItem> items{
        {Role::System, 10, false},     // 0  protected
        {Role::User, 10, false},       // 1
        {Role::Assistant, 10, false},  // 2  dropped 3rd (oldest assistant)
        {Role::Tool, 10, false},       // 3  dropped 1st
        {Role::Assistant, 10, false},  // 4
        {Role::Tool, 10, false},       // 5  dropped 2nd
        {Role::User, 10, false},       // 6  recent: protected
        {Role::Assistant, 10, false}}; // 7  recent: protected
    ContextPlan p = select_context(items, 50, 2);
    CHECK_EQ(p.keep, (std::vector<std::size_t>{0, 1, 4, 6, 7}));
    CHECK_EQ(p.total_tokens, std::size_t{50});
    CHECK(!p.over_budget);
}

// =========================================================================
// Policy — 2 examples
// =========================================================================

// Example 5 (pol): the sliding window. A request exactly `window` seconds
// after an allowed one no longer counts it.
TEST(pol_rate_limit_window_boundary) {
    ManualClock clock(100);
    RateLimitPolicy p(2, 10.0, clock);   // at most 2 per 10 s
    CommandRequest req;
    req.program = "ls";
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 100
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 101
    clock.advance(1);
    CHECK(p.evaluate(req).kind == Decision::Kind::Deny);    // t = 102: two in the window
    clock.advance(8);
    CHECK(p.evaluate(req).kind == Decision::Kind::Allow);   // t = 110: 100 has left (110 - 100 = 10)
    CHECK(p.tracked() <= 2u);
}

// Example 6 (pol): first Deny wins and later policies are not asked; with no
// Deny, the FIRST Ask is returned unchanged.
TEST(pol_chain_first_deny_stops_first_ask_wins) {
    auto ask1 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask1");
    auto ask2 = std::make_unique<FixedPolicy>(Decision::Kind::Ask, "ask2");
    PolicyChain chain;
    REQUIRE(chain.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(chain.add(std::move(ask1)));
    REQUIRE(chain.add(std::move(ask2)));
    CommandRequest req;
    req.program = "git";
    Decision d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Ask);
    CHECK_EQ(d.policy, std::string("ask1"));

    auto deny = std::make_unique<FixedPolicy>(Decision::Kind::Deny, "no");
    auto after = std::make_unique<FixedPolicy>(Decision::Kind::Allow, "after");
    FixedPolicy* after_ptr = after.get();   // still valid: the chain owns it now
    REQUIRE(chain.add(std::move(deny)));
    REQUIRE(chain.add(std::move(after)));
    d = chain.evaluate(req);
    CHECK(d.kind == Decision::Kind::Deny);
    CHECK_EQ(d.policy, std::string("no"));
    CHECK_EQ(after_ptr->calls, 0);     // never evaluated: the chain stopped at the Deny
}

// =========================================================================
// Skills — 2 examples
// =========================================================================

// Example 7 (graph): post-order load order, and a cycle message that lists
// only the nodes still on the DFS path (b is already finished).
TEST(graph_order_and_cycle_message) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d"}) g.add_node(n);
    g.add_edge("a", "b");   // a requires b
    g.add_edge("a", "c");
    g.add_edge("b", "d");
    g.add_edge("c", "d");   // diamond: d is reached twice, but it is not a cycle
    std::vector<std::string> order;
    std::string error;
    REQUIRE(g.order_from("a", &order, &error));
    CHECK_EQ(order, (std::vector<std::string>{"d", "b", "c", "a"}));

    g.add_edge("c", "a");   // now a -> c -> a is a cycle
    CHECK(!g.order_from("a", &order, &error));
    CHECK_EQ(error, std::string("cycle: a -> c -> a"));
}

// Example 8 (index): rank by number of distinct query words; ties go to the
// smaller doc id.
TEST(index_ranking_and_ties) {
    SkillIndex ix;
    ix.add(0, "format numbers");
    ix.add(1, "csv report with table and numbers");
    ix.add(2, "table format");
    ix.add(3, "unrelated");
    CHECK_EQ(ix.search("csv table numbers", 10), (std::vector<std::size_t>{1, 0, 2}));
    CHECK_EQ(ix.search("format table", 1), (std::vector<std::size_t>{2}));
    REQUIRE(ix.postings("numbers") != nullptr);
    CHECK_EQ(*ix.postings("numbers"), (std::vector<std::size_t>{0, 1}));
}

// =========================================================================
// Your tests (at least 12 more). Spec §8 lists what they must cover.
// =========================================================================

// test 1: empty heap throws on top and pop, custom comparator flips order, top_k edge sizes
TEST(heap_empty_and_custom_comparator) {
    MinHeap<int> h;
    CHECK_EQ(h.size(), std::size_t{0});
    CHECK(h.empty());

    bool threw_top = false;
    try {
        (void)h.top();
    } catch (const std::out_of_range&) {
        threw_top = true;
    }
    CHECK(threw_top);

    bool threw_pop = false;
    try {
        (void)h.pop();
    } catch (const std::out_of_range&) {
        threw_pop = true;
    }
    CHECK(threw_pop);

    MinHeap<int, std::greater<int>> big_first;
    for (int x : {4, 15, 1, 9, 15}) big_first.push(x);
    CHECK_EQ(big_first.size(), std::size_t{5});
    CHECK(!big_first.empty());
    CHECK_EQ(big_first.top(), 15);

    std::vector<int> out;
    while (!big_first.empty()) out.push_back(big_first.pop());
    CHECK_EQ(out, (std::vector<int>{15, 15, 9, 4, 1}));
    CHECK(big_first.empty());

    CHECK_EQ(top_k(std::vector<int>{3, 1, 2}, 0), (std::vector<int>{}));
    CHECK_EQ(top_k(std::vector<int>{3, 1, 2}, 10), (std::vector<int>{3, 2, 1}));
}

// test 2: random pops match sorted order and top_k matches full sort on 100k items
TEST(heap_randomized_and_topk_benchmark) {
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> dist(-5000, 5000);

    MinHeap<int> h;
    std::vector<int> want;
    want.reserve(1000);
    for (int i = 0; i < 1000; ++i) {
        const int v = dist(rng);
        h.push(v);
        want.push_back(v);
    }
    std::sort(want.begin(), want.end());

    std::vector<int> got;
    got.reserve(want.size());
    while (!h.empty()) got.push_back(h.pop());
    CHECK_EQ(got, want);

    std::vector<int> big;
    big.reserve(100000);
    for (std::size_t i = 0; i < 100000; ++i) big.push_back(dist(rng));

    const std::size_t k = 10;
    const auto t0 = std::chrono::steady_clock::now();
    const std::vector<int> tk_got = top_k(big, k);
    const auto t1 = std::chrono::steady_clock::now();

    std::vector<int> sorted = big;
    const auto t2 = std::chrono::steady_clock::now();
    std::sort(sorted.begin(), sorted.end(), std::greater<int>{});
    sorted.resize(k);
    const auto t3 = std::chrono::steady_clock::now();

    CHECK_EQ(tk_got, sorted);

    const double tk_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double sort_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
    std::cout << "heap top_k=" << tk_ms << " ms, sort=" << sort_ms << " ms\n";
}

// test 3: capacity 0 drops inserts and capacity 1 updates or evicts properly
TEST(lru_capacity_zero_and_one) {
    LruCache<std::string, int> c0(0);
    c0.put("a", 1);
    CHECK_EQ(c0.size(), std::size_t{0});
    CHECK(!c0.contains("a"));
    CHECK(c0.get("a") == nullptr);
    CHECK_EQ(c0.keys_mru_to_lru(), (std::vector<std::string>{}));
    CHECK_EQ(c0.stats().misses, std::size_t{1});
    CHECK_EQ(c0.stats().evictions, std::size_t{0});

    LruCache<std::string, int> c1(1);
    c1.put("first", 10);
    CHECK_EQ(c1.size(), std::size_t{1});
    CHECK_EQ(c1.keys_mru_to_lru(), (std::vector<std::string>{"first"}));
    CHECK_EQ(c1.stats().evictions, std::size_t{0});

    const int* p1 = c1.get("first");
    REQUIRE(p1 != nullptr);
    CHECK_EQ(*p1, 10);
    CHECK_EQ(c1.stats().hits, std::size_t{1});

    c1.put("first", 20);
    CHECK_EQ(c1.size(), std::size_t{1});
    const int* p2 = c1.get("first");
    REQUIRE(p2 != nullptr);
    CHECK_EQ(*p2, 20);
    CHECK_EQ(c1.stats().hits, std::size_t{2});
    CHECK_EQ(c1.stats().evictions, std::size_t{0});

    c1.put("second", 30);
    CHECK_EQ(c1.size(), std::size_t{1});
    CHECK(!c1.contains("first"));
    CHECK(c1.contains("second"));
    CHECK_EQ(c1.keys_mru_to_lru(), (std::vector<std::string>{"second"}));
    CHECK(c1.get("first") == nullptr);
    CHECK_EQ(c1.stats().misses, std::size_t{1});
    CHECK_EQ(c1.stats().evictions, std::size_t{1});
}

// test 4: erase handles head, middle, and tail while clear keeps stats
TEST(lru_erase_and_clear) {
    LruCache<std::string, int> c(4);
    c.put("k1", 1);
    c.put("k2", 2);
    c.put("k3", 3);
    c.put("k4", 4);
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"k4", "k3", "k2", "k1"}));

    CHECK(c.erase("k4"));
    CHECK(!c.contains("k4"));
    CHECK_EQ(c.size(), std::size_t{3});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"k3", "k2", "k1"}));

    CHECK(c.erase("k2"));
    CHECK(!c.contains("k2"));
    CHECK_EQ(c.size(), std::size_t{2});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"k3", "k1"}));

    CHECK(c.erase("k1"));
    CHECK(!c.contains("k1"));
    CHECK_EQ(c.size(), std::size_t{1});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"k3"}));

    CHECK(!c.erase("nope"));
    CHECK_EQ(c.size(), std::size_t{1});

    const int* p = c.get("k3");
    REQUIRE(p != nullptr);
    CHECK_EQ(*p, 3);
    CHECK(c.get("nope") == nullptr);

    const std::size_t hits = c.stats().hits;
    const std::size_t misses = c.stats().misses;
    const std::size_t evicts = c.stats().evictions;

    c.clear();
    CHECK_EQ(c.size(), std::size_t{0});
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{}));
    CHECK_EQ(c.stats().hits, hits);
    CHECK_EQ(c.stats().misses, misses);
    CHECK_EQ(c.stats().evictions, evicts);

    c.put("after_clear", 99);
    CHECK_EQ(c.size(), std::size_t{1});
    CHECK(c.contains("after_clear"));
    CHECK_EQ(c.keys_mru_to_lru(), (std::vector<std::string>{"after_clear"}));
}

// test 5: root deletion, leaf/one-child deletes, and duplicates
TEST(bst_delete_leaf_one_child_and_duplicates) {
    MemoryIndex t;
    for (std::uint64_t id : {50, 30, 70, 20, 40, 60, 80, 10}) {
        REQUIRE(t.insert(MemoryRecord{id, "r" + std::to_string(id)}));
    }
    CHECK_EQ(t.size(), std::size_t{8});
    CHECK_EQ(t.height(), std::size_t{4});

    // Duplicate insert is rejected and leaves size/record unchanged.
    CHECK(!t.insert(MemoryRecord{50, "dup"}));
    CHECK_EQ(t.size(), std::size_t{8});
    REQUIRE(t.find(50) != nullptr);
    CHECK_EQ(t.find(50)->text, std::string("r50"));

    // Delete root (50) and verify sorted order, size, and missing key.
    CHECK(t.remove(50));
    CHECK(t.find(50) == nullptr);
    CHECK_EQ(t.size(), std::size_t{7});
    {
        std::vector<std::uint64_t> ids;
        t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
        CHECK_EQ(ids, (std::vector<std::uint64_t>{10, 20, 30, 40, 60, 70, 80}));
    }

    // Delete a leaf (10) and a missing key (999).
    CHECK(t.remove(10));
    CHECK(t.find(10) == nullptr);
    CHECK_EQ(t.size(), std::size_t{6});
    CHECK(!t.remove(999));
    CHECK_EQ(t.size(), std::size_t{6});

    // Delete a single-child node (70) while keeping leaf 80 in the tree.
    CHECK(t.remove(70));
    CHECK(t.find(70) == nullptr);
    REQUIRE(t.find(80) != nullptr);
    CHECK_EQ(t.find(80)->text, std::string("r80"));
    CHECK_EQ(t.size(), std::size_t{5});

    std::vector<std::uint64_t> ids;
    t.for_each_in_order([&](const MemoryRecord& r) { ids.push_back(r.id); });
    CHECK_EQ(ids, (std::vector<std::uint64_t>{20, 30, 40, 60, 80}));
}

// test 6: sequential insert hits height 1000 while shuffled insert stays shorter
TEST(bst_height_and_lookup_benchmark) {
    constexpr std::size_t n = 1000;
    MemoryIndex seq;
    for (std::uint64_t id = 1; id <= n; ++id) {
        REQUIRE(seq.insert(MemoryRecord{id, "s" + std::to_string(id)}));
    }
    CHECK_EQ(seq.size(), n);
    CHECK_EQ(seq.height(), n);

    std::vector<std::uint64_t> ids(n);
    std::iota(ids.begin(), ids.end(), 1);
    std::mt19937 rng(123);
    std::shuffle(ids.begin(), ids.end(), rng);

    MemoryIndex rand_tree;
    for (std::uint64_t id : ids) {
        REQUIRE(rand_tree.insert(MemoryRecord{id, "r" + std::to_string(id)}));
    }
    CHECK_EQ(rand_tree.size(), n);

    const std::size_t seq_h = seq.height();
    const std::size_t rand_h = rand_tree.height();

    const auto t0 = std::chrono::steady_clock::now();
    for (std::uint64_t id = 1; id <= n; ++id) REQUIRE(seq.find(id) != nullptr);
    const auto t1 = std::chrono::steady_clock::now();

    const auto t2 = std::chrono::steady_clock::now();
    for (std::uint64_t id = 1; id <= n; ++id) REQUIRE(rand_tree.find(id) != nullptr);
    const auto t3 = std::chrono::steady_clock::now();

    const double seq_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    const double rand_ms = std::chrono::duration<double, std::milli>(t3 - t2).count();
    std::cout << "bst seq_h=" << seq_h << " (" << seq_ms << " ms)"
              << " rand_h=" << rand_h << " (" << rand_ms << " ms)\n";
}

// test 7: protected items stay in order and over_budget triggers under budget
TEST(ctx_protected_items_and_over_budget) {
    std::vector<ContextItem> items{
        {Role::System, 15, false},
        {Role::User, 10, false},
        {Role::Tool, 20, true},
        {Role::Assistant, 12, false},
        {Role::User, 18, false}};

    ContextPlan ok_plan = select_context(items, 70, 2);
    CHECK_EQ(ok_plan.keep, (std::vector<std::size_t>{0, 2, 3, 4}));
    CHECK_EQ(ok_plan.total_tokens, std::size_t{65});
    CHECK(!ok_plan.over_budget);

    ContextPlan over_plan = select_context(items, 40, 2);
    CHECK(over_plan.over_budget);
    CHECK_EQ(over_plan.keep, (std::vector<std::size_t>{0, 2, 3, 4}));
    CHECK_EQ(over_plan.total_tokens, std::size_t{65});
}

// test 8: allowlist, argument patterns, empty entries, and ConfirmPolicy checks
TEST(pol_allowlist_pattern_and_confirm) {
    AllowlistPolicy allow({"ls", "git"});
    CommandRequest ok_req;
    ok_req.program = "ls";
    CHECK(allow.evaluate(ok_req).kind == Decision::Kind::Allow);

    CommandRequest rm_req;
    rm_req.program = "rm";
    CHECK(allow.evaluate(rm_req).kind == Decision::Kind::Deny);

    ArgumentPatternPolicy none({});
    CommandRequest git_req;
    git_req.program = "git";
    git_req.args = {"status"};
    CHECK(none.evaluate(git_req).kind == Decision::Kind::Allow);

    ArgumentPatternPolicy bad({"", "--force", "rm -rf"});
    CommandRequest force_req;
    force_req.program = "git";
    force_req.args = {"push", "--force"};
    CHECK(bad.evaluate(force_req).kind == Decision::Kind::Deny);

    CommandRequest rfrf_req;
    rfrf_req.program = "bash";
    rfrf_req.args = {"-c", "rm -rf /tmp/demo"};
    CHECK(bad.evaluate(rfrf_req).kind == Decision::Kind::Deny);

    CommandRequest echo_req;
    echo_req.program = "echo";
    echo_req.args = {"hi"};
    CHECK(bad.evaluate(echo_req).kind == Decision::Kind::Allow);

    ConfirmPolicy confirm({"rm", "sudo"});
    CHECK(confirm.evaluate(rm_req).kind == Decision::Kind::Ask);
    CHECK(confirm.evaluate(ok_req).kind == Decision::Kind::Allow);
}

// test 9: empty chain denies, null add fails, nested chains pass Ask or Deny, zero rate denies
TEST(pol_nested_chain_and_zero_rate_limit) {
    CommandRequest req;
    req.program = "git";
    req.args = {"status"};

    PolicyChain empty;
    CHECK_EQ(empty.size(), std::size_t{0});
    CHECK(empty.evaluate(req).kind == Decision::Kind::Deny);

    CHECK(!empty.add(nullptr));
    CHECK_EQ(empty.size(), std::size_t{0});

    PolicyChain inner_ask;
    REQUIRE(inner_ask.add(std::make_unique<FixedPolicy>(Decision::Kind::Ask, "inner_ask")));

    PolicyChain outer_ask;
    REQUIRE(outer_ask.add(std::make_unique<FixedPolicy>(Decision::Kind::Allow, "ok")));
    REQUIRE(outer_ask.add(std::make_unique<PolicyChain>(std::move(inner_ask))));

    Decision d_ask = outer_ask.evaluate(req);
    CHECK(d_ask.kind == Decision::Kind::Ask);
    CHECK_EQ(d_ask.policy, std::string("inner_ask"));

    PolicyChain inner_deny;
    REQUIRE(inner_deny.add(std::make_unique<FixedPolicy>(Decision::Kind::Deny, "inner_deny")));

    PolicyChain outer_deny;
    REQUIRE(outer_deny.add(std::make_unique<FixedPolicy>(Decision::Kind::Ask, "first_ask")));
    REQUIRE(outer_deny.add(std::make_unique<PolicyChain>(std::move(inner_deny))));

    Decision d_deny = outer_deny.evaluate(req);
    CHECK(d_deny.kind == Decision::Kind::Deny);
    CHECK_EQ(d_deny.policy, std::string("inner_deny"));

    ManualClock clk(200);
    RateLimitPolicy zero(0, 10.0, clk);
    CHECK(zero.evaluate(req).kind == Decision::Kind::Deny);
    clk.advance(5);
    CHECK(zero.evaluate(req).kind == Decision::Kind::Deny);
    CHECK_EQ(zero.tracked(), std::size_t{0});
}

// test 10: missing root, missing dep, self loop, and three node cycle error text
TEST(graph_missing_self_loop_and_three_node_cycle) {
    {
        DepGraph g;
        REQUIRE(g.add_node("a"));
        std::vector<std::string> order;
        std::string err;
        CHECK(!g.order_from("missing", &order, &err));
        CHECK_EQ(err, std::string("unknown: missing"));
    }

    {
        DepGraph g;
        REQUIRE(g.add_node("a"));
        REQUIRE(g.add_edge("a", "b"));
        std::vector<std::string> order;
        std::string err;
        CHECK(!g.order_from("a", &order, &err));
        CHECK_EQ(err, std::string("missing: b (required by a)"));
    }

    {
        DepGraph g;
        REQUIRE(g.add_node("x"));
        REQUIRE(g.add_edge("x", "x"));
        std::vector<std::string> order;
        std::string err;
        CHECK(!g.order_from("x", &order, &err));
        CHECK_EQ(err, std::string("cycle: x -> x"));
    }

    {
        DepGraph g;
        for (const char* n : {"a", "b", "c"}) REQUIRE(g.add_node(n));
        REQUIRE(g.add_edge("a", "b"));
        REQUIRE(g.add_edge("b", "c"));
        REQUIRE(g.add_edge("c", "a"));
        std::vector<std::string> order;
        std::string err;
        CHECK(!g.order_from("a", &order, &err));
        CHECK_EQ(err, std::string("cycle: a -> b -> c -> a"));
    }
}

// test 11: BFS dependents order, tie breaks, cycles, and unregistered start nodes
TEST(graph_dependents_bfs_order) {
    DepGraph g;
    for (const char* n : {"a", "b", "c", "d", "e", "f"}) REQUIRE(g.add_node(n));

    REQUIRE(g.add_edge("e", "d"));
    REQUIRE(g.add_edge("b", "d"));

    REQUIRE(g.add_edge("c", "b"));
    REQUIRE(g.add_edge("a", "e"));
    REQUIRE(g.add_edge("a", "b"));

    REQUIRE(g.add_edge("f", "c"));
    REQUIRE(g.add_edge("b", "f"));

    const std::vector<std::string> deps = g.dependents("d");
    CHECK_EQ(deps, (std::vector<std::string>{"b", "e", "a", "c", "f"}));

    for (const std::string& item : deps) CHECK(item != "d");

    DepGraph missing_target_graph;
    REQUIRE(missing_target_graph.add_node("top"));
    REQUIRE(missing_target_graph.add_node("mid"));
    REQUIRE(missing_target_graph.add_edge("mid", "unregistered_dep"));
    REQUIRE(missing_target_graph.add_edge("top", "mid"));
    CHECK_EQ(missing_target_graph.dependents("unregistered_dep"),
             (std::vector<std::string>{"mid", "top"}));
}

// test 12: deduplicated postings, tie breaks by id, and search matches linear_search
TEST(index_postings_ranking_and_benchmark) {
    SkillIndex ix;
    ix.add(2, "alpha beta alpha gamma");
    ix.add(5, "beta delta beta");
    ix.add(9, "alpha delta epsilon");

    const std::vector<std::size_t>* alpha_posts = ix.postings("alpha");
    REQUIRE(alpha_posts != nullptr);
    CHECK_EQ(*alpha_posts, (std::vector<std::size_t>{2, 9}));

    const std::vector<std::size_t>* beta_posts = ix.postings("beta");
    REQUIRE(beta_posts != nullptr);
    CHECK_EQ(*beta_posts, (std::vector<std::size_t>{2, 5}));

    CHECK_EQ(ix.word_count(), std::size_t{5});

    CHECK_EQ(ix.search("", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(ix.search("nonexistent_word", 5), (std::vector<std::size_t>{}));
    CHECK_EQ(ix.search("alpha beta", 0), (std::vector<std::size_t>{}));

    CHECK_EQ(ix.search("alpha beta", 5), (std::vector<std::size_t>{2, 5, 9}));

    for (std::size_t n_docs : {std::size_t{100}, std::size_t{1000}, std::size_t{5000}}) {
        SkillIndex bench_ix;
        std::vector<std::string> docs;
        docs.reserve(n_docs);

        for (std::size_t i = 0; i < n_docs; ++i) {
            std::string text = "common_doc";
            if (i % 2 == 0) text += " parser token";
            if (i % 3 == 0) text += " graph cache";
            if (i % 5 == 0) text += " parser graph";
            bench_ix.add(i, text);
            docs.push_back(text);
        }

        const std::string query = "parser graph cache";
        const std::size_t top_n = 5;
        const std::size_t repetitions = 100;

        std::vector<std::size_t> ix_ids;
        const auto t0 = std::chrono::steady_clock::now();
        for (std::size_t r = 0; r < repetitions; ++r) {
            ix_ids = bench_ix.search(query, top_n);
        }
        const auto t1 = std::chrono::steady_clock::now();

        std::vector<std::size_t> lin_ids;
        const auto t2 = std::chrono::steady_clock::now();
        for (std::size_t r = 0; r < repetitions; ++r) {
            lin_ids = linear_search(docs, query, top_n);
        }
        const auto t3 = std::chrono::steady_clock::now();

        CHECK_EQ(ix_ids, lin_ids);

        const double ix_ms =
            std::chrono::duration<double, std::milli>(t1 - t0).count() / repetitions;
        const double lin_ms =
            std::chrono::duration<double, std::milli>(t3 - t2).count() / repetitions;
        std::cout << "index n=" << n_docs
                  << " search=" << ix_ms << " ms"
                  << " linear=" << lin_ms << " ms\n";
    }
}

int main(int argc, char** argv) { return mt::run_all(argc, argv); }