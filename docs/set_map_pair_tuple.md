# set, map, unordered_map, multimap, unordered_set, multiset, pair, tuple, tie

All examples below are in [src/set_map_pair_tuple.cpp](../src/set_map_pair_tuple.cpp) and the outputs shown are from running it.

## The two families

The associative containers come in two kinds, and almost every decision about which one to use comes down to this split:

| | Tree-based (sorted) | Hash-based (unsorted) |
|---|---|---|
| Containers | `std::set`, `std::map`, `std::multiset`, `std::multimap` | `std::unordered_set`, `std::unordered_map`, `std::unordered_multiset`, `std::unordered_multimap` |
| Data structure | red-black tree (self-balancing BST) | hash table (array of buckets) |
| Find / insert / erase | **O(log n)**, guaranteed | **O(1) average**, O(n) worst case |
| Iteration order | sorted by key | unspecified, and changes after a rehash |
| `lower_bound`, `upper_bound`, ranges, min/max | yes, O(log n) | no, you have to scan everything: O(n) |
| Key requirements | `operator<` (or a comparator) | `std::hash<K>` + `operator==` |

- **set** vs **map**: a set stores only keys (*"is X in the collection?"*). A map stores a key and a value (*"what goes with X?"*).
- The **multi** variants allow duplicate keys.

**Rule of thumb:** use `unordered_*` when all you ever ask is *"is X there / what is X's value?"*. Use the ordered containers when you also need *"what is the smallest, the next one, or everything between A and B?"*.

---

## std::map

### Real case: a sensor log keyed by timestamp

A temperature sensor reports at irregular times, and you need to answer:
1. *"What was the temperature at t = 1250?"* There is no reading exactly at 1250, so you want the latest one **at or before** it.
2. *"Give me every reading between 1050 and 1300."*
3. *"What are the oldest and newest readings?"*

```cpp
std::map<int, double> temperature; // timestamp (s) -> degrees C
temperature[1000] = 21.5;
temperature[1300] = 23.0;
temperature[1100] = 22.1; // inserted out of order, stored sorted
temperature[1600] = 24.8;

// 1. Latest reading at or before t = 1250: O(log n)
auto it = temperature.upper_bound(1250); // first key > 1250
if (it != temperature.begin()) {
  --it;                                  // step back: last key <= 1250
  std::cout << "reading at t=1250 -> " << it->second
            << " (from t=" << it->first << ")\n";
}

// 2. All readings in [1050, 1300]: O(log n + k)
for (auto i = temperature.lower_bound(1050); i != temperature.upper_bound(1300); ++i)
  std::cout << " " << i->first << "=" << i->second;

// 3. Oldest and newest: O(1)
std::cout << temperature.begin()->first << ", " << temperature.rbegin()->first;
```

```
reading at t=1250 -> 22.1 (from t=1100)
readings in [1050, 1300]: 1100=22.1 1300=23
oldest t=1000, newest t=1600
```

**Why `std::map` and not `std::unordered_map`:** a hash table has no idea which key comes "before" 1250. Each of these queries would mean scanning all `n` entries, which is **O(n)** per query. With a million readings, a tree needs about 20 comparisons (log₂ 10⁶ ≈ 20). A hash table would need a million.

Other real cases with the same shape: price tiers (*"which shipping rate applies to 3.7 kg?"*), order-book price levels (best bid = `rbegin()`), version history (*"which config was active at time t?"*), and IP-range lookups.

### The API, and the `operator[]` trap

```cpp
std::map<std::string, int> stock{{"apple", 5}, {"banana", 12}};

stock["cherry"] = 7;  // insert or overwrite
stock["cherry"] = 9;  // overwrite -> 9

auto [pos, inserted] = stock.insert({"apple", 100}); // key exists: NOT replaced
// inserted == false, pos->second == 5

stock.insert_or_assign("apple", 100); // C++17: insert or overwrite
stock.try_emplace("banana", 0);       // C++17: only if key is missing

// Read-only lookups that never insert
stock.contains("kiwi");               // C++20, returns bool
if (auto f = stock.find("banana"); f != stock.end())
  std::cout << f->second;
stock.at("kiwi");                     // throws std::out_of_range
```

`insert` returns a `std::pair<iterator, bool>`. The `bool` tells you whether the insert happened, and the iterator points at the element (either the new one or the one that blocked it).

**The trap:** `map[key]` on a missing key **inserts** a default-constructed value (`0` for `int`) and returns it. Just *reading* a value with `[]` silently grows the map:

```cpp
std::cout << "size before: " << stock.size() << "\n";
std::cout << "stock[\"mango\"] = " << stock["mango"] << "\n";
std::cout << "size after:  " << stock.size() << "\n";

for (const auto &[name, qty] : stock)   // C++17 structured bindings
  std::cout << name << ":" << qty << "\n";
```

```
size before: 3
stock["mango"] = 0
size after:  4
apple:100
banana:12
cherry:9
mango:0        <------ created by just "looking"
```

So:
- To **check** whether a key exists, use `contains` (C++20) or `count` (returns `0` or `1`).
- To **read**, use `find` (one O(log n) lookup that gives you the value too) or `at`.
- Use `[]` only when you want "insert if missing". That's what makes `++counts[word]` work.
- `operator[]` isn't available on a `const map`, and it requires the value type to be default-constructible.

`if (m.contains(k)) use(m[k]);` does **two** lookups. `if (auto it = m.find(k); it != m.end()) use(it->second);` does one.

---

## std::unordered_map

### Real case: a per-IP rate limiter

Every incoming HTTP request has to bump a counter for its client IP and get rejected once the client goes over a limit. This runs on **every request**, so it's the hot path.

```cpp
constexpr int kLimit = 3;
std::unordered_map<std::string, int> hits; // ip -> requests this minute
hits.reserve(1024); // pre-size the bucket array: no rehash while traffic ramps up

for (const auto &ip : requests) {
  if (++hits[ip] > kLimit)        // missing key -> 0, then ++ ; O(1) average
    std::cout << ip << " -> 429 Too Many Requests\n";
  else
    std::cout << ip << " -> 200 OK\n";
}
```

```
10.0.0.1 -> 200 OK
10.0.0.2 -> 200 OK
10.0.0.1 -> 200 OK
10.0.0.1 -> 200 OK
10.0.0.1 -> 429 Too Many Requests
10.0.0.2 -> 200 OK
```

**Why `unordered_map`:** we never need the IPs in sorted order. We only ever ask *"what's the counter for this exact key?"*. A hash lookup is **O(1) on average**: hash the string, jump to the bucket, compare. A `std::map` would cost O(log n) **string comparisons** on every request, plus walking pointers through a tree, which is bad for the cache. With 100k distinct clients that's about 17 string compares per request instead of about 1.

### Real case: word frequency, then top-k

```cpp
std::unordered_map<std::string, int> freq;
std::istringstream ss("the cat saw the dog and the dog saw the cat run");
for (std::string w; ss >> w;)
  ++freq[w];                                  // O(1) average -> O(n) total

// We need an order only for the final report: sort once, at the end
std::vector<std::pair<std::string, int>> v(freq.begin(), freq.end());
std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) {
  return std::tie(b.second, a.first) < std::tie(a.second, b.first); // count desc, word asc
});
```

```
the: 4
cat: 2
dog: 2
```

Counting `n` words over `m` distinct words costs **O(n)** with a hash map, versus **O(n log m)** with a `std::map`. If you only need sorted output once at the end, count in an `unordered_map` and sort the `m` results once (O(m log m)). That is usually faster than keeping everything sorted the whole time.

### Real case: memoization

```cpp
long long fib(int n, std::unordered_map<int, long long> &cache) {
  if (n <= 1) return n;
  if (auto it = cache.find(n); it != cache.end()) return it->second; // O(1) hit
  return cache[n] = fib(n - 1, cache) + fib(n - 2, cache);
}
// fib(90) = 2880067194370816120   -- exponential time becomes O(n)
```

(If the keys are dense integers `0..N`, a plain `std::vector` is even better: real O(1) with no hashing at all.)

### Things to know

- **Worst case is O(n).** If many keys land in the same bucket (a bad hash, or an attacker deliberately sending colliding keys), lookups degrade into a linear scan. A `std::map` is O(log n) **guaranteed**.
- **Rehashing.** When `size() > bucket_count() * max_load_factor()`, the table grows and every element is rehashed (O(n) for that one insert, amortized O(1)). Rehashing invalidates **iterators** but not references or pointers to elements. Call `reserve(n)` if you know the size up front.
- **Iteration order is unspecified.** Don't print an `unordered_map` and expect the same order on another compiler, or even after more inserts.

### User-defined key: a sparse grid

Real case: a game world or a cellular automaton on a 1,000,000 × 1,000,000 grid where only a few cells are occupied. A 2D array would need 10¹² cells. A hash map keyed by `(x, y)` stores only the occupied ones and still gives O(1) access.

An `unordered_map` needs two things from its key type: **equality** and **a hash**.

```cpp
struct Point {
  int x, y;
  bool operator==(const Point &) const = default; // C++20
};

template <typename T> void hash_combine(std::size_t &seed, const T &v) {
  seed ^= std::hash<T>{}(v) + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}

struct PointHash {
  std::size_t operator()(const Point &p) const noexcept {
    std::size_t h = 0;
    hash_combine(h, p.x);
    hash_combine(h, p.y);
    return h;
  }
};

std::unordered_map<Point, char, PointHash> world;
world[{0, 0}] = '@';
world[{999'999, 42}] = 'T';
world.contains({1, 1});   // false -> empty cell
```

**Don't combine hashes with plain XOR.** It's common in tutorials, and it's a real performance bug:

```cpp
return std::hash<int>{}(p.x) ^ std::hash<int>{}(p.y);   // BAD
```

```
bad  hash (1,2)=3 (2,1)=3 (7,7)=0 (9,9)=0
good hash (1,2)!=(2,1): true
```

XOR is symmetric, so `(x,y)` and `(y,x)` always collide, and `a ^ a == 0` sends **every diagonal point to bucket 0**. Collisions are exactly what turns O(1) into O(n). Use a mixing combine like the one above. The same applies to `{id, first_name, last_name}` records and `{ip, port}` connection keys.

Instead of passing `PointHash` as a template argument, you can specialize `std::hash`. This is legal for your own types, and it lets you write plain `std::unordered_map<Point, char>`:

```cpp
template <> struct std::hash<Point> {
  std::size_t operator()(const Point &p) const noexcept { return PointHash{}(p); }
};
```

---

## std::set

### Real case: autocomplete

A search box suggests every dictionary word that starts with what the user has typed so far.

```cpp
std::set<std::string> dictionary = {"cab", "car", "card", "care",
                                    "cart", "cat", "dog", "car"};
// size = 7 (duplicate "car" dropped)

std::string prefix = "car";
for (auto it = dictionary.lower_bound(prefix);             // O(log n)
     it != dictionary.end() && it->starts_with(prefix);    // C++20
     ++it)
  std::cout << " " << *it;
```

```
suggestions for "car": car card care cart
```

**Why `std::set`:** in a sorted set, every word with a given prefix sits in **one contiguous run**, starting at `lower_bound(prefix)`. Finding the run costs O(log n), and walking it costs O(k) for `k` matches, so the total is **O(log n + k)**. An `unordered_set` scatters the words across buckets, so it would have to test **all n words**: O(n) per keystroke.

Other cases with the same shape: *"smallest free ID / port / seat"* (`*free.begin()`), a sorted list of online users, and *"find the closest value to x"* (`lower_bound` and step back).

Inserting a duplicate is a no-op. `insert` returns `{iterator, false}`, so uniqueness comes for free.

### Custom ordering

A set (or map) of your own type needs a comparator that defines a **strict weak ordering**. Two elements count as *the same* when neither is less than the other. That leads to a real gotcha:

```cpp
struct Student { int id; std::string first_name, last_name; };

struct ByLastName {          // compares names only
  bool operator()(const Student &a, const Student &b) const {
    return std::tie(a.last_name, a.first_name) < std::tie(b.last_name, b.first_name);
  }
};

struct ByLastNameThenId {    // names, then id as a tie-breaker
  bool operator()(const Student &a, const Student &b) const {
    return std::tie(a.last_name, a.first_name, a.id) <
           std::tie(b.last_name, b.first_name, b.id);
  }
};

std::vector<Student> roster = {{3, "Mary", "Sue"}, {1, "John", "Doe"}, {2, "John", "Doe"}};
std::set<Student, ByLastName>       s1(roster.begin(), roster.end());
std::set<Student, ByLastNameThenId> s2(roster.begin(), roster.end());
```

```
ByLastName size=2, ByLastNameThenId size=3
Doe, John (1)
Doe, John (2)
Sue, Mary (3)
```

The two different students named John Doe count as equivalent under `ByLastName`, so the second one is **silently dropped**. The comparator decides what "duplicate" means, so put every field that makes an element distinct into it. `std::tie(...) < std::tie(...)` is the standard way to get a correct lexicographic comparison (see [tie](#stdtie)).

Other ways to supply the ordering:

```cpp
// C++20: a captureless lambda's type is default-constructible
auto byIdDesc = [](const Student &a, const Student &b) { return a.id > b.id; };
std::set<Student, decltype(byIdDesc)> s3(roster.begin(), roster.end()); // 3 2 1

// A function pointer (must be passed to the constructor)
bool byId(const Student &a, const Student &b) { return a.id < b.id; }
std::set<Student, bool (*)(const Student &, const Student &)> s4(byId);

// Or give the type its own ordering; then the default std::less<Student> works:
// auto operator<=>(const Student &) const = default;
```

---

## std::unordered_set

### Real case: dropping redelivered messages

Message queues (Kafka, SQS, RabbitMQ) usually guarantee *at-least-once* delivery, so the same message can arrive twice. The consumer has to process each message ID only once, and keep arrival order.

```cpp
std::vector<int> incoming = {101, 102, 101, 103, 102, 104};
std::unordered_set<int> seen;

for (int id : incoming) {
  if (seen.insert(id).second)        // .second == false -> already seen
    std::cout << "process " << id << "\n";
  else
    std::cout << "skip    " << id << " (duplicate)\n";
}
```

```
process 101
process 102
skip    101 (duplicate)
process 103
skip    102 (duplicate)
process 104
```

**Why `unordered_set`:** each check is **O(1) average**, so `n` messages cost O(n) in total. Checking a `std::vector` of past IDs would be O(n) per message, or **O(n²)** in total: with 1M messages that's about 10¹² comparisons, versus about 10⁶. A `std::set` works too, at O(n log n), but we never need the IDs sorted, so that cost buys nothing.

`insert(...).second` does the lookup and the insert in **one** hash operation. Don't write `if (!seen.contains(id)) seen.insert(id);`, which hashes twice.

Other cases with the same shape: firewall IP blocklists, *"have I visited this URL / graph node?"* in a crawler or BFS, and counting unique visitors (`seen.size()`).

---

## std::multimap

Like a `map`, but the same key can appear many times. It's still sorted by key, and `operator[]` isn't available (which of the values would it return?).

### Real case: a timer queue

An event loop schedules jobs by due time. Several jobs can be due at the same millisecond, jobs can be cancelled, and the loop repeatedly asks *"what is due now?"*.

```cpp
std::multimap<int, std::string> timers;              // due time (ms) -> job
timers.emplace(30, "send heartbeat");
timers.emplace(10, "retry upload");
auto flush = timers.emplace(30, "flush logs");       // same key: allowed
timers.emplace(50, "rotate logs");

timers.erase(flush);                                 // cancel one timer: amortized O(1)

int now = 30;
while (!timers.empty() && timers.begin()->first <= now) {   // earliest: O(1)
  std::cout << "t=" << timers.begin()->first << " run " << timers.begin()->second << "\n";
  timers.erase(timers.begin());
}

timers.emplace(50, "compact db");
auto [first, last] = timers.equal_range(50);         // all jobs at t=50: O(log n + k)
```

```
t=10 run retry upload
t=30 run send heartbeat
pending: 1
jobs at t=50: [rotate logs] [compact db]
```

**Why `multimap`:**
- `map` can't hold two jobs at `t=30`.
- `unordered_multimap` can't tell you the *earliest* job without scanning all of them (O(n)).
- `std::priority_queue` gives the earliest job in O(1), but it **can't cancel** a job in the middle. With a `multimap`, the iterator returned by `emplace` is a cancellation handle (erase is amortized O(1)).

Elements with equal keys keep their insertion order.

**Group-by alternative:** for *"all employees in department 101"*, a `std::map<int, std::vector<std::string>>` (or an `unordered_map` version) is often simpler and faster than a `multimap`. It does one lookup and then iterates a contiguous vector. Reach for `multimap` when the individual (key, value) entries need to be inserted and erased independently, as with the timers above.

---

## std::multiset

A sorted bag: like a `set`, but duplicates are kept.

### Real case: max/min latency over a sliding window

A monitoring dashboard shows the worst (and best) request latency over the last `k` requests, updated after every request.

```cpp
std::vector<int> latency_ms = {12, 40, 40, 7, 9, 3};
constexpr std::size_t kWindow = 3;
std::multiset<int> window;

for (std::size_t i = 0; i < latency_ms.size(); ++i) {
  window.insert(latency_ms[i]);                          // O(log k)
  if (i >= kWindow)
    window.erase(window.find(latency_ms[i - kWindow]));  // remove ONE copy, O(log k)
  if (i + 1 >= kWindow)
    std::cout << "max=" << *window.rbegin() << " min=" << *window.begin() << "\n";
}
```

```
window ending at 2: max=40 min=12
window ending at 3: max=40 min=7
window ending at 4: max=40 min=7
window ending at 5: max=9 min=3
```

**Why `multiset`:** latencies repeat (two `40`s), so a `set` would merge them. After one `40` leaves the window, the other still has to be there. Each step costs **O(log k)**, versus **O(k)** for rescanning the window. With `k = 10,000`, that's about 14 operations instead of 10,000 per request. The same structure also gives you the median (keep an iterator to the middle) and percentiles.

**Trap: `erase(value)` removes all copies.**

```cpp
std::multiset<int> m = {40, 40, 7};
m.erase(40);                    // size is now 1
m.erase(m.find(40));            // what you usually want: remove one copy
                                // (check find() != end() first!)
```

`count(x)` costs O(log n + count). Calling `count` on a `set` / `unordered_set` just returns `0` or `1`.

---

## pair, tuple, tie, structured bindings

### std::pair

Two values, possibly of different types. You use pairs all the time without declaring them: a `map<K, V>` stores `std::pair<const K, V>`, `insert` returns `std::pair<iterator, bool>`, and `std::minmax_element` returns a pair:

```cpp
std::vector<int> v = {3, 5, 1, 9, 2};
auto [mn, mx] = std::minmax_element(v.begin(), v.end());   // one pass, two results
std::cout << "min=" << *mn << " max=" << *mx << "\n";      // min=1 max=9

std::pair<std::string, int> p = std::make_pair("weight", 12);
std::cout << p.first << "=" << p.second << "\n";            // weight=12
```

### std::tuple

Like a pair, but with any number of elements. A typical use is returning several values from a small parsing function:

```cpp
std::tuple<std::string, std::string, int> parseLogLine(const std::string &line) {
  std::istringstream ss(line);
  std::string method, path;
  int status = 0;
  ss >> method >> path >> status;
  return {method, path, status};
}

auto [method, path, status] = parseLogLine("GET /index.html 404");   // C++17
// GET /index.html -> 404

auto t = parseLogLine("POST /login 200");
std::get<2>(t);                          // 200, access by index (compile-time)
std::tuple_size_v<decltype(t)>;          // 3
```

If a tuple escapes a small scope and its fields need names, define a `struct` instead. `result.status` reads better than `std::get<2>(result)`.

### std::tie

`std::tie(a, b, c)` builds a tuple of **references** to existing variables. It has two real uses:

**1. Assigning into existing variables** (structured bindings always declare new ones). Use `std::ignore` to skip a field:

```cpp
std::string m;
int code = 0;
std::tie(m, std::ignore, code) = parseLogLine("DELETE /user/7 403");
// m = "DELETE", code = 403
```

**2. Correct lexicographic comparison**, which is its most important use in practice. Tuples compare element by element, so instead of a hand-written chain of `if (a.x != b.x) ...`:

```cpp
bool operator()(const Student &a, const Student &b) const {
  return std::tie(a.last_name, a.first_name, a.id) <
         std::tie(b.last_name, b.first_name, b.id);
}
```

The comparators in the [set](#custom-ordering) section and the word-count sort above both rely on this. (In C++20, `auto operator<=>(const T&) const = default;` generates this comparison for the whole struct.)

---

## Complexity cheat sheet

`n` = number of elements, `k` = number of elements reported or matched.

| Operation | `map` / `set` | `multimap` / `multiset` | `unordered_map` / `unordered_set` |
|---|---|---|---|
| `find`, `contains`, `count` | O(log n) | O(log n) (+k for `count`) | O(1) avg, O(n) worst |
| `insert` / `emplace` | O(log n) | O(log n) | O(1) avg, O(n) worst (rehash) |
| `insert` with a correct hint | amortized O(1) | amortized O(1) | O(1) avg |
| `erase(key)` | O(log n) | O(log n + k) | O(1) avg, O(n) worst |
| `erase(iterator)` | amortized O(1) | amortized O(1) | O(1) avg |
| min / max (`begin`, `rbegin`) | O(1) | O(1) | O(n), unordered |
| `lower_bound` / `upper_bound` | O(log n) | O(log n) | not available |
| Range `[a, b]` | O(log n + k) | O(log n + k) | O(n) scan |
| `equal_range(key)` | O(log n) | O(log n) | O(1) avg |
| Full iteration | O(n), sorted | O(n), sorted | O(n + buckets), unspecified order |
| Memory per element | node + 3 pointers + color | same | node + next pointer + bucket slot |
| Iterators invalidated by insert | never | never | on rehash |

## Choosing

| You need… | Use | Because |
|---|---|---|
| "Is X there?" / "value of X?" only | `unordered_set` / `unordered_map` | O(1) average beats O(log n) |
| Sorted output, min/max, next/previous, ranges, prefix search | `set` / `map` | sorted order makes these O(log n) instead of O(n) |
| A guaranteed worst case, or keys from untrusted input | `set` / `map` | O(log n) worst case; no collision attacks |
| No good hash for the key, but `<` is easy | `set` / `map` | only needs a comparator |
| Duplicate keys and order (timers, sliding windows) | `multimap` / `multiset` | sorted, and `erase(iterator)` removes exactly one |
| Group values under a key | `map` / `unordered_map<K, std::vector<V>>` | one lookup, then contiguous iteration |
| Dense integer keys `0..N` | `std::vector` | real O(1), no hashing, cache-friendly |
| Small, built once, read many times | sorted `std::vector` + `std::lower_bound` (or C++23 `std::flat_map`) | O(log n) search over contiguous memory, which beats tree nodes in practice |

Big-O isn't the whole story. Both tree and hash containers allocate one heap node per element and chase pointers. For a few hundred elements, a plain `std::vector` with linear search is often the fastest option. When it matters, measure (see [google_benchmark](google_benchmark.md)).
