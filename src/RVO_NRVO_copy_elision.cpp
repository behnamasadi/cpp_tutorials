// Demo for docs/copy_move_elision.md (copy elision part, §8-§10)
//
// Cloud prints on every construction, copy and move, so the output shows
// exactly what ran. Fewer lines than you'd expect = the compiler elided.
//
// Build (from build/): cmake --build . --target RVO_NRVO_copy_elision -j 4
// Run:                 ./Debug/RVO_NRVO_copy_elision
//
// Try: g++ -std=c++20 -Wpessimizing-move ...   (flags D1)
//      g++ -std=c++20 -fno-elide-constructors ...  (NRVO off; RVO still guaranteed)

#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct Cloud {
    std::string name;
    explicit Cloud(std::string n, int = 0) : name(std::move(n)) { std::cout << "  ctor " << name << "\n"; }
    Cloud(const Cloud& o) : name(o.name) { std::cout << "  COPY ctor " << name << "\n"; }
    Cloud(Cloud&& o) noexcept : name(std::move(o.name)) { std::cout << "  move ctor " << name << "\n"; }
    Cloud& operator=(const Cloud& o) { name = o.name; std::cout << "  COPY assign " << name << "\n"; return *this; }
    Cloud& operator=(Cloud&& o) noexcept { name = std::move(o.name); std::cout << "  move assign " << name << "\n"; return *this; }
};

// Same, but the move constructor is NOT noexcept -> vector copies on reallocation.
struct CloudNoexceptMissing {
    std::string name;
    explicit CloudNoexceptMissing(std::string n) : name(std::move(n)) {}
    CloudNoexceptMissing(const CloudNoexceptMissing& o) : name(o.name) { std::cout << "  COPY " << name << "\n"; }
    CloudNoexceptMissing(CloudNoexceptMissing&& o) : name(std::move(o.name)) { std::cout << "  move " << name << "\n"; }
};

// --- return / initialization cases (letters match the table in the doc) ----
// A: prvalues -> guaranteed elision (C++17)
Cloud rvo()            { return Cloud("rvo"); }                    // A1
Cloud chain()          { return rvo(); }                           // A2
void  sink(Cloud c)    { (void)c; }                                // A4
// B: named local -> optional elision (NRVO)
Cloud nrvo()           { Cloud c("nrvo"); return c; }              // B1
// C: not elided -> implicit move (plain name of a local / parameter)
Cloud twoNames(bool b) { Cloud a("a"), c("c"); if (b) return a; return c; }  // C1
Cloud param(Cloud c)   { return c; }                               // C2
Cloud rref(Cloud&& c)  { return c; }                               // C3 (C++20: move; C++17: copy)
// C': not elided, not a plain name -> COPY
Cloud ternary(bool b)  { Cloud a("ta"), c("tc"); return b ? a : c; }         // C4
struct Two { Cloud first{"p1"}; Cloud second{"p2"}; };
Cloud pairMember()     { Two p; return p.first; }                  // C5 (same for std::pair)
Cloud constRef(const Cloud& c) { return c; }                       // C6
struct Holder {
    Cloud m{"member"};
    Cloud bad()  { return m; }             // C6 member: COPY (correct, the Holder still owns m)
    Cloud take() { return std::move(m); }  // give it away on purpose: move
};
// D: std::move makes it worse
Cloud pessimized()     { Cloud c("pess"); return std::move(c); }   // D1

// --- §5: unique_ptr ---------------------------------------------------------
struct Sensor { virtual ~Sensor() = default; };
struct Lidar : Sensor {};
std::unique_ptr<Sensor> makeSensor() {
    auto l = std::make_unique<Lidar>();
    return l;                              // implicit move, Lidar -> Sensor
}
// std::unique_ptr<int> f(bool b) { auto a = ..., c = ...; return b ? a : c; }  // compile error
// struct H { std::unique_ptr<int> m; std::unique_ptr<int> get() { return m; } }; // compile error

int main() {
    std::cout << "--- A. guaranteed elision (prvalues) ---\n";
    std::cout << "A1 return Cloud(...):\n";        { Cloud x = rvo(); }
    std::cout << "A2 return rvo():\n";             { Cloud x = chain(); }
    std::cout << "A3 Cloud x = Cloud(...):\n";     { Cloud x = Cloud("a3"); }
    std::cout << "A4 sink(Cloud(...)):\n";         { sink(Cloud("a4")); }

    std::cout << "--- B. optional elision ---\n";
    std::cout << "B1 return local (NRVO):\n";      { Cloud x = nrvo(); }
    std::cout << "B2 throw local:\n";
    try { Cloud c("b2"); throw c; } catch (const Cloud&) {}

    std::cout << "--- C. not elided -> implicit move ---\n";
    std::cout << "C1 two locals:\n";               { Cloud x = twoNames(true); }
    std::cout << "C2 return by-value param:\n";    { Cloud x = param(Cloud("p")); }
    std::cout << "C3 return Cloud&& param:\n";     { Cloud x = rref(Cloud("r")); }

    Cloud keep("keep");
    Holder h;
    std::cout << "--- C'. not elided -> COPY ---\n";
    std::cout << "C4 return b ? a : c:\n";         { Cloud x = ternary(true); }
    std::cout << "C5 return p.first:\n";           { Cloud x = pairMember(); }
    std::cout << "C6 return const Cloud& param:\n";{ Cloud x = constRef(keep); }
    std::cout << "C6 return member:\n";            { Cloud x = h.bad(); }
    std::cout << "   return std::move(member):\n"; { Cloud x = h.take(); }

    std::cout << "--- D. std::move made it worse ---\n";
    std::cout << "D1 return std::move(local):\n";  { Cloud x = pessimized(); }
    std::cout << "D2 Cloud x = std::move(Cloud(...)):\n"; { Cloud x = std::move(Cloud("d2")); }

    std::cout << "--- E. assignment: elision never applies ---\n";
    {
        Cloud x("x"), y("y");
        std::cout << "E1 Cloud z = y;  (a ctor, despite the =)\n";  Cloud z = y;
        std::cout << "E2 x = y;\n";                    x = y;
        std::cout << "E3 x = std::move(y);\n";         x = std::move(y);
        std::cout << "E4 x = rvo();\n";                x = rvo();
        std::cout << "E5 x = Cloud(...);\n";           x = Cloud("e5");
        std::cout << "E6 sink(x);\n";                  sink(x);
        std::cout << "E7 sink(std::move(x));\n";       sink(std::move(x));
    }

    auto s = makeSensor();
    std::cout << "unique_ptr factory: " << (s ? "owns a Lidar" : "null") << "\n";

    std::cout << "--- vector (reserved, no reallocation) ---\n";
    {
        std::vector<Cloud> v;
        v.reserve(10);
        Cloud c("lvalue");
        std::cout << "V1 push_back(c):\n";             v.push_back(c);
        std::cout << "V2 push_back(std::move(c)):\n";  v.push_back(std::move(c));
        std::cout << "V3 push_back(Cloud(...)):\n";    v.push_back(Cloud("temp"));
        std::cout << "V4 emplace_back(args):\n";       v.emplace_back("emplaced", 3);
        std::cout << "V5 emplace_back(Cloud(...)):\n"; v.emplace_back(Cloud("emp_temp"));
    }

    std::cout << "--- vector reallocation ---\n";
    {
        std::cout << "V6 noexcept move: old elements are MOVED\n";
        std::vector<Cloud> v;
        for (int i = 0; i < 3; ++i) { std::cout << " [cap " << v.capacity() << "]\n"; v.emplace_back("c" + std::to_string(i)); }
    }
    {
        std::cout << "V7 move NOT noexcept: old elements are COPIED\n";
        std::vector<CloudNoexceptMissing> v;
        for (int i = 0; i < 3; ++i) { std::cout << " [cap " << v.capacity() << "]\n"; v.emplace_back("x" + std::to_string(i)); }
    }
}
