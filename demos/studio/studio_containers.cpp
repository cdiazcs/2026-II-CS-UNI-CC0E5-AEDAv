#include "studio_persistence.h"
#include "../../containers/lists/circular_double_linked_list.h"
#include "../../containers/hash_table.h"
#include "../../containers/trees/heap.h"
#include "../../containers/trees/merkle_tree.h"
#include "../../containers/trees/bstar_tree.h"
#include "../../containers/trees/btree_validator.h"
#include "../../containers/trees/bplus_tree_validator.h"
#include "../../utilities/layouts.h"
#include "../../utilities/side_by_side.h"
#include <charconv>
#include <bit>
#include <variant>
#include <limits>
#include <cstdlib>
#include <set>

namespace aedav::studio {
namespace {

using Vec = Vector<VectorAscTraits<TX>>;
using List = LinkedList<LinkedListAscTraits<TX>>;
using Double = DoubleLinkedList<DoubleLinkedListAscTraits<TX>>;
using Circular = CircularLinkedList<LinkedListAscTraits<TX>>;
using CircularDouble = CircularDoubleLinkedList<DoubleLinkedListAscTraits<TX>>;
using Hash = HashTable<HashTableTraits<std::string, TX>>;
using Binary = BinaryTree<BinaryTreeAscTraits<TX>>;
using Avl = AVLTree<BinaryTreeAscTraits<TX>>;
using B = BTree<BTreeAscTraits<TX>>;
using Star = BStarTree<BTreeAscTraits<TX>>;
using Plus = BPlusTree<BPlusAscTraits<TX>>;
using Merkle = MerkleTree<MerkleTreeTraits<std::string>>;
using Container = std::variant<Vec, List, Double, Circular, CircularDouble, MinHeap, MaxHeap, Hash, Binary, Avl, B, Star, Plus, Merkle>;

constexpr std::array<std::string_view, std::variant_size_v<Container>> Names{
    "Vector", "LinkedList", "DoubleLinkedList", "CircularLinkedList", "CircularDoubleLinkedList",
    "MinHeap", "MaxHeap", "HashTable", "BinaryTree", "AVLTree", "BTree", "BStarTree", "BPlusTree", "MerkleTree"
};

template <typename C>
constexpr bool heap = std::is_same_v<C, MinHeap> || std::is_same_v<C, MaxHeap>;

template <typename C>
constexpr bool paged = std::is_same_v<C, B> || std::is_same_v<C, Star>;

template <typename C>
C sample() {
    C result;
    if constexpr (std::is_same_v<C, Hash>) {
        result.push_back({"uno", 8}, -1);
        result.push_back({"dos", 13}, 2);
        result.push_back({"uno", 21}, 3);
    } else if constexpr (std::is_same_v<C, Merkle>) {
        result.add_data("primero", -1);
        result.add_data("segundo", 2);
        result.add_data("primero", 3);
    } else {
        for (TX value : {8, 13, 21, 34}) result.push_back(value, 0);
    }
    return result;
}

template <Size... I>
Container selectContainer(Index index, std::index_sequence<I...>) {
    using Factory = Container (*)();
    constexpr Factory factories[]{+[]() -> Container {
        using C = std::variant_alternative_t<I, Container>;
        return Container(std::in_place_index<I>, sample<C>());
    }...};
    return factories[index]();
}

template <typename C>
decltype(auto) records(const C& object) {
    if constexpr (std::is_same_v<C, Merkle>) return object.getRawData();
    else return (object);
}

template <typename C>
Lines logical(const C& object, bool canonical = true, Size limit = std::numeric_limits<Size>::max()) {
    Lines result;
    for (const auto& node : records(object)) {
        if (result.size() == limit) break;
        std::ostringstream text;
        text << node;
        result.push_back(text.str());
    }
    // El orden de arreglo del heap y el desempate de claves iguales no son metadatos persistidos.
    if (canonical && (heap<C> || std::is_same_v<C, Hash> || std::is_same_v<C, Binary> ||
                      std::is_same_v<C, Avl>)) std::ranges::sort(result);
    return result;
}

Size recordCount(const auto& object) {
    if constexpr (requires { object.size(); }) return object.size();
    else {
        Size count{};
        for ([[maybe_unused]] const auto& node : records(object)) ++count;
        return count;
    }
}

template <typename C>
bool valid(const C& object) {
    if constexpr (paged<C>) return validateBTree(object).empty();
    else if constexpr (std::is_same_v<C, Plus>) return validateBPlusTree(object).empty();
    else if constexpr (heap<C>) {
        std::vector<TX> priorities;
        for (const auto& node : object) priorities.push_back(node.value());
        for (Index i = 1; i < priorities.size(); ++i)
            if (typename C::Compare{}(priorities[i], priorities[(i - 1) / 2])) return false;
        return true;
    } else if constexpr (std::is_same_v<C, Binary> || std::is_same_v<C, Avl>) {
        for (auto it = object.begin(), previous = it; it != object.end(); previous = it, ++it)
            if (typename C::Compare{}((*previous).value(), (*it).value())) return false;
        const auto height = [&](this auto&& walk, const typename C::Node* node, const typename C::Node* parent) -> std::optional<TX> {
            if (!node) return -1;
            if (node->m_parent != parent) return {};
            const auto left = walk(node->m_pChild[0], node);
            const auto right = walk(node->m_pChild[1], node);
            if (!left || !right) return {};
            const TX result = 1 + std::max(*left, *right);
            if constexpr (std::is_same_v<C, Avl>)
                if (node->m_height != result || std::abs(*left - *right) > 1) return {};
            return result;
        };
        return height(object.getRoot(), nullptr).has_value();
    } else if constexpr (std::is_same_v<C, Merkle>) {
        return object.empty() ? !object.getRoot() : !object.getRootHash().empty() &&
               object.getLeafNodes().size() == object.size();
    } else if constexpr (std::is_same_v<C, Hash>) {
        std::set<std::string> keys;
        for (const auto& node : object) if (!keys.insert(node.value().getKey()).second) return false;
        return true;
    } else if constexpr (requires { (*object.begin()).m_pNext; }) {
        const typename C::Node* first{}, *previous{};
        constexpr bool circular = std::is_same_v<C, Circular> || std::is_same_v<C, CircularDouble>;
        constexpr bool doubly = std::is_same_v<C, Double> || std::is_same_v<C, CircularDouble>;
        for (const auto& node : object) {
            if (!first) first = &node;
            if (previous && previous->m_pNext != &node) return false;
            if constexpr (doubly)
                if (previous && node.m_pPrev != previous) return false;
            previous = &node;
        }
        if (!first) return object.empty();
        if constexpr (doubly)
            if (first->m_pPrev != (circular ? previous : nullptr)) return false;
        return previous->m_pNext == (circular ? first : nullptr);
    } else return logical(object).size() == object.size();
}

std::string validation(bool ok) { return ok ? "OK" : "FAIL"; }

struct RoundTrip {
    Size expected{}, restored{};
    PersistenceResult saved, loaded;
    bool equivalent{}, valid{};
    bool passed() const { return saved && loaded && equivalent && valid; }
    Lines row(std::string_view name) const {
        return {std::string(name), std::to_string(expected), saved && loaded ? std::to_string(restored) : "—",
                statusText(saved), saved ? statusText(loaded) : "—",
                saved && loaded ? validation(equivalent) : "—", saved && loaded ? validation(valid) : "—",
                passed() ? "PASS" : "FAIL"};
    }
};

template <typename C>
RoundTrip roundTrip(const C& source, const fs::path& path) {
    C target(source);
    target.clear();
    RoundTrip result;
    result.expected = recordCount(source);
    result.saved = FilePersistence::save(source, path);
    if (!result.saved) return result;
    result.loaded = FilePersistence::load(target, path);
    if (!result.loaded) return result;
    result.restored = recordCount(target);
    result.equivalent = logical(source) == logical(target);
    if constexpr (std::is_same_v<C, Merkle>) result.equivalent &= source.getRootHash() == target.getRootHash();
    if constexpr (requires { source.order(); }) result.equivalent &= source.order() == target.order();
    result.valid = valid(target);
    return result;
}

class ContainerLab : public WorkspaceLab {
    SessionFiles& files;
    Container current{sample<Vec>()};
    fs::path path;
    std::vector<Lines> results;
    std::string lastValidation = "sin ejecutar";

    template <typename C>
    Message errors(const C& object) {
        const auto fixture = files.file("container-error.txt");
        const auto payload = serialized(object);
        C target(object);
        auto [ok, rows] = rejectedLoads(files,
            {{"Inexistente", {}, PersistenceStatus::OpenError},
             {"Vacío", "", PersistenceStatus::FormatError},
             {"Formato incorrecto", "inválido", PersistenceStatus::FormatError},
             {"Truncado", payload.substr(0, payload.size() - 1), PersistenceStatus::FormatError},
             {"Datos incompatibles", "[(dato?,referencia?)]", PersistenceStatus::FormatError}},
            [&] { return serialized(target); },
            [&](const auto& file) { return FilePersistence::load(target, file); });
        results = std::move(rows);
        const auto written = FilePersistence::save(object, files.file("ausente") / "destino.txt");
        const bool writeRejected = written.status == PersistenceStatus::OpenError;
        results.push_back({"Directorio de destino ausente", statusText(written), "—", writeRejected ? "PASS" : "FAIL"});
        ok &= writeRejected;

        // Fabrica dos registros con la misma clave usando el operador del nodo.
        const C example = sample<C>();
        const auto first = logical(example, false, 1).front();
        writeFixture(fixture, "[" + first + "," + first + "]");
        const auto duplicate = FilePersistence::load(target, fixture);
        const Size expected = std::is_same_v<C, Hash> || std::is_same_v<C, Plus> || paged<C> ? 1 : 2;
        const bool duplicateOk = duplicate && recordCount(target) == expected && valid(target);
        results.push_back({"Duplicados", statusText(duplicate), std::to_string(recordCount(target)) + " registros",
                           duplicateOk ? "PASS" : "FAIL"});
        ok &= duplicateOk;
        path = fixture;
        return {ok ? Status::Pass : Status::Fail, "Escenarios de recuperación ejecutados sobre copias y archivos temporales."};
    }

public:
    explicit ContainerLab(SessionFiles& files) : files(files) {}

    Preview view() const override {
        return std::visit([&](const auto& object) {
            using C = std::decay_t<decltype(object)>;
            Preview result;
            const Size count = recordCount(object);
            result.detail = {std::string(Names[current.index()])};
            const auto items = logical(object, false, 12);
            if constexpr (std::is_same_v<C, Vec>) if (count <= 12) result.detail.push_back(serialized(object));
            for (Index i{}; i < items.size(); ++i)
                result.detail.push_back(std::to_string(i) + "  " + escapedBytes(items[i].substr(0, 160)) + (items[i].size() > 160 ? "…" : ""));
            if (count > items.size()) result.detail.push_back("Vista limitada a 12 registros.");
            if (count && count <= 12) {
                if constexpr (std::is_same_v<C, Binary> || std::is_same_v<C, Avl>)
                    result.diagram = console_lines(VerticalTreeLayout{}(object));
                else if constexpr (paged<C>) result.diagram = console_lines(BTreeLayout{}(object));
                else if constexpr (std::is_same_v<C, Plus>) result.diagram = console_lines(BPlusTreeLayout{}(object));
                else if constexpr (std::is_same_v<C, Circular> || std::is_same_v<C, CircularDouble>)
                    result.diagram = console_lines(CircularListLayout{}(object));
                else if constexpr (std::is_same_v<C, List> || std::is_same_v<C, Double> || heap<C>) {
                    VisualGraph layout;
                    layout.directed = !heap<C>;
                    Index i{};
                    TX x{};
                    for (const auto& node : object) {
                        const auto label = "[" + std::to_string(node.value()) + "]";
                        const TX row = heap<C> ? as<TX>(std::bit_width(i + 1) - 1) : 0;
                        const TX column = heap<C> ? as<TX>((i + 1) * 5 - (Size{1} << row) * 5) : x;
                        layout.nodes.push_back({as<TX>(i), label, column, row * 3});
                        if (i) layout.edges.push_back({as<TX>(heap<C> ? (i - 1) / 2 : i - 1), as<TX>(i)});
                        x += as<TX>(label.size()) + 3;
                        ++i;
                    }
                    result.diagram = console_lines(layout);
                }
            }
            result.metrics = {{"Registros", std::to_string(count)}, {"Validación", lastValidation}};
            if constexpr (requires { object.height(); }) result.metrics.push_back({"Altura", std::to_string(object.height())});
            if constexpr (heap<C>) if (!items.empty()) result.metrics.push_back({"Prioridad raíz", items.front()});
            result.file = inspectFile(path);
            result.results = results;
            return result;
        }, current);
    }

    Message execute(Action action, std::string_view argument) override {
        if (action == Action::Choose) {
            Index index{};
            const auto [end, error] = std::from_chars(argument.data(), argument.data() + argument.size(), index);
            if (error != std::errc{} || end != argument.data() + argument.size() || !index || index > Names.size())
                return {Status::Warning, "Contenedor inexistente."};
            current = selectContainer(index - 1, std::make_index_sequence<Names.size()>{});
            path.clear(); results.clear(); lastValidation = "sin ejecutar";
            return {Status::Info, "Dataset seleccionado: " + std::string(Names[index - 1])};
        }
        if (action == Action::Reset) return execute(Action::Choose, std::to_string(current.index() + 1));
        if (action == Action::VerifyAll) {
            results = {{"Contenedor", "Esperados", "Recuperados", "Guardado", "Lectura", "Equivalencia", "Validación", "Estado"}};
            bool ok = true;
            for (Index i{}; i < Names.size(); ++i) {
                const auto item = selectContainer(i, std::make_index_sequence<Names.size()>{});
                const auto result = std::visit([&](const auto& object) { return roundTrip(object, files.file("todos.txt")); }, item);
                results.push_back(result.row(Names[i]));
                ok &= result.passed();
            }
            results.push_back({"Stack / Queue", "—", "—", "—", "—", "—", "Sin tipo propio", "SKIP"});
            return {ok ? Status::Pass : Status::Fail, "Tabla de verificación consolidada."};
        }
        return std::visit([&](auto& object) -> Message {
            if (action == Action::Read || action == Action::Write || action == Action::Inspect) {
                if (!argument.empty()) path = fs::path(argument);
                else if (path.empty() || action == Action::Write) path = files.file("containers.txt");
                if (action == Action::Inspect) return {Status::Info, "Inspector actualizado."};
                const auto result = action == Action::Read ? FilePersistence::load(object, path)
                    : argument.empty() ? FilePersistence::save(object, path) : FilePersistence::saveNew(object, path);
                if (action == Action::Read && result) lastValidation = validation(valid(object));
                return {result && (action != Action::Read || lastValidation == "OK") ? Status::Pass : Status::Fail,
                        statusText(result) + " · registros actuales: " + std::to_string(recordCount(object))};
            }
            if (action == Action::RoundTrip) {
                path = files.file("container-roundtrip.txt");
                const auto result = roundTrip(object, path);
                results = {{"Contenedor", "Esperados", "Recuperados", "Guardado", "Lectura", "Equivalencia", "Validación", "Estado"},
                           result.row(Names[current.index()])};
                return {result.passed() ? Status::Pass : Status::Fail, "Comparación del original con una instancia independiente."};
            }
            if (action == Action::Recover) return errors(object);
            if (action == Action::Validate) {
                const bool ok = valid(object);
                lastValidation = validation(ok);
                return {ok ? Status::Pass : Status::Fail, "Validación disponible: " + lastValidation};
            }
            return {Status::Info, "Contenido actual."};
        }, current);
    }
};

}

Lines containerChoices() {
    Lines lines;
    for (Index i{}; i < Names.size(); ++i) lines.push_back(std::to_string(i + 1) + " " + std::string(Names[i]));
    return lines;
}

std::unique_ptr<WorkspaceLab> makeContainerLab(SessionFiles& files) {
    return std::make_unique<ContainerLab>(files);
}

}
