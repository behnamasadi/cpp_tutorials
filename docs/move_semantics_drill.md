# Move Semantics & Ownership: Interview Drill

A one-page recap for interview prep: lvalue/rvalue, `std::move`, RVO/NRVO, `push_back` vs `emplace_back`, and passing or returning `unique_ptr` / `shared_ptr`. Short explanations, runnable snippets, and quizzes with hidden answers. For the full rules and measured tables (special members, Rule of 5, every elision case), see [copy_move_elision.md](copy_move_elision.md); for every smart-pointer signature, see [passing_returning_smart_pointers_to_from_functions.md](passing_returning_smart_pointers_to_from_functions.md).

- [1. lvalue vs rvalue](#1-lvalue-vs-rvalue)
- [2. std::move is only a cast](#2-stdmove-is-only-a-cast)
- [3. What "return by value" really does](#3-what-return-by-value-really-does)
- [4. What "move steals the buffer" means](#4-what-move-steals-the-buffer-means)
- [5. RVO and NRVO](#5-rvo-and-nrvo)
- [6. When the compiler will NOT move for you](#6-when-the-compiler-will-not-move-for-you)
- [7. push_back vs emplace_back, and reallocation](#7-push_back-vs-emplace_back-and-reallocation)
- [8. Ownership bugs: dangling references and cycles](#8-ownership-bugs-dangling-references-and-cycles)
- [9. Smart pointers into and out of functions](#9-smart-pointers-into-and-out-of-functions)
- [10. Quiz bank](#10-quiz-bank)

---

# 1. lvalue vs rvalue

The one test: **does it have a name, or an address you can take with `&`?**

- Yes → **lvalue**. Initializing from it **copies**, because you might still need it.
- No (a temporary that dies at the `;`) → **rvalue**. It can be **moved** or elided.

```cpp
std::string a = "hello";
std::string b = a;                  // a            → lvalue → COPY
std::string c = a + " world";       // a + " world"  → rvalue → moved / elided
std::vector<int> v1 = makeVector(); // makeVector() → rvalue (returned temporary) → elided
std::vector<int> v3 = std::vector<int>(10);  // temporary → rvalue → elided
int z = arr[2];                     // arr[2] → lvalue (&arr[2] works); so are *ptr and obj.member
```

The new variable on the left is always an lvalue. What matters is **the expression it's built from**.

# 2. std::move is only a cast

`std::move(x)` moves nothing. It's `static_cast<T&&>(x)`: "I'm done with `x`, you may steal from it." The **receiver** (the move constructor or move assignment) does the stealing, if it can.

```cpp
std::string a = "a long string ...";
std::string b = std::move(a);       // MOVE: b steals a's buffer; a is valid but unspecified (usually empty)

const std::string c = "world";
std::string d = std::move(c);       // silent COPY: the move ctor needs a non-const String&&,
                                    // so the copy ctor (const String&) is picked. No error.
int n = 5;
int m = std::move(n);               // n is still 5: built-in types have nothing to steal; it's a copy
```

- **`const` objects can't be moved from.** Don't make something `const` if you'll move it later.
- After a real move, don't *read* the source. Assigning to it or destroying it is fine. A moved-from `unique_ptr` is guaranteed to be `nullptr`.

# 3. What "return by value" really does

Returning by value always means **the caller gets its own object**. The local in the function is destroyed, but only *after* its value has been transferred out (or never needed transferring at all).

```cpp
Cloud a() { return Cloud("x"); }
Cloud v = a();
```

Elision turned **off** (`g++ -std=c++14 -fno-elide-constructors`), three objects:

```
ctor   x    @...b10        ← the temporary, in a()'s stack frame
move   b10 → b80           ← into the hidden "return slot"
dtor   @b10                ← a()'s local dies; its contents already moved out
move   b80 → b60           ← return slot → v
dtor   @b80
v lives @b60
```

C++17 (elision is guaranteed here), one object:

```
ctor   x    @...a40        ← built directly at v's address
v lives @a40
```

How it works: the caller reserves space for `v` and passes the function a hidden pointer to it, and the function builds its result there.

- In C++98 that transfer was a **copy**. In C++11 and later it's a **move**, and with elision there is no transfer at all.
- **Returning a reference is different:** it creates no new object, so it points back at the dead local. → [§8](#8-ownership-bugs-dangling-references-and-cycles)

# 4. What "move steals the buffer" means

A `std::string` or `std::vector` object is small (pointer, size, capacity). The data lives on the heap.

```
COPY  std::string b = a;              MOVE  std::string b = std::move(a);
 a: [ptr ─→ "a long string ..."]       a: [ptr = nullptr, size 0]      ← emptied
 b: [ptr ─→ "a long string ..."]       b: [ptr ─→ "a long string ..."] ← same heap block
     ↑ a new allocation + O(n) copy        ↑ 3 fields copied, O(1); the heap block never moves
```

```cpp
String(String&& o) noexcept : ptr_(o.ptr_), size_(o.size_), cap_(o.cap_) {
    o.ptr_ = nullptr; o.size_ = 0; o.cap_ = 0;   // the source must NOT free the block → avoids a double free
}
```

- Short strings (about 15 characters or fewer in libstdc++) are stored *inside* the object (SSO), so moving one just copies the bytes.
- `unique_ptr` is the simplest case: move = copy the pointer, then set the source to `nullptr`.

# 5. RVO and NRVO

```cpp
Cloud a() { return Cloud("x"); }                    // RVO:  return a temporary → GUARANTEED elided (C++17)
Cloud b() { Cloud c("x"); c.load(); return c; }     // NRVO: return a named local → elided in practice
Cloud b2(){ Cloud c("x"); c.load(); return std::move(c); }  // ❌ SLOWER: blocks NRVO → 1 move + a dtor
```

`std::move(c)` is no longer a plain name, so the compiler must construct the result *from* `c` instead of building `c` in the caller's slot. g++ and clang warn with `-Wpessimizing-move`.

# 6. When the compiler will NOT move for you

The compiler elides or moves for free only when **the object dies at the end of the function *and* you return it by plain name**.

| `return ...` | Dies at the end? | Plain name? | Result |
|---|---|---|---|
| `Cloud("x")` | yes (temporary) | — | **elided** (RVO) |
| `local` | yes | yes | **elided** (NRVO) or **moved** |
| `param` (by value) | yes | yes | **moved**, never elided: the caller created its storage |
| `member_` | **no**, the object still owns it | yes | **COPY** |
| `std::move(member_)` | you said it's OK | — | **move** (inside a `const` function: still a copy!) |
| `b ? x : y` | yes | **no**, it's an expression | **COPY**, so write `if (b) return x; return y;` |

For `unique_ptr` (no copy constructor), the two **COPY** rows become **compile errors**: `use of deleted function unique_ptr(const unique_ptr&)`.

# 7. push_back vs emplace_back, and reallocation

`push_back` takes a **finished object**; `emplace_back` takes **constructor arguments** and builds the object inside the vector.

```cpp
std::vector<std::string> names; names.reserve(10);
std::string s = "lidar";
names.push_back(s);                      // COPY (s is an lvalue)
names.push_back(std::move(s));           // move
names.emplace_back("camera");            // 0 copies/moves: string built in place from const char*
names.emplace_back(std::string("imu"));  // temporary + move: no better than push_back
```

**Reallocation:** when `size() == capacity()`, the vector allocates a bigger buffer (libstdc++: 1 → 2 → 4 → 8 …), moves **every** element across, and frees the old one. That happens whichever insert function you used, so only `reserve(n)` avoids it.

- If the move constructor isn't `noexcept`, the vector **copies** instead (to keep the strong exception guarantee). Use `noexcept` or `= default`, or the Rule of Zero.
- **All references, pointers and iterators into the vector dangle** after a reallocation:

```cpp
std::vector<Sensor> sensors;
sensors.push_back({"lidar", 10.0});
Sensor& lidar = sensors[0];              // fine at this point: it refers to the real element
sensors.push_back({"camera", 30.0});     // reallocation → lidar points into freed memory
lidar.rate_hz = 20.0;                    // ❌ heap-use-after-free (UB; ASan reports it)
```

Fixes: `reserve()` first, keep an **index** instead, take the reference after the inserts, or use `std::deque` / `vector<unique_ptr<T>>` for stable addresses.

- `reserve(n)` sets capacity only; `resize(n)` *creates* n elements.
- `std::vector<int> v(3, 0)` has 3 elements, but `v{3, 0}` has 2.

# 8. Ownership bugs: dangling references and cycles

```cpp
const std::string& getFrameId(int id) {           // ❌ returns a reference to a local → dangling
    std::string frame = "sensor_" + std::to_string(id);
    return frame;
}
std::string getFrameId(int id) { return "sensor_" + std::to_string(id); }   // ✅ return by value

const std::string& f = getFrameId(3);   // ✅ fine with the by-value version: a const& bound
                                        //    to a returned temporary extends its lifetime
```

**A `shared_ptr` cycle leaks:**

```cpp
struct Node {
    std::shared_ptr<Node> parent;                   // ❌ child → parent and parent → child
    std::vector<std::shared_ptr<Node>> children;
    ~Node() { std::cout << "~Node\n"; }
};
auto root = std::make_shared<Node>(), child = std::make_shared<Node>();
root->children.push_back(child);
child->parent = root;
// End of main: each count drops 2 → 1, never 0 → no destructor runs, nothing prints, both leak.
```

The fix is `std::weak_ptr<Node> parent;`, because the parent owns its children and not the other way round. Use it via `if (auto p = child->parent.lock()) { ... }`. After the fix it prints `~root` and then `~child`.

# 9. Smart pointers into and out of functions

**First ask: does this function need to *own* the object, or just *use* it?**

```cpp
// USE it (about 90% of functions): pass the object, not the pointer
void filter(PointCloud& c);              // modify
void print(const PointCloud& c);         // read
void maybePrint(const PointCloud* c);    // may be null

// TAKE ownership (sink): unique_ptr BY VALUE; the caller must std::move
void Buffer::store(std::unique_ptr<PointCloud> c) { clouds_.push_back(std::move(c)); }

// SHARE ownership (keep it alive): shared_ptr BY VALUE, then move it into the member
void Viewer::setCloud(std::shared_ptr<PointCloud> c) { cloud_ = std::move(c); }

// CREATE: return unique_ptr BY VALUE (it converts to shared_ptr for free if the caller wants)
std::unique_ptr<Sensor> makeSensor() { auto l = std::make_unique<Lidar>(); return l; }  // no std::move

// GETTER (borrow): return a reference or a raw pointer, never the owning pointer
Sensor& Robot::lidar() { return *lidar_; }
```

What actually happens, measured (`use_count()` printed):

```cpp
auto sp = std::make_shared<Map>();     // use_count = 1
byValue(sp);                           // inside: 2 (an atomic ++ and --); after: 1
byConstRef(sp);                        // inside: 1 (no refcount change)
byObj(*sp);                            // no smart pointer involved at all: best when you only use it
byValue(std::move(sp));                // inside: 1; after: sp == nullptr (ownership handed over)

auto up = std::make_unique<Map>();
sink(up);                              // ❌ compile error: a copy is deleted
sink(std::move(up));                   // ✅ the Map is freed when sink() ends; up == nullptr
std::shared_ptr<Map> s2 = makeMap();   // ✅ unique → shared: fine (the reverse is impossible)
```

When you return a `unique_ptr`, **only the handle (one pointer) moves**, and the heap object stays where it is. The old handle becomes `nullptr`, so its destructor frees nothing.

**Common mistakes:**

```cpp
void logPose(std::shared_ptr<Pose> p);            // ❌ only reads → const Pose&
void setMap(std::unique_ptr<Map>& m);             // ❌ silently steals the caller's pointer → take it by value
return std::move(local_ptr);                      // ❌ blocks NRVO
return member_ptr_;                               // ❌ compile error → std::move(member_ptr_)
std::shared_ptr<S> a(raw), b(raw);                // ❌ two control blocks → double delete
delete p.get();                                   // ❌ the owner deletes it again
v.emplace_back(new T);                            // ❌ leaks if the vector's allocation throws → make_unique
```

# 10. Quiz bank

Answer each one before opening the answer.

**Q1.** What does this print, and how many copies or moves happen? (No `reserve`.)

```cpp
struct Pose { double x, y, yaw;
  Pose(double a, double b, double c) : x(a), y(b), yaw(c) {}
  Pose(const Pose&) { std::cout << "copy\n"; }
  Pose(Pose&&)      { std::cout << "move\n"; } };   // no noexcept
std::vector<Pose> traj;
for (int i = 0; i < 3; ++i) { Pose p(i, 0, 0); traj.push_back(p); }
```

<details><summary>Answer</summary>

`copy` printed **6 times** (measured): 3 for the pushes (`p` is an lvalue), plus 1 + 2 for the existing elements on the reallocations at capacity 1 → 2 → 4. Those are copies rather than moves because the move constructor isn't `noexcept`.

There's a hidden bug too: the copy constructor doesn't copy `x`, `y`, `yaw`, so every element holds **uninitialized garbage** (UB).

Fix: `traj.reserve(3); traj.emplace_back(i, 0, 0);`, and delete both hand-written constructors (Rule of Zero). That gives 0 copies and 0 moves.
</details>

**Q2.** Copy, move, elided, or compile error?

```cpp
std::unique_ptr<Pose> a() { return std::make_unique<Pose>(); }
std::unique_ptr<Pose> b() { auto p = std::make_unique<Pose>(); return std::move(p); }
std::unique_ptr<Pose> c(std::unique_ptr<Pose> p) { return p; }
class Tracker { std::unique_ptr<Pose> last_;
public: std::unique_ptr<Pose> release() { return last_; } };
std::string d(bool ok) { std::string s1 = "ok", s2 = "fail"; return ok ? s1 : s2; }
```

<details><summary>Answer</summary>

- `a`: **elided** (RVO).
- `b`: **1 move** (the pessimizing move, which blocks NRVO).
- `c`: **1 move** (a parameter is implicitly moved, never elided).
- `release`: **compile error**, because `last_` is a member. Write `return std::move(last_);` or `return std::exchange(last_, nullptr);`.
- `d`: **copy** (the ternary isn't a plain name). Fix: `if (ok) return s1; return s2;`.
</details>

**Q3.** Review these signatures. Good or bad, and what would you change?

```cpp
void logPose(std::shared_ptr<Pose> pose) { std::cout << pose->x; }
class Planner { std::unique_ptr<Map> map_;
public: void setMap(std::unique_ptr<Map>& m) { map_ = std::move(m); } };
std::shared_ptr<Trajectory> computeTrajectory(const Goal& g);   // always creates a new one
Map* Planner::map() { return map_.get(); }
```

<details><summary>Answer</summary>

- `logPose`: bad. It only reads, so take `const Pose&`. A `shared_ptr` by value forces callers to use `shared_ptr` and costs an atomic increment and decrement.
- `setMap`: bad. Taking `unique_ptr&` and moving from it empties the caller's pointer without any `std::move` at the call site. Take `std::unique_ptr<Map> m` by value, so the caller must write `setMap(std::move(m))` and ownership transfer is visible.
- `computeTrajectory`: prefer `std::unique_ptr<Trajectory>`. The caller can turn it into a `shared_ptr` if needed; the reverse is impossible. Even better, return `Trajectory` by value if it's not polymorphic.
- `map()`: OK as a nullable, non-owning getter. Use `const Map* map() const` for read-only access, or return `Map&` if the map always exists.
</details>

**Q4.** List every leak or bug, then rewrite the function with RAII.

```cpp
bool processScan(const std::string& path) {
    float* points = new float[100000];
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    size_t n = fread(points, sizeof(float), 100000, f);
    if (n == 0) return false;
    filterPoints(points, n);      // may throw
    fclose(f);
    delete points;
    return true;
}
```

<details><summary>Answer</summary>

The bugs:
1. `points` leaks if `fopen` fails.
2. `points` and `f` both leak if `n == 0`.
3. Both leak if `filterPoints` throws.
4. `delete` on memory from `new[]` is UB; it must be `delete[]`.

```cpp
bool processScan(const std::string& path) {
    std::vector<float> points(100000);
    std::unique_ptr<FILE, decltype(&fclose)> f(fopen(path.c_str(), "rb"), &fclose);
    if (!f) return false;
    size_t n = fread(points.data(), sizeof(float), points.size(), f.get());
    if (n == 0) return false;
    filterPoints(points.data(), n);
    return true;                  // every exit path frees both resources
}
```

This is **RAII**: each resource is owned by an object whose destructor releases it.
</details>

**Q5.** How many copies or moves happen on each line? (`names.reserve(10)` already called.)

```cpp
std::string s = "lidar";
names.push_back(s);                       // (1)
names.push_back(std::move(s));            // (2)
names.emplace_back("camera");             // (3)
names.emplace_back(std::string("imu"));   // (4)
```

<details><summary>Answer</summary>

(1) 1 copy · (2) 1 move · (3) 0 (built in place) · (4) a temporary + 1 move
</details>
