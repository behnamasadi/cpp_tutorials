# Copy, Move and Copy Elision (RVO / NRVO)

Everything about how an object gets its value from another object, all in one place: the special member functions, copy and move constructors and assignment, the Rule of 0/3/5, copy-and-swap, `noexcept`, and copy elision (RVO, NRVO). It covers which of these actually runs on `return`, on `=` and on a function call, and when you should write `std::move`.

All outputs in §9 to §13 come from [`src/RVO_NRVO_copy_elision.cpp`](../src/RVO_NRVO_copy_elision.cpp), compiled with g++ 13, `-std=c++20`. The output is the same at `-O0` and `-O2`.

- [1. Two ideas you need first](#1-two-ideas-you-need-first)
- [2. The six special member functions](#2-the-six-special-member-functions)
- [3. Shallow copy vs deep copy](#3-shallow-copy-vs-deep-copy)
- [4. Copy constructor and copy assignment](#4-copy-constructor-and-copy-assignment)
- [5. Move constructor and move assignment](#5-move-constructor-and-move-assignment)
- [6. Rule of 0 / Rule of 3 / Rule of 5](#6-rule-of-0--rule-of-3--rule-of-5)
- [7. Copy-and-swap idiom](#7-copy-and-swap-idiom)
- [8. noexcept on moves](#8-noexcept-on-moves)
- [9. Copy elision: what it is](#9-copy-elision-what-it-is)
- [10. The cases, measured](#10-the-cases-measured)
- [11. Elision vs assignment: which function runs on `=`](#11-elision-vs-assignment-which-function-runs-on-)
- [12. When to write std::move](#12-when-to-write-stdmove)
- [13. Move-only types and containers](#13-move-only-types-and-containers)
- [14. Common mistakes](#14-common-mistakes)
- [15. Check it yourself, demos, see also](#15-check-it-yourself-demos-see-also)

---

# 1. Two ideas you need first

**lvalue vs rvalue: does it have a name?**

```cpp
Cloud c("a");          // c           → lvalue  (has a name, you can use it again)
Cloud("b");            // Cloud("b")  → rvalue  (a temporary that dies at the ;)
makeCloud();           // returns by value → rvalue
std::move(c);          // → rvalue    (still c, but marked "I'm done with it")
```

Overload resolution picks the **copy** overload (`const T&`) for lvalues and the **move** overload (`T&&`) for rvalues. That's the entire mechanism behind move semantics.

**`std::move` moves nothing.** It's a cast (`static_cast<T&&>`). It only makes the *next* operation choose the move overload. If nothing takes the rvalue, nothing happens. A `const` object can't be moved from: `std::move(constObj)` silently picks the copy constructor.

More on reference binding: [references.md §3](references.md#3-lvalue-and-rvalue-references).

# 2. The six special member functions

```cpp
class T {
public:
    T();                              // default constructor
    ~T();                             // destructor
    T(const T& other);                // copy constructor     NEW object from an lvalue
    T& operator=(const T& other);     // copy assignment      EXISTING object from an lvalue
    T(T&& other) noexcept;            // move constructor     NEW object from an rvalue
    T& operator=(T&& other) noexcept; // move assignment      EXISTING object from an rvalue
};
```

Two questions decide which one runs:

|  | source is an **lvalue** | source is an **rvalue** |
|---|---|---|
| target is **being created** | copy constructor | move constructor (or **elided**, §9) |
| target **already exists** | copy assignment | move assignment (never elided, §11) |

`T b = a;` creates `b`, so it calls the **constructor** even though it's written with `=`. Only `b = a;` on an existing `b` is assignment.

**What the compiler generates for you** if you don't declare it:

| You declare... | default ctor | copy ctor / copy assign | move ctor / move assign | destructor |
|---|---|---|---|---|
| nothing | ✅ | ✅ | ✅ | ✅ |
| any constructor | ❌ | ✅ | ✅ | ✅ |
| destructor | ✅ | ✅ (deprecated) | ❌ not declared → rvalues **copy** | — |
| copy ctor or copy assign | ✅ / ❌ (ctor) | the other one ✅ (deprecated) | ❌ not declared → rvalues **copy** | ✅ |
| move ctor or move assign | ✅ / ❌ (ctor) | ❌ **deleted** | the other one ❌ | ✅ |

The trap is in the middle rows. Adding just a destructor (for logging, say) silently removes the moves, and every "move" becomes a copy without any error. Hence the Rule of 5 (§6).

![special member functions](diagrams/uml_diagrams/special-member-functions.png "special member functions")

`= default` / `= delete` mechanics: [default_constructors_=default_0_delete.md](default_constructors_=default_0_delete.md).

# 3. Shallow copy vs deep copy

The running example is a trajectory buffer that owns a raw heap array:

```cpp
class Trajectory {
public:
    Trajectory() = default;
    explicit Trajectory(std::size_t n) : size_{n}, data_{new double[n]} {}
    ~Trajectory() { delete[] data_; }
    // copy / move: §4, §5
private:
    std::size_t size_ = 0;
    double*     data_ = nullptr;
};
```

The compiler-generated copy copies **member by member**, so it copies the pointer value, not the buffer. That's a **shallow copy**:

```
   src                         dst (shallow copy)
   ┌───────────┐               ┌───────────┐
   │ size=3    │               │ size=3    │
   │ data ────►│ [a][b][c]  ◄──│──── data  │
   └───────────┘               └───────────┘
```

The first destructor frees the buffer, which leaves the other object dangling. The second destructor frees it again: a double free. A **deep copy** allocates its own buffer:

```
   src                         dst (deep copy)
   ┌───────────┐               ┌───────────┐
   │ size=3    │               │ size=3    │
   │ data ────►│ [a][b][c]     │ data ────►│ [a][b][c]
   └───────────┘               └───────────┘
```

Classes built from `std::vector`, `std::string`, `std::unique_ptr` and so on don't have this problem, because every member copies itself correctly (Rule of 0, §6).

# 4. Copy constructor and copy assignment

**Copy constructor:** builds a **new** object from an lvalue.

```cpp
Trajectory::Trajectory(const Trajectory& other)
    : size_{other.size_}, data_{new double[other.size_]} {
    std::copy(other.data_, other.data_ + size_, data_);
}
```

It runs on:

```cpp
Trajectory a(10);
Trajectory b = a;            // copy-initialization (a ctor, not assignment)
Trajectory c(a);             // direct-initialization
f(a);                        // void f(Trajectory t): pass an lvalue by value
v.push_back(a);              // container insertion of an lvalue
auto lam = [a] {};           // lambda capture by value
```

On `return`, the copy is usually elided or turned into a move (§10).

**Copy assignment:** overwrites an **existing** object. It has to release what the object already owns.

```cpp
Trajectory& Trajectory::operator=(const Trajectory& other) {
    if (this == &other) return *this;            // self-assignment guard
    delete[] data_;                              // release the old resource
    size_ = other.size_;
    data_ = new double[size_];                   // ⚠ if this throws, *this is already broken
    std::copy(other.data_, other.data_ + size_, data_);
    return *this;
}
```

This works, but it isn't exception-safe: if `new` throws, the old buffer is already gone. Copy-and-swap (§7) fixes that.

# 5. Move constructor and move assignment

**Move constructor:** builds a new object by **stealing** an rvalue's resource. It copies three fields and allocates nothing.

```cpp
Trajectory::Trajectory(Trajectory&& other) noexcept
    : size_{other.size_}, data_{other.data_} {
    other.size_ = 0;
    other.data_ = nullptr;   // critical: otherwise both destructors free the same buffer
}
```

```
COPY  b = a                          MOVE  b = std::move(a)
 a: [ptr ─→ heap block 1]             a: [ptr = nullptr, size 0]   ← emptied
 b: [ptr ─→ heap block 2 (new)]       b: [ptr ─→ heap block 1]     ← same block
     O(n): allocate + copy                O(1): the heap block never moves
```

**Move assignment:** releases the old resource, then steals.

```cpp
Trajectory& Trajectory::operator=(Trajectory&& other) noexcept {
    if (this == &other) return *this;
    delete[] data_;
    size_ = other.size_;   data_ = other.data_;
    other.size_ = 0;       other.data_ = nullptr;
    return *this;
}
```

```cpp
Trajectory b = std::move(a);   // move ctor:   b is new
b = std::move(c);              // move assign: b already exists
b = Trajectory(20);            // move assign from a temporary
```

The source is left **valid but unspecified**: you may assign to it or destroy it, but don't read it. A moved-from `unique_ptr` is guaranteed to be `nullptr`. Short strings (about 15 characters in libstdc++) live inside the object (SSO), so moving them just copies the bytes.

# 6. Rule of 0 / Rule of 3 / Rule of 5

| Rule | What it says | When |
|---|---|---|
| **Rule of 0** | Declare **none** of the five. | Members are RAII types (`vector`, `string`, `unique_ptr`) that already copy, move and destroy themselves correctly. **The default choice.** |
| **Rule of 3** (C++98) | If you declare any of {destructor, copy ctor, copy assign}, declare all three. | Legacy code. |
| **Rule of 5** (C++11) | If you declare any of {destructor, copy ctor, copy assign, move ctor, move assign}, declare all five. | The class directly owns a non-RAII resource (raw pointer, `FILE*`, fd, GPU handle). |

Why: the generated versions are correct exactly when member-wise copy, move and destroy are correct. A raw owning pointer breaks that, and the table in §2 shows that writing *one* special member silently changes which others exist.

```cpp
class Trajectory { std::vector<double> data_; };   // Rule of 0: all five are correct and free
```

To get some but not others, say so explicitly:

```cpp
class MoveOnly {
public:
    MoveOnly(const MoveOnly&)            = delete;
    MoveOnly& operator=(const MoveOnly&) = delete;
    MoveOnly(MoveOnly&&) noexcept            = default;
    MoveOnly& operator=(MoveOnly&&) noexcept = default;
};
```

# 7. Copy-and-swap idiom

One assignment operator that covers both copy **and** move assignment, is exception-safe and handles self-assignment:

```cpp
class Trajectory {
public:
    Trajectory& operator=(Trajectory other) noexcept {   // by VALUE: lvalue arg → copy ctor, rvalue arg → move ctor (or elided)
        swap(*this, other);                              // swap pointers, can't throw
        return *this;
    }                                                    // other (now holding the OLD data) is destroyed here
    friend void swap(Trajectory& a, Trajectory& b) noexcept {
        using std::swap;
        swap(a.size_, b.size_);
        swap(a.data_, b.data_);
    }
};
```

- The copy happens **while building the parameter**, before the body runs. If it throws, `*this` is untouched: the **strong exception guarantee**.
- Called with an rvalue, the parameter is move-constructed, or built in place when the argument is a prvalue (case A4 in §10). One function handles both kinds of assignment.
- Self-assignment is safe because the parameter is an independent copy.

The cost: copy assignment can no longer reuse the existing buffer's capacity. Demo: [`src/copy_and_swap.cpp`](../src/copy_and_swap.cpp).

# 8. noexcept on moves

## What `noexcept` means

`noexcept` is a **promise**: "this function never throws". The compiler doesn't check it. If an exception escapes anyway, the program calls `std::terminate()` right there, with no unwinding to the caller. So only promise what you can keep.

## Why it matters: vector reallocation

When a `std::vector` grows, it allocates a bigger buffer and has to carry the old elements over. Suppose it **moves** them and the move of element #500 throws:

- Elements 0 to 499 were already moved, so the old buffer has been emptied out.
- The new buffer is only half filled.
- There is no way back, and the vector's contents are lost.

If it **copies** instead and copy #500 throws, the old buffer is untouched. The vector throws away the new buffer and everything is as before. That is the **strong exception guarantee** that `push_back` promises.

So the library follows this rule (via `std::move_if_noexcept`):

> **Move the elements only if the move constructor is `noexcept`** (or the type can't be copied at all). **Otherwise copy them.**

Measured (`V6`/`V7` in the demo):

```
noexcept move, growing to 3:    move c0 | move c0, move c1
move NOT noexcept:              COPY x0 | COPY x0, COPY x1
```

A missing `noexcept` silently turns every reallocation into deep copies. Besides `vector`, `std::swap` and other containers make the same choice. The speed gain from the compiler omitting unwinding code is small; **picking move instead of copy is the real win.**

## Where to put it

| Function | `noexcept`? | Why |
|---|---|---|
| Move constructor and move assignment | **Yes, always** | They only take over pointers and allocate nothing, so they can't fail. |
| `swap` | **Yes** | Swaps pointers. Copy-and-swap (§7) relies on it. |
| Destructor | Already implicitly `noexcept` | Throwing during stack unwinding means `terminate`. See [exception_handling.md](exception_handling.md#why-destructors-must-be-noexcept). |
| `= default` special members | Added automatically | When all members' versions are `noexcept`. |
| Anything that **allocates** (`new`, `push_back`, building a `string`, copy constructors) | **No** | It can throw `std::bad_alloc`. Let it propagate. |
| Simple getters (`int width() const`) | Optional | Correct, but it rarely changes anything. |

⚠ A common mix-up: "allocating memory is dangerous, so mark it `noexcept`" is **backwards**. Allocation **can throw**, so it must **not** be `noexcept`. Moves are `noexcept` *because* they don't allocate.

- **If unsure, don't.** A wrong `noexcept` is worse than a missing one.
- **Best of all: Rule of 0.** Members like `vector`, `string` and `unique_ptr` already have `noexcept` moves, so the compiler-generated ones are `noexcept` too.

## Traps that silently remove the noexcept move

```cpp
struct Logged { std::vector<int> d; ~Logged() {} };
// user-declared destructor → no implicit move ctor → "move" uses the copy ctor,
// which allocates → std::is_nothrow_move_constructible_v<Logged> == false

struct Buf {
    std::vector<int> data;
    Buf(const Buf&& o) { data = std::move(o.data); }   // ❌ const&&
};
// o.data is const → std::move gives const vector&& → binds to COPY assignment.
// Measured: the source still has all its elements afterwards.
```

Correct form: `T(T&& o) noexcept : member(std::move(o.member)) {}`. Better still, `T(T&&) noexcept = default;`. If you declare any move, also `= default` the copies, because declaring a move **deletes** them (§6).

## Check it at compile time

```cpp
static_assert(std::is_nothrow_move_constructible_v<Pose>);   // fails the build if vector would copy
static_assert(noexcept(Pose(std::declval<Pose>())));         // same check with the noexcept operator
```

Conditional `noexcept`, as used in generic code ("noexcept if T's move is"):

```cpp
template <class T>
struct Wrapper {
    T t;
    Wrapper(Wrapper&& o) noexcept(std::is_nothrow_move_constructible_v<T>)
        : t(std::move(o.t)) {}
};
```

Interview one-liner: *"I mark move operations `noexcept` so `vector` moves instead of copying on reallocation. Without it, it falls back to copying to keep the strong exception guarantee."*

## Practice

**N1.** When `v` reallocates, does it move or copy the existing `Pose`s? What one-word fix would you make?

```cpp
struct Pose {
    std::vector<double> cov;
    Pose() = default;
    Pose(const Pose&) = default;
    Pose(Pose&& o) : cov(std::move(o.cov)) {}   // hand-written
};
std::vector<Pose> v;
for (int i = 0; i < 1000; ++i) v.push_back(Pose{});
```

<details><summary>Answer</summary>

It **copies**: the move constructor isn't `noexcept`, so `move_if_noexcept` picks the copy constructor, and every `cov` vector is deep-copied on each growth. Measured with 3 pushes: `move move COPY move COPY COPY` (each push itself moves the temporary; reallocations copy). Fix: add `noexcept`, giving `move move move move move move`. Even better, delete the hand-written move entirely (Rule of 0).
</details>

**N2.** `noexcept` or not, and why?

```cpp
class Grid {
    std::vector<int> cells_;
    int w_, h_;
public:
    Grid(int w, int h);                  // (a) allocates w*h cells
    Grid(Grid&& o);                      // (b)
    Grid& operator=(Grid&& o);           // (c)
    int width() const;                   // (d)
    void resize(int w, int h);           // (e)
    friend void swap(Grid& a, Grid& b);  // (f)
    ~Grid();                             // (g)
};
```

<details><summary>Answer</summary>

- (a) **No.** It allocates and can throw `bad_alloc`.
- (b), (c) **Yes.** They take over the vector's buffer and copy two ints. Best: `= default` and nothing else, since `Grid` follows the Rule of 0 and the defaults are already `noexcept` (`static_assert` confirmed).
- (d) Optional (yes is correct). Rarely matters.
- (e) **No.** It reallocates.
- (f) **Yes.** It swaps pointers and ints.
- (g) Already `noexcept` implicitly. Don't write `~Grid()` at all: declaring it removes the implicit moves.
</details>

**N3.** Why is this "move" constructor wrong? (Four problems.)

```cpp
struct Buffer {
    std::vector<int> data;
    ~Buffer() { std::cout << "bye\n"; }
    Buffer(const Buffer&& other) { data = std::move(other.data); }
    Buffer() = default;
};
```

<details><summary>Answer</summary>

1. `const Buffer&&`: you can't move from const, so `data` is **copied**.
2. It assigns in the body instead of the initializer list: first default-construct, then assign.
3. There's no `noexcept`, so `vector<Buffer>` copies on growth.
4. Declaring a move constructor deletes the copy constructor and copy assignment, and no move assignment is generated, so `b2 = b1;` and `b2 = std::move(b1);` both fail to compile.

Fix: `= default` all five, with `noexcept` on the two moves.
</details>

# 9. Copy elision: what it is

Copy elision means the compiler builds the object **directly at its final address**. The copy or move constructor never runs, and neither does the destructor of the intermediate object. It applies only when a **new object is being created** (initialization, return, by-value parameter, `throw`), never to assignment (§11).

How it works on return: the caller reserves space for the result and passes the function a hidden pointer to it, and the function builds its result right there.

```cpp
Cloud a() { return Cloud("x"); }
Cloud v = a();
```

```
elision OFF (C++14, -fno-elide-constructors)      C++17
  ctor  x  in a()'s frame                           ctor x  directly at v's address
  move  → hidden return slot,  dtor                 (one object, nothing else)
  move  → v,                   dtor
```

Order of preference: **elision (free) > move (cheap) > copy (expensive)**.

- **RVO** (return a temporary): **guaranteed** since C++17. A prvalue like `Cloud("x")` isn't an object yet, only a recipe for making one. The object is materialized once, wherever it finally lands. These cases even compile when the copy and move constructors are deleted.
- **NRVO** (return a named local): **optional**. A named variable really is an object. The compiler *may* place it in the caller's storage from the start, but it doesn't have to.

On every `return expr;` the compiler goes down this ladder:

```
1. expr is a prvalue (a temporary)?                       → elided, guaranteed
2. expr names the one local returned on every path?       → elided if the compiler does NRVO
3. expr is the PLAIN NAME of a local or a parameter
   (by value, or T&& since C++20)?                        → implicit MOVE (it's about to die)
4. anything else                                          → COPY
```

Step 3 is why `return local;` never needs `std::move`. Step 4 catches everything that is *not* a plain name: `a ? b : c`, `p.first`, `*ptr`, `arr[i]`, members, references.

# 10. The cases, measured

```cpp
Cloud rvo()            { return Cloud("rvo"); }
Cloud chain()          { return rvo(); }
void  sink(Cloud c);
Cloud nrvo()           { Cloud c("nrvo"); return c; }
Cloud twoNames(bool b) { Cloud a("a"), c("c"); if (b) return a; return c; }
Cloud param(Cloud c)   { return c; }
Cloud rref(Cloud&& c)  { return c; }
Cloud ternary(bool b)  { Cloud a("ta"), c("tc"); return b ? a : c; }
Cloud pairMember()     { Two p; return p.first; }        // struct Two { Cloud first, second; }
Cloud constRef(const Cloud& c) { return c; }
Cloud pessimized()     { Cloud c("pess"); return std::move(c); }
```

| | Case | Code | Output (g++ 13) |
|---|---|---|---|
| **A. Guaranteed** | A1 return a temporary | `return Cloud("rvo");` | ctor |
| | A2 chained prvalues | `return rvo();` | ctor |
| | A3 initialize from a temporary | `Cloud x = Cloud("a3");` | ctor |
| | A4 temporary into a by-value parameter | `sink(Cloud("a4"));` | ctor |
| **B. Optional** | B1 NRVO, one named local | `Cloud c; return c;` | ctor (MSVC Debug: ctor + **move**) |
| | B2 throw a local | `throw c;` | ctor + **move** (allowed to elide; g++ and MSVC don't) |
| **C. Not elided → move** | C1 two locals, chosen at runtime | `if (b) return a; return c;` | move |
| | C2 by-value parameter | `return c;` | move (parameters are never elided: the caller built them) |
| | C3 `Cloud&&` parameter | `return c;` | move in C++20, **COPY** in C++17 |
| **C'. Not elided → copy** | C4 ternary | `return b ? a : c;` | **COPY** ⚠ |
| | C5 member of a local | `return p.first;` | **COPY** ⚠ |
| | C6 something you don't own | `const Cloud&` param, member, global | COPY (correct) |
| **D. Made worse by `std::move`** | D1 | `return std::move(c);` | ctor + **move**, even at `-O2` |
| | D2 | `Cloud x = std::move(Cloud("d2"));` | ctor + **move** instead of guaranteed elision |

- **A.** Since C++17 there is no temporary to copy, so chaining (A2) still prints a single `ctor`.
- **B.** Compilers elide B1 in the simple case. g++ and clang do it even at `-O0`. MSVC 2019 does it only in optimized builds (`/O2`), so Debug shows a move. `-fno-elide-constructors` makes g++ show the move too, while A1 to A4 stay elided because they're guaranteed.
- **C vs C'.** C4 is the surprising one: it looks like C1 but silently copies, because `b ? a : c` is an expression, not a name. C5 is the same: `p.first` is not the name of a local, even though `p` dies.
- **D.** `std::move(c)` turns "the name of a local" into a cast expression. That switches NRVO off and **forces** a move. g++ and clang flag both with `-Wpessimizing-move`.

# 11. Elision vs assignment: which function runs on `=`

Elision only ever saves a **constructor**. If the target already exists, the value has to go through an assignment operator:

| | Code | Output |
|---|---|---|
| E1 | `Cloud z = y;` | COPY **ctor** (creating `z`, despite the `=`) |
| E2 | `x = y;` | COPY assign |
| E3 | `x = std::move(y);` | move assign |
| E4 | `x = rvo();` | ctor + **move assign** |
| E5 | `x = Cloud("e5");` | ctor + move assign |
| E6 | `sink(x);` | COPY ctor (the parameter is a new object) |
| E7 | `sink(std::move(x));` | move ctor |

E4 vs A1 is the key comparison: `Cloud x = rvo();` costs one constructor, while `x = rvo();` costs a constructor plus a move assignment. So:

- **Prefer initializing to assigning:** declare the variable where you have its value (`auto x = make();`), not `Cloud x; ... x = make();`.
- In a loop, assignment can still be the better choice: `buf = next();` may reuse `buf`'s existing capacity, while a fresh object allocates again.
- A class without a move assignment operator (for example one with a user-declared destructor, §2) turns E4 and E5 into **copy** assignments.

# 12. When to write std::move

Use `std::move` to say "I'm done with this **named** object, and the compiler can't know that". Never on `return local;` or on a temporary.

| Situation | Write |
|---|---|
| return a local or a by-value parameter | `return x;` (D1 if you add `std::move`) |
| return one of two locals | `if (b) return a; return c;`, or `return b ? std::move(a) : std::move(c);` (C4 → C1) |
| return part of a local | `return std::move(p.first);` (C5) |
| return a **member** you're giving away (take/release) | `return std::move(m_);` |
| pass a local to a sink parameter (`void store(T t)`) | `store(std::move(obj));` (E7) |
| store a by-value parameter in a member | `: member_(std::move(param))` |
| insert into a container when you're done with the object | `v.push_back(std::move(obj));` |
| a temporary (`f(T{})`, `v.push_back(makeT())`) | nothing: it's already an rvalue (D2) |
| something you don't own: a `const T&` parameter, a member you keep, a global | **never**: the owner would be left with an emptied object (C6) |

# 13. Move-only types and containers

**`unique_ptr` has no copy constructor,** so step 4 of the ladder in §9 becomes a **compile error** instead of a silent copy:

```cpp
std::unique_ptr<Sensor> make() {
    auto l = std::make_unique<Lidar>();
    return l;                        // ✅ implicit move, even Lidar → Sensor
}
std::unique_ptr<int> f(bool b) { auto a = ..., c = ...; return b ? a : c; }
                                     // ❌ use of deleted function unique_ptr(const unique_ptr&)
struct H { std::unique_ptr<int> m;
           std::unique_ptr<int> get() { return m; } };  // ❌ same error; give it away with std::move(m)
```

Returning a `unique_ptr` by value is the standard factory: only the handle (one pointer) is elided or moved, and the heap object stays where it is. Return `shared_ptr` by value too, never by reference. Function signatures for smart pointers: [passing_returning_smart_pointers_to_from_functions.md](passing_returning_smart_pointers_to_from_functions.md).

**Containers** (measured with `reserve`, so no reallocation):

| Call | Output |
|---|---|
| `v.push_back(c);` | COPY (lvalue) |
| `v.push_back(std::move(c));` | move |
| `v.push_back(Cloud("t"));` | ctor + move (the parameter is a reference, so nothing is elided) |
| `v.emplace_back("e", 3);` | ctor only: built inside the vector |
| `v.emplace_back(Cloud("t"));` | ctor + move: **no better than push_back** |

`emplace_back` only helps when you pass constructor **arguments**. For reallocation and `noexcept`, see §8 and [vector.md](vector.md#emplace_back-vs-push_back).

# 14. Common mistakes

```cpp
return std::move(local);                  // ❌ blocks NRVO (D1). Write: return local;
Cloud x = std::move(Cloud("t"));          // ❌ blocks guaranteed elision (D2)
return flag ? a : b;                      // ❌ silent copy (C4), or an error for unique_ptr
const Cloud c = load(); v.push_back(std::move(c));   // ❌ silent COPY: you can't move from const
~Cloud() { log(); }                       // ❌ alone, this removes the implicit moves (§2)
Cloud(Cloud&&) { ... }                    // ❌ missing noexcept: vector copies on growth (§8)
Cloud(const Cloud&& o) { ... }            // ❌ const&&: members can't be moved from, so they're copied (§8)
const std::string& name() { std::string s; return s; }  // ❌ dangling reference; return by value
T&& make() { T t; return std::move(t); }  // ❌ dangling rvalue reference; return T by value
obj = std::move(other); other.size();     // ❌ reading a moved-from object
```

Not a mistake: `const std::string& f = getName();` where `getName()` returns **by value**. Binding a `const&` to a temporary extends the temporary's lifetime to match the reference.

# 15. Check it yourself, demos, see also

- Give the class special members that print (as `Cloud` does in the demo) and count the lines.
- `-Wpessimizing-move` (g++, clang) flags D1 and D2. `-Wredundant-move` flags `std::move` that does nothing.
- `-fno-elide-constructors` turns off optional elision (B1) so you can see the moves it was hiding. Guaranteed elision (A) still happens.
- [Compiler Explorer](godbolt.md) shows whether a copy constructor is called.

Demos:

```sh
cmake --build build --target RVO_NRVO_copy_elision copy_constructor_move_constructor copy_and_swap special_member_functions
```

- [`src/RVO_NRVO_copy_elision.cpp`](../src/RVO_NRVO_copy_elision.cpp): every case in §8 and §10 to §13
- [`src/copy_constructor_move_constructor.cpp`](../src/copy_constructor_move_constructor.cpp): copy vs move on a heap-owning class
- [`src/copy_and_swap.cpp`](../src/copy_and_swap.cpp): §7
- [`src/class/special_member_functions.cpp`](../src/class/special_member_functions.cpp): all six special members, with destructor order
- [`src/shallow_copy_deep_copy.cpp`](../src/shallow_copy_deep_copy.cpp): §3

See also:

- [move_semantics_drill.md](move_semantics_drill.md): interview recap with quizzes
- [references.md §3](references.md#3-lvalue-and-rvalue-references): `T&`, `const T&`, `T&&` binding rules
- [forward.md](forward.md): forwarding references and `std::forward`
- [cppreference: copy elision](https://en.cppreference.com/w/cpp/language/copy_elision), [Howard Hinnant: special members](https://howardhinnant.github.io/)
