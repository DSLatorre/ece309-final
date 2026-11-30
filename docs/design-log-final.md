# Final Project Design Log
**Author:** Daniel Latorre · **P2 code used:** instructor reference · **P3 code used:** instructor reference
**Tools used:** VS Code for development, CMake and CTest for building and testing, and Git for version control. I used ChatGPT to explain programming concepts, review my implementations and tests, troubleshoot compilation and testing errors, interpret benchmark results, and review this design log. 

## 1. LRU Cache: O(1) operations
My LRU cache pairs a `std::unordered_map` with a doubly linked list. The hash map finds a node by key in expected constant time, while the doubly linked list orders items from most recently used at the front to least recently used at the back.

When `get()` hits a middle node, I update the pointers in sequence. The previous node's `next` pointer becomes the accessed node's `next`. The next node's `prev` pointer becomes the accessed node's `prev`. The accessed node's `prev` and `next` pointers are cleared while unlinking it. Next, the accessed node's `next` pointer becomes the old `head_`, the old `head_`'s `prev` pointer becomes the accessed node, and `head_` updates to the accessed node.

When `put()` evicts at capacity, I detach the current tail node, set its predecessor's `next` pointer to `nullptr`, and move `tail_` backward, or set both `head_` and `tail_` to `nullptr` before insertion if that node was the only item. I erase the evicted key from the map before deleting the node, then attach the new node at the front as `head_`.

Because every splice, insertion, and eviction does a fixed set of pointer updates with expected O(1) hash map lookups, cache operations run in expected constant time.

## 2. Heap and top_k()
`top_k()` keeps a bounded heap holding at most `k` items. Each push, pop, or replacement takes O(log k) time, and scanning `n` items takes O(n log k) time overall, followed by O(k log k) to pull out the top items in order.

On 100,000 random integers with `k = 10`, `top_k()` took **1.514 ms** compared to **9.977 ms** for a full sort, which is about 6.6 times faster in that run. Keeping the heap capped at `k` avoids sorting the whole array when we only need the largest `k` values.

## 3. BST Height
Inserting IDs `1` through `1,000` in ascending order into an unbalanced BST produces a height of `1,000` because each new key is larger than earlier keys and attaches along a right child chain with no rotations. A shuffled insertion order gives a height of `20` and lowers total lookup time across all 1,000 IDs from `0.8125 ms` to `0.0379 ms`.

On a skewed chain, `find()` can degrade from O(log n) in a balanced tree toward O(n) comparisons as paths grow longer. An AVL tree prevents that slide by tracking balance factors and using rotations to keep height logarithmic.

## 4. Three colors in DFS
Depth first search uses three states to separate active ancestors from finished nodes. White means unvisited, Gray means currently active on the recursion stack, and Black means completely visited along with all outgoing dependencies.

In the diamond graph where `a` requires `b` and `c`, and both `b` and `c` require `d`, visiting `b` first reaches `d`, finishes its subtree, and marks `d` Black. When `c` later reaches `d`, `d` is already Black instead of Gray, so DFS skips it instead of reporting a cycle. A simple two color DFS that treats every already visited node as a cycle would falsely flag the second encounter with `d` as a cycle. A cycle happens only when DFS hits a Gray node on the active path.

## 5. Inverted index vs. linear scan
| documents | index (ms/query) | linear (ms/query) |
|---|---|---|
| 100 | 0.0417 | 0.2958 |
| 1,000 | 0.2840 | 2.7991 |
| 5,000 | 1.2979 | 13.9290 |

An inverted index maps each distinct word to a posting list of matching document IDs so queries check candidate documents from relevant posting lists, while linear search scans and tokenizes every document on each query. In my 100 repetition benchmark, average query time rises with dataset size for both methods, while the indexed search runs about 7.1x to 10.8x faster across 100, 1,000, and 5,000 documents. Indexing takes upfront work as documents are added, and common words create longer posting lists that add lookup work, so relative speed depends on query terms and collection size.

## 6. Threat model
The policy chain restricts commands to approved program names through the allowlist and blocks risky argument substrings such as destructive flags or recursive deletions through argument pattern matching. Confirmation prompts ask for approval on sensitive programs, while rate limiting caps request rate over a sliding window to slow rapid bursts. Still, checking only the program name and substring patterns is not a full security sandbox, since allowing `python3` could permit arbitrary code execution if arguments or scripts run without restriction in a real system. Finally, this project simulates commands rather than running real system commands.

## 7. What I would design differently
I would make `MemoryIndex::destroy()` iterative instead of recursive. Right now, `destroy()` recursively frees the left child, the right child, and then the node itself, which is straightforward to read but ties recursion depth directly to tree height.

As my sequential insertion test showed, an unbalanced BST can reach a height of `1,000` for 1,000 records, and larger sorted inputs would push recursion deeper toward call stack limits. Using an explicit stack would avoid call stack limits at the cost of extra code complexity and manual stack handling. I kept recursive cleanup because it was simple enough for the course tests, while iterative cleanup would be safer on large trees.