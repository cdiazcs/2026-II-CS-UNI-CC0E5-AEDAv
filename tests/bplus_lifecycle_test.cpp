#include "../containers/trees/bplus_tree_validator.h"
#include <iostream>
#include <optional>
#include <sstream>
#include <type_traits>

namespace {
Size checks{}, failures{};

void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

auto text(const auto& value) {
    std::ostringstream out;
    out << value;
    return out.str();
}

template <typename Traits>
class Fixture : public BPlusTree<Traits> {
    using Base = BPlusTree<Traits>;
public:
    using Base::Base;
    const auto* root() const { return this->m_root.get(); }
    const auto* first() const { return this->m_firstLeaf; }
    const auto* last() const { return this->m_lastLeaf; }
};

bool independent(const auto* left, const auto* right) {
    if (!left || !right) return left == right;
    if (left == right || left->role() != right->role() ||
        left->childCount() != right->childCount() || left->separatorCount() != right->separatorCount() ||
        left->recordCount() != right->recordCount()) return false;
    for (Index i{}; i < left->childCount(); ++i)
        if (!independent(left->child(i), right->child(i))) return false;
    return true;
}

void lifecycle() {
    using Tree = Fixture<BPlusAscTraits<TX>>;
    for (TX n : {0, 1, 6, 100}) {
        Tree original(3);
        for (TX key = 0; key < n; ++key) original.push_back(key, -key);
        const auto expected = text(original);
        Tree copy(original);
        check(copy.order() == 3 && copy.size() == original.size() && copy.height() == original.height() &&
              text(copy) == expected && &copy.mutex() != &original.mutex() &&
              independent(copy.root(), original.root()) && validateBPlusTree(copy).empty(),
              "copia estructural independiente");
        Tree assigned(8);
        assigned = copy;
        check(assigned.order() == 3 && text(assigned) == expected &&
              independent(assigned.root(), copy.root()), "copia a destino vacío de distinto orden");
        assigned.push_back(200, -80);
        original.push_back(201, -81);
        check(!original.contains(200) && text(copy) == expected && !assigned.contains(201),
              "mutaciones bidireccionales independientes");
        assigned = copy;
        const auto& self = assigned;
        assigned = self;
        check(text(assigned) == expected && validateBPlusTree(assigned).empty(), "asignación repetida y autoasignación");

        const auto* root = copy.root();
        const auto* first = copy.first();
        const auto* last = copy.last();
        const auto* originalMutex = &copy.mutex();
        Tree moved(std::move(copy));
        check(moved.root() == root && moved.first() == first && moved.last() == last &&
              text(moved) == expected && copy.empty() && copy.order() == 3 &&
              &moved.mutex() != originalMutex && validateBPlusTree(copy).empty() &&
              validateBPlusTree(moved).empty(), "movimiento conserva direcciones y deja origen reutilizable");
        copy.push_back(72);
        check(copy.contains(72) && text(moved) == expected, "reinserción tras mover");

        Tree receiver(8);
        const auto* ownMutex = &receiver.mutex();
        receiver = std::move(moved);
        check(receiver.root() == root && receiver.order() == 3 && &receiver.mutex() == ownMutex &&
              moved.empty() && text(receiver) == expected, "movimiento hacia destino vacío");
        assigned.push_back(202);
        assigned = std::move(receiver);
        auto& same = assigned;
        assigned = std::move(same);
        check(!assigned.contains(202) && assigned.root() == root && text(assigned) == expected &&
              receiver.empty() && validateBPlusTree(assigned).empty(), "movimientos consecutivos y automovimiento");
    }

    Tree copy(8);
    {
        Tree origin(3);
        for (TX key = 0; key < 70; ++key) origin.insert(key, key - 50);
        copy = origin;
    }
    check(copy.size() == 70 && copy.find(39)->getRef() == -11 &&
          copy.remove(39) && validateBPlusTree(copy).empty(), "copia sobrevive a destrucción del origen");
}

struct Tracked {
    inline static Size live{};
    inline static std::optional<Size> budget;
    TX key{};
    Tracked() { ++live; }
    explicit Tracked(TX key) : key(key) { ++live; }
    Tracked(const Tracked& other) : key(other.key) {
        if (budget) {
            if (!*budget) throw std::runtime_error("copia instrumentada");
            --*budget;
        }
        ++live;
    }
    ~Tracked() { --live; }
    Tracked& operator=(const Tracked&) = default;
    friend bool operator<(const Tracked& a, const Tracked& b) { return a.key < b.key; }
    friend std::ostream& operator<<(std::ostream& out, const Tracked& value) { return out << value.key; }
};

void exceptions() {
    using Tree = Fixture<BPlusAscTraits<Tracked>>;
    {
        Tree origin(3), destination(8);
        for (TX key = 0; key < 20; ++key) origin.insert(Tracked{key}, -key);
        destination.insert(Tracked{99}, 22);
        const auto old = text(destination);
        const auto source = text(origin);
        const auto* originalRoot = destination.root();
        Size failuresInjected{};
        for (Size budget{}; budget < 200; ++budget) {
            const Size live = Tracked::live;
            Tracked::budget = budget;
            try {
                destination = origin;
                Tracked::budget.reset();
                break;
            } catch (const std::runtime_error&) {
                Tracked::budget.reset();
                ++failuresInjected;
                check(Tracked::live == live && destination.root() == originalRoot && destination.order() == 8 &&
                      text(destination) == old && text(origin) == source, "fallo de copia libera preparación y preserva ambos");
            }
        }
        check(failuresInjected > 20 && destination.order() == 3 && text(destination) == source &&
              validateBPlusTree(origin).empty() && validateBPlusTree(destination).empty(),
              "copia de separadores y hojas instrumentada hasta éxito");
        const auto* incoming = origin.root();
        const Size before = Tracked::live;
        destination = std::move(origin);
        check(Tracked::live < before && origin.empty() && destination.root() == incoming &&
              validateBPlusTree(destination).empty(), "movimiento libera el contenido anterior");
    }
    check(Tracked::live == 0, "todos los registros y separadores se liberan");
}
} // namespace

TX main() {
    lifecycle();
    exceptions();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
