# Copy Elision, std::move, lvalue / rvalue: the practical version

What actually happens when you `return` an object, pass it to a function or put it in a container, and when you should write `std::move`. Every output below comes from [`src/RVO_NRVO_copy_elision.cpp`](../src/RVO_NRVO_copy_elision.cpp) (g++, C++20, `-O2`).

- [1. Three ideas you need](#1-three-ideas-you-need)
- [2. What the compiler does on `return`](#2-what-the-compiler-does-on-return)
- [3. The cases, measured](#3-the-cases-measured)
- [4. When to write `std::move`](#4-when-to-write-stdmove)
- [5. Move-only types: unique_ptr turns silent copies into errors](#5-move-only-types-unique_ptr-turns-silent-copies-into-errors)
- [6. Containers: push_back, emplace_back, noexcept](#6-containers-push_back-emplace_back-noexcept)
- [7. Common mistakes](#7-common-mistakes)
- [8. Check it yourself](#8-check-it-yourself)
- [9. See also](#9-see-also)

---

# 1. Three ideas you need

**lvalue vs rvalue, the practical test:** *does it have a name?*

```cpp
Cloud c("a");          // c           → lvalue  (has a name, you can use it again)
Cloud("b");            // Cloud("b")  → rvalue  (temporary, dies at the ;)
makeCloud();           // returns by value → rvalue
std::move(c);          // → rvalue    (c, but marked "I'm done with it")
```

Overload resolution picks the **copy** constructor for lvalues and the **move** constructor for rvalues. That's the whole mechanism.

**`std::move` moves nothing.** It's a cast (`static_cast<T&&>`). It makes the *next* operation choose the move overload. If nothing takes an rvalue afterwards, nothing happens.

**Copy elision means not even a move.** The compiler builds the object directly in its final place (the caller's variable), so no copy or move constructor runs at all:

- **RVO** (return a temporary: `return Cloud("x");`) is **guaranteed** since C++17.
- **NRVO** (return a named local: `Cloud c; ...; return c;`) is optional, but every compiler does it in the simple case.

Order of preference: **elision (free) > move (cheap) > copy (expensive)**.

# 2. What the compiler does on `return`

```
return <expr>;
  1. Can it elide (RVO/NRVO)?                       → 0 copies, 0 moves
  2. Else, is <expr> just the NAME of a local
     variable or a by-value parameter?              → implicit move (no std::move needed)
  3. Else                                           → copy
```

Step 2 is why `return local;` never needs `std::move`: the compiler already treats a returned local as an rvalue, because it's about to die. Step 3 catches everything that is *not* a plain name: members, ternaries, `*ptr`, `arr[i]`.

# 3. The cases, measured

```cpp
Cloud rvo()            { return Cloud("rvo"); }
Cloud nrvo()           { Cloud c("nrvo"); return c; }
Cloud pessimized()     { Cloud c("pess"); return std::move(c); }
Cloud twoNames(bool b) { Cloud a("a"), c("c"); if (b) return a; return c; }
Cloud param(Cloud c)   { return c; }
Cloud ternary(bool b)  { Cloud a("ta"), c("tc"); return b ? a : c; }
struct Holder { Cloud m; Cloud bad() { return m; } Cloud take() { return std::move(m); } };
```

| # | Code | Output | Why |
|---|---|---|---|
| 1 | `return Cloud("rvo");` | ctor | RVO (guaranteed) |
| 2 | `Cloud c; return c;` | ctor | NRVO |
| 3 | `return std::move(c);` | ctor + **move** | `std::move(c)` is no longer a plain name, so NRVO is off. g++ warns `-Wpessimizing-move` |
| 4 | `if (b) return a; return c;` | ctor ×2 + move | two candidates, so no NRVO; still a plain name, so implicit move |
| 5 | `return param;` | move | parameters are never elided, but they're implicitly moved |
| 6 | `return b ? a : c;` | **COPY** ⚠ | a ternary isn't a name, so there's no implicit move |
| 7a | `return m;` (member) | **COPY** ⚠ | members aren't implicitly moved; the object still owns them |
| 7b | `return std::move(m);` | move | the correct use of `std::move` on return |

Rows 6 and 7a are the ones that bite: they compile without a warning and silently deep-copy.

# 4. When to write `std::move`

**Rule:** write `std::move` when you hand over **a name you still have** and you're done with it. Don't write it where the compiler already knows the object is dying.

| Situation | Write |
|---|---|
| return a local | `return x;` (no `std::move`) |
| return a by-value parameter | `return p;` (no `std::move`) |
| return a **member** you're giving away | `return std::move(m_);` |
| return one of two locals | `if (b) return a; return c;` (instead of a ternary) |
| pass to a sink parameter (`void store(T t)`) | `store(std::move(obj));` |
| store a by-value parameter in a member | `member_ = std::move(param);` or `: member_(std::move(param))` |
| insert into a container when you're done with the object | `v.push_back(std::move(obj));` |
| a temporary (`f(T{})`, `v.push_back(makeT())`) | nothing, it's already an rvalue |

After `std::move(x)` has been *used* by a move, `x` is "valid but unspecified". You may assign to it or destroy it, but don't read it. A moved-from `unique_ptr` is guaranteed to be `nullptr`.

# 5. Move-only types: unique_ptr turns silent copies into errors

`unique_ptr` has no copy constructor, so step 3 of the ladder becomes a **compile error** instead of a silent copy:

```cpp
std::unique_ptr<Sensor> make() {
    auto l = std::make_unique<Lidar>();
    return l;                       // ✅ implicit move, even Lidar → Sensor
}
std::unique_ptr<int> f(bool b) { auto a = ..., c = ...; return b ? a : c; }
                                    // ❌ error: use of deleted function unique_ptr(const unique_ptr&)
struct H { std::unique_ptr<int> m;
           std::unique_ptr<int> get() { return m; } };
                                    // ❌ the same error; use `return std::move(m);` to give it away
```

What happens to the heap object when you return a `unique_ptr`? Nothing. Only the *handle* (one pointer) is elided or moved into the caller. The old handle is left `nullptr`, so its destructor frees nothing. That's why returning `unique_ptr` by value is the standard factory. More in [passing_returning_smart_pointers_to_from_functions.md](passing_returning_smart_pointers_to_from_functions.md).

# 6. Containers: push_back, emplace_back, noexcept

Measured with `reserve` already called (so no reallocation):

| Call | Output |
|---|---|
| `v.push_back(c);` | **COPY** (`c` is an lvalue) |
| `v.push_back(std::move(c));` | move |
| `v.push_back(Cloud("t", 2));` | ctor + move |
| `v.emplace_back("e", 3);` | ctor only: the arguments are forwarded, and the object is built inside the vector |
| `v.emplace_back(Cloud("t", 4));` | ctor + move: **no better than push_back** |

`emplace_back` only helps when you pass **constructor arguments**, not an object.

**Reallocation** (no `reserve`) moves *every* existing element to the new buffer, whichever insert function you used. If the move constructor is **not `noexcept`**, `std::vector` **copies** them instead (to keep the strong exception guarantee). So mark hand-written moves `noexcept`, or follow the Rule of Zero. Details and invalidation rules are in [vector.md](vector.md#emplace_back-vs-push_back).

# 7. Common mistakes

```cpp
return std::move(local);                 // ❌ blocks NRVO; write: return local;
const std::string& name() { std::string s = "x"; return s; }   // ❌ dangling ref; return by value
T&& make() { T t; return std::move(t); } // ❌ dangling rvalue ref; return T by value
const Cloud c = load(); v.push_back(std::move(c));  // ❌ silently COPIES: you can't move from const
return flag ? a : b;                     // ❌ copy (or error for unique_ptr); use if/else
obj = std::move(other); other.size();    // ❌ using a moved-from object
```

Not a mistake: `const std::string& f = getName();` where `getName()` **returns by value**. Binding a const reference to a returned temporary extends the temporary's lifetime to match the reference.

# 8. Check it yourself

- Give the class a copy/move constructor that prints (see the demo) and count the lines.
- `-Wpessimizing-move` (g++ and clang) flags `return std::move(local)`.
- `-fno-elide-constructors` turns off *optional* elision (NRVO), so you can see the moves it was hiding. Guaranteed RVO still happens.
- [Compiler Explorer](godbolt.md) shows whether a copy constructor is called in the assembly.

# 9. See also

- [move_semantics_drill.md](move_semantics_drill.md): one-page recap with quizzes (interview prep)
- [references.md §3](references.md#3-lvalue-and-rvalue-references): the reference binding rules (`T&`, `const T&`, `T&&`)
- [copy_constructor_move_constructor.md](copy_constructor_move_constructor.md): writing copy/move constructors, Rule of 0/3/5, `noexcept`
- [passing_returning_smart_pointers_to_from_functions.md](passing_returning_smart_pointers_to_from_functions.md): function signatures for `unique_ptr` / `shared_ptr`
- [vector.md](vector.md#emplace_back-vs-push_back): `push_back` vs `emplace_back`, reallocation
- [cppreference: copy elision](https://en.cppreference.com/w/cpp/language/copy_elision)
