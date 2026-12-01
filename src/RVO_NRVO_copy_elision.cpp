// Demo for docs/copy_elision.md
//
// Cloud prints on every construction, copy and move, so the output shows
// exactly what ran. Fewer lines than you'd expect = the compiler elided.
//
// Build (from build/): cmake --build . --target RVO_NRVO_copy_elision -j 4
// Run:                 ./Debug/RVO_NRVO_copy_elision
//
// Try: g++ -std=c++20 -Wpessimizing-move ...   (flags case 3)
//      g++ -std=c++20 -fno-elide-constructors ...  (NRVO off; RVO still guaranteed)

#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct Cloud {
    std::string name;
    explicit Cloud(std::string n, int = 0) : name(std::move(n)) { std::cout << "  ctor " << name << "\n"; }
    Cloud(const Cloud& o) : name(o.name) { std::cout << "  COPY " << name << "\n"; }
    Cloud(Cloud&& o) noexcept : name(std::move(o.name)) { std::cout << "  move " << name << "\n"; }
};

// Same, but the move constructor is NOT noexcept -> vector copies on reallocation.
struct CloudNoexceptMissing {
    std::string name;
    explicit CloudNoexceptMissing(std::string n) : name(std::move(n)) {}
    CloudNoexceptMissing(const CloudNoexceptMissing& o) : name(o.name) { std::cout << "  COPY " << name << "\n"; }
    CloudNoexceptMissing(CloudNoexceptMissing&& o) : name(std::move(o.name)) { std::cout << "  move " << name << "\n"; }
};

// --- §3: return cases -------------------------------------------------------
Cloud rvo()            { return Cloud("rvo"); }                    // 1 RVO (guaranteed)
Cloud nrvo()           { Cloud c("nrvo"); return c; }              // 2 NRVO
Cloud pessimized()     { Cloud c("pess"); return std::move(c); }   // 3 blocks NRVO -> move
Cloud twoNames(bool b) { Cloud a("a"), c("c"); if (b) return a; return c; }  // 4 implicit move
Cloud param(Cloud c)   { return c; }                               // 5 implicit move
Cloud ternary(bool b)  { Cloud a("ta"), c("tc"); return b ? a : c; }         // 6 COPY
struct Holder {
    Cloud m{"member"};
    Cloud bad()  { return m; }             // 7a COPY
    Cloud take() { return std::move(m); }  // 7b move
};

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
    std::cout << "--- return ---\n";
    std::cout << "1 return Cloud(...):\n";          Cloud x1 = rvo();
    std::cout << "2 return local:\n";               Cloud x2 = nrvo();
    std::cout << "3 return std::move(local):\n";    Cloud x3 = pessimized();
    std::cout << "4 two different locals:\n";       Cloud x4 = twoNames(true);
    std::cout << "5 return parameter:\n";           Cloud x5 = param(Cloud("p"));
    std::cout << "6 return b ? a : c:\n";           Cloud x6 = ternary(true);
    Holder h;
    std::cout << "7a return member:\n";             Cloud x7 = h.bad();
    std::cout << "7b return std::move(member):\n";  Cloud x8 = h.take();

    auto s = makeSensor();
    std::cout << "unique_ptr factory: " << (s ? "owns a Lidar" : "null") << "\n";

    std::cout << "--- vector (reserved, no reallocation) ---\n";
    {
        std::vector<Cloud> v;
        v.reserve(10);
        Cloud c("lvalue");
        std::cout << "A push_back(c):\n";             v.push_back(c);
        std::cout << "B push_back(std::move(c)):\n";  v.push_back(std::move(c));
        std::cout << "C push_back(Cloud(...)):\n";    v.push_back(Cloud("temp"));
        std::cout << "D emplace_back(args):\n";       v.emplace_back("emplaced", 3);
        std::cout << "E emplace_back(Cloud(...)):\n"; v.emplace_back(Cloud("emp_temp"));
    }

    std::cout << "--- vector reallocation ---\n";
    {
        std::cout << "F noexcept move: old elements are MOVED\n";
        std::vector<Cloud> v;
        for (int i = 0; i < 3; ++i) { std::cout << " [cap " << v.capacity() << "]\n"; v.emplace_back("c" + std::to_string(i)); }
    }
    {
        std::cout << "G move NOT noexcept: old elements are COPIED\n";
        std::vector<CloudNoexceptMissing> v;
        for (int i = 0; i < 3; ++i) { std::cout << " [cap " << v.capacity() << "]\n"; v.emplace_back("x" + std::to_string(i)); }
    }
}
