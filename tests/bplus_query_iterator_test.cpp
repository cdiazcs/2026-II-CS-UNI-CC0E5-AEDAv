#include "../containers/trees/bplus_tree.h"
#include <iostream>
#include <sstream>
#include <string_view>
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

template <typename Traits>
class QueryTree : public BPlusQueryBase<Traits> {
    using Base = BPlusQueryBase<Traits>;
public:
    using Base::Base;
    const auto* root() const { return this->m_root.get(); }
};

template <typename Range>
bool pairs(const Range& range, TX first, TX step, Size count) {
    auto current = range.begin();
    for (Size i{}; i < count; ++i, first += step, ++current) {
        if (current == range.end() || (*current).value() != first || (*current).getRef() != -7 * first)
            return false;
    }
    return current == range.end();
}

template <typename Tree>
bool reversedPairs(const Tree& tree, TX first, TX step, Size count) {
    auto current = tree.rbegin();
    for (Size i{}; i < count; ++i, first += step, ++current) {
        if (current == tree.rend() || (*current).value() != first || (*current).getRef() != -7 * first)
            return false;
    }
    return current == tree.rend();
}

void emptyAndSingleton() {
    QueryTree<BPlusAscTraits<TX>> tree(3);
    check(!tree.find(5) && !tree.contains(5) && tree.rangeSearch(-9, 9).empty(), "consultas sobre vacío");
    check(tree.begin() == tree.end() && tree.rbegin() == tree.rend(), "centinelas de árbol vacío");
    check(tree.insert(0, 0), "inserta una raíz hoja");
    check(tree.find(0) && tree.contains(0) && tree.find(0)->getRef() == 0, "consulta de un registro");
    check(pairs(tree, 0, 1, 1) && reversedPairs(tree, 0, -1, 1), "avances desde hoja de un registro");
    check(pairs(tree.rangeSearch(0, 5), 0, 1, 1) && tree.rangeSearch(-3, 0).empty(),
          "rango dentro de una hoja y exclusión del límite");
    auto copied = tree.find(0);
    auto interval = tree.rangeSearch(-1, 1);
    tree.clear();
    check(copied && copied->value() == 0 && pairs(interval, 0, 1, 1), "resultados independientes de la vida de la hoja");
    check(tree.rbegin() == tree.rend() && tree.begin() == tree.end(), "centinelas tras limpiar");
}

void sparseRanges() {
    QueryTree<BPlusAscTraits<TX>> tree(4);
    for (TX key : {-9, -5, -1}) tree.push_back(key, -7 * key);
    check(tree.height() == 1 && pairs(tree.rangeSearch(-8, 0), -5, 4, 2) &&
          reversedPairs(tree, -1, -4, 3), "rango y recorrido inverso dentro de una sola hoja");
    check(!tree.find(-4) && !tree.contains(-4), "clave ausente entre dos registros");
    tree.push_back(3, -21);
    check(tree.height() == 2 && pairs(tree.rangeSearch(-6, 2), -5, 4, 2),
          "rango cruza exactamente dos hojas con límites inexistentes");
}

template <typename Traits>
void queryOrder(TX sign) {
    QueryTree<Traits> tree(3);
    for (TX key = -20; key <= 20; ++key) tree.push_back(key, -7 * key);
    const auto* root = tree.root();
    const TX separator = root->separator(0);
    const auto found = tree.find(separator);
    check(tree.height() >= 3 && found && tree.contains(separator) &&
          found->value() == separator && found->getRef() == -7 * separator,
          "igualdad con separador multinivel recupera el registro real");
    check(!tree.find(-21) && !tree.find(21) && !tree.contains(-21) && !tree.contains(21),
          "límites ausentes antes y después del árbol");

    auto direct = tree.begin();
    auto duplicate = direct;
    auto reverse = tree.rbegin();
    auto reverseCopy = reverse;
    check(direct == duplicate && reverse == reverseCopy, "copia de iteradores conserva posición");
    ++duplicate;
    ++reverseCopy;
    check(direct != duplicate && reverse != reverseCopy && (*duplicate).value() == -19 * sign &&
          (*reverseCopy).value() == 19 * sign, "avances independientes de la copia");
    check(!tree.insert(-20 * sign, 777) && direct == tree.begin() && reverse == tree.rbegin() &&
          tree.root() == root, "duplicado rechazado y consultas conservan iteradores");
    check(pairs(tree, -20 * sign, sign, 41) && reversedPairs(tree, 20 * sign, -sign, 41),
          "recorridos multinivel completos en ambos sentidos");
    auto end = tree.end();
    auto rend = tree.rend();
    ++end;
    ++rend;
    check(end == tree.end() && rend == tree.rend(), "centinelas normalizados en ambos sentidos");

    check(pairs(tree.rangeSearch(-21 * sign, 21 * sign), -20 * sign, sign, 41), "rango completo con límites ausentes");
    check(pairs(tree.rangeSearch(-5 * sign, 7 * sign), -5 * sign, sign, 12), "rango entre varias hojas, referencias negativas");
    check(pairs(tree.rangeSearch(separator, separator + sign), separator, sign, 1), "incluye separador inicial");
    check(pairs(tree.rangeSearch(separator - 2 * sign, separator), separator - 2 * sign, sign, 2),
          "excluye separador final");
    check(tree.rangeSearch(1, 1).empty() && tree.rangeSearch(5 * sign, -5 * sign).empty() &&
          tree.rangeSearch(30 * sign, 40 * sign).empty(), "rangos equivalentes, invertidos y sin resultados");
    check(tree.root() == root && tree.size() == 41, "consultas preservan estructura y tamaño");
}

struct Magnitude {
    bool operator()(TX a, TX b) const {
        const auto absolute = [](TXX value) { return value < 0 ? -value : value; };
        return absolute(a) < absolute(b);
    }
};

void customAndMixins() {
    QueryTree<BPlusTraits<TX, Magnitude>> tree(3);
    std::istringstream input("[(5,-35),(-3,21),(-1,7),(3,999),(7,-49)]");
    input >> tree;
    std::ostringstream output;
    output << tree;
    check(input && output.str() == "[(-1,7),(-3,21),(5,-35),(7,-49)]", "Readable y Printable solo operan sobre registros");
    auto match = tree.find(3);
    check(match && tree.contains(3) && match->value() == -3 && match->getRef() == 21,
          "equivalencia personalizada conserva valor y referencia originales");
    auto result = tree.rangeSearch(3, -7);
    check(result.size() == 2 && result[0].value() == -3 && result[1].value() == 5 &&
          result[0].getRef() == 21 && result[1].getRef() == -35 && tree.rangeSearch(3, -3).empty(),
          "rango según magnitud");
    Size visited{};
    tree.call([&](const auto&) { ++visited; });
    const auto& found = tree.FirstThat([](const auto& node) { return node.getRef() == -35; });
    check(visited == 4 && found.value() == 5, "Callable y Searchable reutilizan el recorrido");
    std::ostringstream reverse;
    reverse << tree.reversed();
    check(reverse.str() == "[(7,-49),(5,-35),(-3,21),(-1,7)]", "Reversible usa el iterador inverso real");
    match->value() = -11;
    result[0].value() = -13;
    check(tree.contains(3) && tree.find(3)->value() == -3, "las consultas copian nodos y registros");
    std::istringstream replace("[(9,5)]");
    replace >> tree;
    check(replace && tree.size() == 1 && tree.contains(9) && !tree.contains(3), "Readable reemplaza un árbol existente");
}

struct Observed {
    inline static bool failCopy{};
    inline static Size comparisons{};
    TX key{};
    explicit Observed(TX value = 0) : key(value) {}
    Observed(const Observed& other) : key(other.key) {
        if (failCopy) throw std::runtime_error("copia instrumentada");
    }
    Observed& operator=(const Observed&) = default;
    friend bool operator<(const Observed& a, const Observed& b) {
        ++comparisons;
        return a.key < b.key;
    }
};

template <typename Operation>
bool rejectsCopy(Operation operation) {
    Observed::failCopy = true;
    bool thrown = false;
    try { operation(); }
    catch (const std::runtime_error&) { thrown = true; }
    Observed::failCopy = false;
    return thrown;
}

void exceptions() {
    QueryTree<BPlusAscTraits<Observed>> tree(4);
    for (TX key = 0; key < 40; ++key) tree.push_back(Observed{key}, -key);
    const auto* original = tree.root();
    auto start = tree.begin();
    Observed::failCopy = true;
    const bool membership = tree.contains(Observed{14}) && !tree.contains(Observed{-1});
    Observed::failCopy = false;
    check(membership, "contains no copia claves ni registros al comparar");
    check(rejectsCopy([&] { tree.find(Observed{14}); }), "find propaga la excepción al copiar el registro");
    check(rejectsCopy([&] { tree.rangeSearch(Observed{10}, Observed{20}); }),
          "rangeSearch propaga la excepción al materializar el rango");
    check(tree.root() == original && tree.size() == 40 && tree.begin() == start &&
          tree.find(Observed{14})->getRef() == -14, "las excepciones de consulta preservan árbol e iterador");
}

template <typename Traits>
void scale(TX size, TX sign) {
    QueryTree<Traits> tree(5);
    for (TX key = 0; key < size; ++key)
        tree.push_back(((key % 2 == 0) ? key / 2 : size - 1 - key / 2),
                       -7 * ((key % 2 == 0) ? key / 2 : size - 1 - key / 2));
    const TX start = sign > 0 ? 0 : size - 1;
    const TX last = size - 1 - start;
    check(pairs(tree, start, sign, size) && reversedPairs(tree, last, -sign, size),
          "oráculo aritmético para ambos recorridos completos");
    check(pairs(tree.rangeSearch(start, last + sign), start, sign, size) &&
          pairs(tree.rangeSearch(start + 3 * sign, start + 8 * sign), start + 3 * sign, sign, 5),
          "rangos amplio y pequeño en escala");
    std::cout << "Escala: " << size << " registros, altura " << tree.height() << '\n';
}

void comparisonCost() {
    QueryTree<BPlusAscTraits<Observed>> tree(5);
    for (TX key = 0; key < 1000; ++key) tree.push_back(Observed{key}, -key);
    Observed::comparisons = 0;
    const auto result = tree.rangeSearch(Observed{91}, Observed{931});
    const auto comparisons = Observed::comparisons;
    check(result.size() == 840 && result[0].getRef() == -91 && result[839].getRef() == -930 &&
          comparisons <= result.size() + 4 * (tree.height() + 1),
          "un solo descenso, seguido de comparaciones lineales del límite");
    std::cout << "Rango instrumentado: " << result.size() << " registros, "
              << comparisons << " comparaciones\n";
}

} // namespace

TX main() {
    static_assert(!std::is_abstract_v<BPlusQueryBase<BPlusAscTraits<TX>>>);
    emptyAndSingleton();
    sparseRanges();
    queryOrder<BPlusAscTraits<TX>>(1);
    queryOrder<BPlusDescTraits<TX>>(-1);
    customAndMixins();
    exceptions();
    scale<BPlusAscTraits<TX>>(100, 1);
    scale<BPlusDescTraits<TX>>(1000, -1);
    scale<BPlusAscTraits<TX>>(10000, 1);
    comparisonCost();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
