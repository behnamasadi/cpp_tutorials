#include <algorithm>
#include <cstddef>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

// ---------------------------------------------------------------------------
// std::map: sensor log keyed by timestamp (ordered + range queries)
// ---------------------------------------------------------------------------
void mapSensorLog() {
  std::cout << "\n== map: sensor log ==\n";
  std::map<int, double> temperature; // timestamp (s) -> degrees C
  temperature[1000] = 21.5;
  temperature[1300] = 23.0;
  temperature[1100] = 22.1; // inserted out of order, stored sorted
  temperature[1600] = 24.8;

  // Latest reading at or before t = 1250: O(log n)
  auto it = temperature.upper_bound(1250);
  if (it != temperature.begin()) {
    --it;
    std::cout << "reading at t=1250 -> " << it->second << " (from t=" << it->first
              << ")\n";
  }

  // All readings in [1050, 1300]: O(log n + k)
  std::cout << "readings in [1050, 1300]:";
  for (auto i = temperature.lower_bound(1050); i != temperature.upper_bound(1300);
       ++i)
    std::cout << " " << i->first << "=" << i->second;
  std::cout << "\n";

  // Oldest and newest: O(1)
  std::cout << "oldest t=" << temperature.begin()->first
            << ", newest t=" << temperature.rbegin()->first << "\n";
}

// ---------------------------------------------------------------------------
// std::map API and the operator[] trap
// ---------------------------------------------------------------------------
void mapApi() {
  std::cout << "\n== map: API ==\n";
  std::map<std::string, int> stock{{"apple", 5}, {"banana", 12}};

  stock["cherry"] = 7;  // insert or overwrite
  stock["cherry"] = 9;  // overwrite -> 9

  auto [pos, inserted] = stock.insert({"apple", 100}); // key exists: NOT replaced
  std::cout << "insert apple: inserted=" << std::boolalpha << inserted
            << ", value=" << pos->second << "\n";

  stock.insert_or_assign("apple", 100); // C++17: insert or overwrite
  stock.try_emplace("banana", 0);       // C++17: only if key is missing

  // Read-only lookups that never insert
  if (stock.contains("kiwi") == false) // C++20
    std::cout << "kiwi not in stock\n";
  if (auto f = stock.find("banana"); f != stock.end())
    std::cout << "banana: " << f->second << "\n";
  try {
    std::cout << stock.at("kiwi") << "\n";
  } catch (const std::out_of_range &) {
    std::cout << "at(\"kiwi\") threw out_of_range\n";
  }

  // The trap: operator[] on a missing key INSERTS a default value
  std::cout << "size before: " << stock.size() << "\n";
  std::cout << "stock[\"mango\"] = " << stock["mango"] << "\n";
  std::cout << "size after:  " << stock.size() << "\n";

  for (const auto &[name, qty] : stock)
    std::cout << name << ":" << qty << "\n";
}

// ---------------------------------------------------------------------------
// std::unordered_map: per-IP rate limiter (hot path, O(1) average)
// ---------------------------------------------------------------------------
void unorderedMapRateLimiter() {
  std::cout << "\n== unordered_map: rate limiter ==\n";
  constexpr int kLimit = 3;
  std::unordered_map<std::string, int> hits; // ip -> requests this minute
  hits.reserve(1024); // avoid rehashing while traffic ramps up

  std::vector<std::string> requests = {"10.0.0.1", "10.0.0.2", "10.0.0.1",
                                       "10.0.0.1", "10.0.0.1", "10.0.0.2"};
  for (const auto &ip : requests) {
    if (++hits[ip] > kLimit) // missing key -> 0, then ++ ; O(1) average
      std::cout << ip << " -> 429 Too Many Requests\n";
    else
      std::cout << ip << " -> 200 OK\n";
  }
}

// ---------------------------------------------------------------------------
// std::unordered_map: word frequency + top-k
// ---------------------------------------------------------------------------
void unorderedMapWordFrequency() {
  std::cout << "\n== unordered_map: top words ==\n";
  std::string text = "the cat saw the dog and the dog saw the cat run";

  std::unordered_map<std::string, int> freq;
  std::istringstream ss(text);
  for (std::string w; ss >> w;)
    ++freq[w]; // O(1) average per word -> O(n) total

  // Need an order only for the final report: sort once, at the end
  std::vector<std::pair<std::string, int>> v(freq.begin(), freq.end());
  std::sort(v.begin(), v.end(), [](const auto &a, const auto &b) {
    return std::tie(b.second, a.first) < std::tie(a.second, b.first);
  });
  for (std::size_t i = 0; i < 3 && i < v.size(); ++i)
    std::cout << v[i].first << ": " << v[i].second << "\n";
}

// ---------------------------------------------------------------------------
// std::unordered_map: memoization
// ---------------------------------------------------------------------------
long long fib(int n, std::unordered_map<int, long long> &cache) {
  if (n <= 1)
    return n;
  if (auto it = cache.find(n); it != cache.end())
    return it->second;
  return cache[n] = fib(n - 1, cache) + fib(n - 2, cache);
}

void unorderedMapMemo() {
  std::cout << "\n== unordered_map: memoization ==\n";
  std::unordered_map<int, long long> cache;
  std::cout << "fib(90) = " << fib(90, cache) << "\n";
}

// ---------------------------------------------------------------------------
// std::unordered_map with a user-defined key: sparse grid
// ---------------------------------------------------------------------------
struct Point {
  int x, y;
  bool operator==(const Point &) const = default; // C++20
};

struct BadPointHash {
  std::size_t operator()(const Point &p) const noexcept {
    return std::hash<int>{}(p.x) ^ std::hash<int>{}(p.y);
  }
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

// Alternative: specialize std::hash so the third template argument is optional
template <> struct std::hash<Point> {
  std::size_t operator()(const Point &p) const noexcept { return PointHash{}(p); }
};

void unorderedMapCustomKey() {
  std::cout << "\n== unordered_map: custom key ==\n";
  // A 1'000'000 x 1'000'000 world: a 2D array would need 10^12 cells.
  std::unordered_map<Point, char, PointHash> world;
  world[{0, 0}] = '@';
  world[{999'999, 42}] = 'T';
  world[{-5, 7}] = '#';

  Point q{999'999, 42};
  std::cout << "cell(999999,42) = "
            << (world.contains(q) ? world[q] : '.') << "\n";
  std::cout << "cell(1,1) = " << (world.contains({1, 1}) ? 'X' : '.') << "\n";

  std::unordered_map<Point, char> world2; // uses std::hash<Point>
  world2[{3, 4}] = '*';
  std::cout << "std::hash<Point> specialization: size=" << world2.size() << "\n";

  BadPointHash bad;
  PointHash good;
  std::cout << "bad  hash (1,2)=" << bad({1, 2}) << " (2,1)=" << bad({2, 1})
            << " (7,7)=" << bad({7, 7}) << " (9,9)=" << bad({9, 9}) << "\n";
  std::cout << "good hash (1,2)!=(2,1): " << std::boolalpha
            << (good({1, 2}) != good({2, 1})) << "\n";
}

// ---------------------------------------------------------------------------
// std::set: autocomplete (prefix search needs sorted order)
// ---------------------------------------------------------------------------
void setAutocomplete() {
  std::cout << "\n== set: autocomplete ==\n";
  std::set<std::string> dictionary = {"cab", "car", "card", "care",
                                      "cart", "cat",  "dog",  "car"};
  std::cout << "size = " << dictionary.size() << " (duplicate \"car\" dropped)\n";

  std::string prefix = "car";
  std::cout << "suggestions for \"" << prefix << "\":";
  for (auto it = dictionary.lower_bound(prefix);
       it != dictionary.end() && it->starts_with(prefix); ++it) // C++20
    std::cout << " " << *it;
  std::cout << "\n";
}

// ---------------------------------------------------------------------------
// std::unordered_set: deduplicate redelivered messages
// ---------------------------------------------------------------------------
void unorderedSetDedup() {
  std::cout << "\n== unordered_set: dedup ==\n";
  std::vector<int> incoming = {101, 102, 101, 103, 102, 104};
  std::unordered_set<int> seen;

  for (int id : incoming) {
    if (seen.insert(id).second) // .second == false -> already seen
      std::cout << "process " << id << "\n";
    else
      std::cout << "skip    " << id << " (duplicate)\n";
  }
}

// ---------------------------------------------------------------------------
// std::multimap: timer queue (duplicate keys + ordered + cancellable)
// ---------------------------------------------------------------------------
void multimapTimers() {
  std::cout << "\n== multimap: timer queue ==\n";
  std::multimap<int, std::string> timers; // due time (ms) -> job
  timers.emplace(30, "send heartbeat");
  timers.emplace(10, "retry upload");
  auto flush = timers.emplace(30, "flush logs"); // same key: allowed
  timers.emplace(50, "rotate logs");

  timers.erase(flush); // cancel one specific timer: amortized O(1)

  int now = 30;
  while (!timers.empty() && timers.begin()->first <= now) {
    std::cout << "t=" << timers.begin()->first << " run " << timers.begin()->second
              << "\n";
    timers.erase(timers.begin());
  }
  std::cout << "pending: " << timers.size() << "\n";

  // All jobs at one exact time: equal_range, O(log n + k)
  timers.emplace(50, "compact db");
  auto [first, last] = timers.equal_range(50);
  std::cout << "jobs at t=50:";
  for (auto it = first; it != last; ++it)
    std::cout << " [" << it->second << "]";
  std::cout << "\n";
}

// ---------------------------------------------------------------------------
// std::multiset: max latency over a sliding window
// ---------------------------------------------------------------------------
void multisetSlidingWindow() {
  std::cout << "\n== multiset: sliding window max ==\n";
  std::vector<int> latency_ms = {12, 40, 40, 7, 9, 3};
  constexpr std::size_t kWindow = 3;
  std::multiset<int> window;

  for (std::size_t i = 0; i < latency_ms.size(); ++i) {
    window.insert(latency_ms[i]); // O(log k)
    if (i >= kWindow)
      window.erase(window.find(latency_ms[i - kWindow])); // remove ONE copy
    if (i + 1 >= kWindow)
      std::cout << "window ending at " << i << ": max=" << *window.rbegin()
                << " min=" << *window.begin() << "\n";
  }

  std::multiset<int> m = {40, 40, 7};
  m.erase(40); // erase(value) removes ALL copies
  std::cout << "after erase(40): size=" << m.size() << "\n";
}

// ---------------------------------------------------------------------------
// Custom ordering for set/map
// ---------------------------------------------------------------------------
struct Student {
  int id;
  std::string first_name;
  std::string last_name;
};

struct ByLastName { // compares names only -- bug, see below
  bool operator()(const Student &a, const Student &b) const {
    return std::tie(a.last_name, a.first_name) < std::tie(b.last_name, b.first_name);
  }
};

struct ByLastNameThenId {
  bool operator()(const Student &a, const Student &b) const {
    return std::tie(a.last_name, a.first_name, a.id) <
           std::tie(b.last_name, b.first_name, b.id);
  }
};

bool byId(const Student &a, const Student &b) { return a.id < b.id; }

void setCustomComparator() {
  std::cout << "\n== set: custom comparator ==\n";
  std::vector<Student> roster = {
      {3, "Mary", "Sue"}, {1, "John", "Doe"}, {2, "John", "Doe"}};

  std::set<Student, ByLastName> s1(roster.begin(), roster.end());
  std::set<Student, ByLastNameThenId> s2(roster.begin(), roster.end());
  std::cout << "ByLastName size=" << s1.size()
            << ", ByLastNameThenId size=" << s2.size() << "\n";
  for (const auto &s : s2)
    std::cout << s.last_name << ", " << s.first_name << " (" << s.id << ")\n";

  // C++20: a captureless lambda type is default-constructible
  auto byIdDesc = [](const Student &a, const Student &b) { return a.id > b.id; };
  std::set<Student, decltype(byIdDesc)> s3(roster.begin(), roster.end());
  std::cout << "by id desc:";
  for (const auto &s : s3)
    std::cout << " " << s.id;
  std::cout << "\n";

  // Function pointer as comparator: must be passed to the constructor
  std::set<Student, bool (*)(const Student &, const Student &)> s4(byId);
  s4.insert(roster.begin(), roster.end());
  std::cout << "by id (function pointer): first id=" << s4.begin()->id << "\n";
}

// ---------------------------------------------------------------------------
// pair, tuple, tie, structured bindings
// ---------------------------------------------------------------------------
std::tuple<std::string, std::string, int> parseLogLine(const std::string &line) {
  std::istringstream ss(line);
  std::string method, path;
  int status = 0;
  ss >> method >> path >> status;
  return {method, path, status};
}

void pairTupleTie() {
  std::cout << "\n== pair / tuple / tie ==\n";

  // pair: two values, e.g. what minmax_element returns
  std::vector<int> v = {3, 5, 1, 9, 2};
  auto [mn, mx] = std::minmax_element(v.begin(), v.end());
  std::cout << "min=" << *mn << " max=" << *mx << "\n";

  std::pair<std::string, int> p = std::make_pair("weight", 12);
  std::cout << p.first << "=" << p.second << "\n";

  // tuple: several values of different types
  auto [method, path, status] = parseLogLine("GET /index.html 404");
  std::cout << method << " " << path << " -> " << status << "\n";

  auto t = parseLogLine("POST /login 200");
  std::cout << "get<2>=" << std::get<2>(t)
            << ", tuple_size=" << std::tuple_size_v<decltype(t)> << "\n";

  // tie: assign into EXISTING variables, skip fields with std::ignore
  std::string m;
  int code = 0;
  std::tie(m, std::ignore, code) = parseLogLine("DELETE /user/7 403");
  std::cout << m << " " << code << "\n";
}

int main() {
  mapSensorLog();
  mapApi();
  unorderedMapRateLimiter();
  unorderedMapWordFrequency();
  unorderedMapMemo();
  unorderedMapCustomKey();
  setAutocomplete();
  unorderedSetDedup();
  multimapTimers();
  multisetSlidingWindow();
  setCustomComparator();
  pairTupleTie();
  return 0;
}
