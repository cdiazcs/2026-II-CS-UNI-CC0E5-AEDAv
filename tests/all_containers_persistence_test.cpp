#include "../utilities/persistence/file_persistence.h"
#include "../containers/lists/circular_double_linked_list.h"
#include "../containers/hash_table.h"
#include "../containers/trees/bstar_tree.h"
#include "../containers/trees/btree_validator.h"
#include "../containers/trees/bplus_tree_validator.h"
#include "../containers/trees/heap.h"
#include "../containers/trees/merkle_tree.h"
#include <iostream>
#include <sstream>
#include <string_view>

namespace {

namespace fs = std::filesystem;
using Status = PersistenceStatus;
template <typename T> using Buffer = BaseVector<VectorAscTraits<T>>;
using Values = Buffer<std::string>;

Size checks{};
Size failures{};

void check(bool ok, std::string_view description) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << description << '\n';
    }
}

struct ThrowingListTraits : LinkedListAscTraits<TX> {
    struct Compare {
        inline static bool armed{};
        bool operator()(TX a, TX b) const {
            if (armed) throw std::runtime_error("comparador instrumentado");
            return a < b;
        }
    };
};

void circularInsertion() {
    struct List : CircularLinkedList<ThrowingListTraits> {
        bool closed() const { return this->m_pTail && this->m_pTail->m_pNext == this->m_pRoot; }
    } list;
    list.insert(2, 20);
    list.insert(1, 10);
    list.insert(3, 30);
    list.insert(2, 21);
    const auto serialize = [&] { std::ostringstream output; output << list; return output.str(); };
    const auto expected = "[(1,10),(2,20),(2,21),(3,30)]";
    check(list.closed() && serialize() == expected, "inserción ordenada en lista circular");
    ThrowingListTraits::Compare::armed = true;
    bool threw{};
    try { list.insert(5, 50); }
    catch (const std::runtime_error&) { threw = true; }
    ThrowingListTraits::Compare::armed = false;
    check(threw && list.closed() && serialize() == expected, "excepción del comparador conserva el ciclo");
}

class TestDirectory {
public:
    fs::path path;

    TestDirectory() {
        const auto time = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto root = fs::temp_directory_path();
        const auto prefix = "aedav-all-persistence-" + std::to_string(time) + "-";
        for (Size attempt{}; ; ++attempt) {
            path = root / (prefix + std::to_string(attempt));
            if (fs::create_directory(path)) return;
        }
    }

    ~TestDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

std::string text(const auto& object) {
    std::ostringstream stream;
    stream << object;
    return stream.str();
}

Values collect(auto first, auto end, Size limit) {
    Values result;
    for (; first != end && result.size() < limit; ++first)
        result.push_back(text(*first));
    if (first != end) result.push_back("recorrido excede el límite");
    return result;
}

bool equal_values(const Values& a, const Values& b, bool ordered = true) {
    if (a.size() != b.size()) return false;
    for (Index i{}; i < a.size(); ++i) {
        const auto value = a[i].getValue();
        if (ordered) {
            if (value != b[i].getValue()) return false;
        } else {
            Size left{}, right{};
            for (Index j{}; j < a.size(); ++j) {
                left += a[j].getValue() == value;
                right += b[j].getValue() == value;
            }
            if (left != right) return false;
        }
    }
    return true;
}

void fixture(const fs::path& path, std::string_view data) {
    std::ofstream output(path);
    output << data;
    output.close();
    if (!output) throw std::ios_base::failure("No se pudo crear la entrada de prueba");
}

template <typename Container, typename Snapshot, typename Validate, typename Operate>
void exercise(std::string_view name, const fs::path& dir, Container& source, Container& destination,
              Snapshot snapshot, Validate validate, Operate operate) {
    const auto count_before = checks;
    const auto failures_before = failures;
    const auto path = dir / "container.txt";
    const auto old = snapshot(destination);
    check(FilePersistence::load(destination, dir / "missing.txt").status == Status::OpenError &&
          snapshot(destination) == old, "archivo inexistente preserva destino");
    check(FilePersistence::save(source, path).status == Status::Success, "guarda mediante el operador del contenedor");
    check(FilePersistence::load(destination, path).status == Status::Success, "carga sobre destino no vacío");
    validate(source, destination);

    const auto expected = snapshot(destination);
    for (const std::string_view invalid : {"[", "[(1;2)]", "[] []"}) {
        fixture(path, invalid);
        check(FilePersistence::load(destination, path).status == Status::FormatError &&
              snapshot(destination) == expected, "archivo inválido preserva destino");
    }

    const auto original = snapshot(source);
    operate(destination);
    check(snapshot(source) == original, "operaciones en destino no afectan el origen");
    check(FilePersistence::save(source, path).status == Status::Success &&
          FilePersistence::load(destination, path).status == Status::Success, "recarga consecutiva desde archivo");
    validate(source, destination);

    const auto after_reload = snapshot(destination);
    const auto payload = text(source);
    std::istringstream consecutive(payload + " " + payload);
    consecutive >> destination >> destination;
    check(consecutive && snapshot(destination) == after_reload, "dos objetos consecutivos en un flujo");

    source.clear();
    check(FilePersistence::save(source, path).status == Status::Success &&
          FilePersistence::load(destination, path).status == Status::Success &&
          destination.empty(), "round-trip de contenedor vacío");
    std::cout << name << " | verificaciones: " << checks - count_before
              << ", fallas: " << failures - failures_before << '\n';
}

template <bool Circular, bool Doubly, typename Container>
bool links(const Container& list, Size count) {
    if (count == 0) return list.empty();
    auto it = list.begin();
    if (it == list.end()) return false;
    const auto* first = &*it;
    const auto* prior = first;
    for (Index i{}; i < count; ++i, ++it) {
        if (it == list.end()) return false;
        const auto& node = *it;
        if constexpr (Doubly) {
            if (i != 0 && node.m_pPrev != prior) return false;
        }
        prior = &node;
    }
    if constexpr (Doubly) {
        if (first->m_pPrev != (Circular ? prior : nullptr)) return false;
    }
    return it == list.end() && prior->m_pNext == (Circular ? first : nullptr);
}

template <typename Container, bool Circular = false, bool Doubly = false>
void linear(std::string_view name, const fs::path& dir, const typename Container::value_type& a,
            const typename Container::value_type& b) {
    Container source;
    Container destination;
    source.push_back(a, -1);
    destination.push_back(b, 99);
    exercise(std::string(name) + " (uno)", dir, source, destination, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(text(left) == text(right), "valor y referencia del único elemento");
            if constexpr (requires { right.begin().operator*().m_pNext; })
                check(links<Circular, Doubly>(right, 1), "enlaces del único nodo");
        }, [&](auto& value) { value.push_back(b, 10); });

    source.push_back(a, -1);
    source.push_back(b, 2);
    source.push_back(a, 3);
    destination.push_back(b, 99);
    exercise(name, dir, source, destination, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(text(left) == text(right), "orden, valores, duplicados y referencias");
            if constexpr (requires { right.rbegin(); }) {
                auto reverse = collect(right.rbegin(), right.rend(), 3);
                auto forward = collect(left.begin(), left.end(), 3);
                check(reverse.size() == 3 && forward.size() == 3 &&
                      reverse[0].getValue() == forward[2].getValue() &&
                      reverse[1].getValue() == forward[1].getValue() &&
                      reverse[2].getValue() == forward[0].getValue(), "recorrido inverso");
            }
            if constexpr (requires { right.begin().operator*().m_pNext; })
                check(links<Circular, Doubly>(right, 3), "enlaces directos e inversos según la variante");
        }, [&](auto& value) {
            value.push_back(b, 10);
            check(collect(value.begin(), value.end(), 4).size() == 4, "inserción después de recuperar");
            if constexpr (requires { value.begin().operator*().m_pNext; })
                check(links<Circular, Doubly>(value, 4), "inserción conserva enlaces");
        });
}

template <typename Node>
TX tree_height(const Node* node, const Node* parent, Buffer<const Node*>& visited, bool avl, bool& valid) {
    if (!node) return -1;
    for (const auto& entry : visited) {
        if (entry.getValue() == node) {
            valid = false;
            return -1;
        }
    }
    visited.push_back(node);
    if (node->m_parent != parent) valid = false;
    const auto left = tree_height(node->m_pChild[0], node, visited, avl, valid);
    const auto right = tree_height(node->m_pChild[1], node, visited, avl, valid);
    const TX height = 1 + std::max(left, right);
    if (avl && (node->m_height != height || std::abs(left - right) > 1)) valid = false;
    return height;
}

template <typename Tree>
bool binary_valid(const Tree& tree, Size count, bool avl) {
    Buffer<const typename Tree::Node*> visited;
    bool valid = true;
    const typename Tree::Node* parent_of_root = nullptr;
    const auto height = tree_height(tree.getRoot(), parent_of_root, visited, avl, valid);
    if (!valid || visited.size() != count || height + 1 != tree.height()) return false;
    auto it = tree.begin();
    if (it == tree.end()) return count == 0;
    auto previous = (*it).getValue();
    Size seen = 1;
    for (++it; it != tree.end() && seen <= count; ++it, ++seen) {
        const auto value = (*it).getValue();
        if (typename Tree::Compare{}(previous, value)) return false;
        previous = value;
    }
    return it == tree.end() && seen == count;
}

template <typename Tree, bool Avl>
void binary(std::string_view name, const fs::path& dir) {
    Tree source;
    Tree target;
    Ref reference = -1;
    for (TX key : {7, 4, 9, 2, 5, 8, 11, 4}) source.push_back(key, reference--);
    target.push_back(99, 1);
    exercise(name, dir, source, target, [](const auto& value) { return text(value); },
        [](auto& left, auto& right) {
            const auto originals = collect(left.begin(), left.end(), 8);
            const auto restored = collect(right.begin(), right.end(), 8);
            const auto reversed = collect(right.rbegin(), right.rend(), 8);
            check(binary_valid(right, 8, Avl), "árbol sin ciclos: padres, cantidad, orden, alturas y balance aplicable");
            check(equal_values(originals, restored, false), "conserva valores y referencias con claves duplicadas");
            check(right.find(2) && right.find(11) && !right.find(99), "búsqueda sobre el árbol restaurado");
            bool matches = reversed.size() == 8 && restored.size() == 8;
            for (Index i{}; matches && i < 8; ++i)
                matches = reversed[i].getValue() == restored[7 - i].getValue();
            check(matches, "recorrido inverso del árbol");
        }, [](auto& value) {
            value.push_back(14, 14);
            value.remove(&value.FirstThat([](const auto& node) { return node.getValue() == 7; }));
            check(value.find(14) && !value.find(7) && binary_valid(value, 8, Avl), "inserción y eliminación conservan invariantes");
        });
}

template <typename HeapType>
bool heap_valid(const HeapType& heap) {
    Buffer<TX> values;
    for (const auto& node : heap) values.push_back(node.getValue());
    for (Index i = 1; i < values.size(); ++i)
        if (typename HeapType::Compare{}(values[i].getValue(), values[(i - 1) / 2].getValue())) return false;
    return true;
}

template <typename HeapType>
void heaps(std::string_view name, const fs::path& dir) {
    HeapType source;
    HeapType target;
    source.push(4, -2);
    source.push(2, 40);
    source.push(4, -3);
    source.push(7, 23);
    target.push(88, 12);
    exercise(name, dir, source, target, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(right.size() == 4 && heap_valid(right), "propiedad de montículo");
            check(equal_values(collect(left.begin(), left.end(), 4), collect(right.begin(), right.end(), 4), false),
                  "heap conserva los pares incluso con prioridades iguales");
        }, [](auto& value) {
            value.push(3, -25);
            check(heap_valid(value), "inserción mantiene propiedad de heap");
            auto previous = value.pop().getValue();
            Size count = 1;
            bool valid = true;
            while (!value.empty()) {
                const auto next = value.pop().getValue();
                valid = valid && !typename HeapType::Compare{}(next, previous);
                previous = next;
                ++count;
            }
            check(valid && count == 5, "pop extrae en orden de prioridad");
        });
}

struct ParityFirst {
    bool operator()(TX left, TX right) const {
        if (left % 2 != right % 2) return left % 2 < right % 2;
        return left < right;
    }
};

struct ParityAvlTraits : AscendingTraits<TX, ParityFirst>, BinaryTreeTraits<TX> {};

void rotate_avl(const fs::path& dir) {
    AVLTree<BinaryTreeAscTraits<TX>> source;
    AVLTree<BinaryTreeAscTraits<TX>> target;
    source.push_back(1, 1);
    source.push_back(2, 2);
    const auto path = dir / "avl.txt";
    check(FilePersistence::save(source, path) && FilePersistence::load(target, path) &&
          target.getRoot() && target.getRoot()->getValue() == 2, "AVL preparado para rotación");
    target.push_back(0, 3);
    check(target.getRoot() && target.getRoot()->getValue() == 1 && binary_valid(target, 3, true),
          "AVL rota después de la carga y actualiza alturas");
}

template <typename Tree>
void btree(std::string_view name, const fs::path& dir) {
    Tree source(5);
    Tree target(8);
    for (TX key = 1; key <= 18; ++key) source.push_back(key, -key);
    target.push_back(99, 1);
    exercise(name, dir, source, target, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(right.order() == 8 && right.size() == 18 && validateBTree(right).empty(),
                  "orden de destino e invariantes de páginas");
            check(text(left) == text(right), "árbol B/B* conserva pares");
        }, [](auto& value) {
            value.insert(21, 21);
            check(value.remove(2) && value.find(21) && validateBTree(value).empty(), "operaciones B/B* después de cargar");
        });
}

// B+ por el operador genérico: el destino conserva su orden y queda válido tras cargar y operar.
template <typename Tree>
void bplus(std::string_view name, const fs::path& dir) {
    Tree source(4);
    Tree target(7);
    for (TX key = 1; key <= 18; ++key) source.push_back(key, -key);
    target.push_back(99, 1);
    exercise(name, dir, source, target, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(right.order() == 7 && right.size() == 18 && validateBPlusTree(right).empty(),
                  "orden de destino e invariantes B+");
            check(text(left) == text(right), "árbol B+ conserva pares");
        }, [](auto& value) {
            value.insert(21, 21);
            check(value.remove(2) && value.contains(21) && validateBPlusTree(value).empty(), "operaciones B+ después de cargar");
        });
}

void hash_table(const fs::path& dir) {
    using Table = HashTable<HashTableTraits<std::string, TX>>;
    Table source;
    Table target;
    source.push_back({"a, a", 1}, -1);
    source.push_back({"b", 2}, -2);
    target.push_back({"old", 99}, 1);
    exercise("HashTable", dir, source, target, [](const auto& value) { return text(value); },
        [](const auto& left, auto& right) {
            check(text(left) == text(right) && right.contains("a, a") && !right.contains("old"),
                  "lee asociación, referencias y cadenas");
        }, [](auto& value) {
            value["a, a"] = 5;
            check(value["a, a"] == 5, "actualización de entrada recuperada");
        });
}

struct CountingHasher : DefaultMerkleHasher {
    inline static Size leaves{};
    inline static Size branches{};

    std::string hash_leaf(const std::string& data) const {
        ++leaves;
        return DefaultMerkleHasher::hash_leaf(data);
    }
    std::string hash_nodes(const std::string& left, const std::string& right) const {
        ++branches;
        return DefaultMerkleHasher::hash_nodes(left, right);
    }
};

struct SaltedHasher : DefaultMerkleHasher {
    std::string salt;

    std::string hash_leaf(const std::string& data) const {
        return DefaultMerkleHasher::hash_leaf(salt + data);
    }
};

class SaltedMerkle : public MerkleTree<MerkleTreeTraits<std::string, SaltedHasher>> {
public:
    explicit SaltedMerkle(std::string salt) { m_hasher.salt = std::move(salt); }
};

void merkle_configuration(const fs::path& dir) {
    SaltedMerkle source("origen");
    SaltedMerkle target("destino");
    SaltedMerkle expected("destino");
    source.add_data("dato", 8);
    expected.add_data("dato", 8);
    const auto path = dir / "salted-merkle.txt";
    check(FilePersistence::save(source, path) && FilePersistence::load(target, path) &&
          text(target) == text(source) && target.getRootHash() == expected.getRootHash(),
          "Merkle reconstruye con la configuración del hasher de destino");
    target.add_data("adicional");
    expected.add_data("adicional");
    check(target.getRootHash() == expected.getRootHash(), "Merkle conserva el hasher tras nuevas inserciones");
}

void merkle(const fs::path& dir) {
    using Tree = MerkleTree<MerkleTreeTraits<std::string, CountingHasher>>;
    Tree source;
    Tree target;
    source.add_data("registro, \"a\"", -15);
    source.add_data("registro b", 24);
    source.add_data("registro c", -30);
    target.add_data("previo", 90);
    exercise("MerkleTree", dir, source, target, [](const auto& value) { return text(value); },
        [](const auto& left, const auto& right) {
            check(right.size() == 3 && text(left) == text(right) && left.getRootHash() == right.getRootHash(),
                  "Merkle conserva datos crudos, referencias y raíz");
            check(Tree::verify(right.getData(1), right.getProof(1), right.getRootHash()), "prueba Merkle reconstruida válida");
        }, [](auto& value) {
            const auto root = value.getRootHash();
            value.add_data("nuevo", 20);
            check(value.size() == 4 && value.getRootHash() != root, "adición tras carga actualiza raíz");
        });

    std::istringstream stream{"[(\"a\",-1),(\"b\",2),(\"c\",3)] []"};
    CountingHasher::leaves = 0;
    CountingHasher::branches = 0;
    stream >> target;
    check(stream && CountingHasher::leaves == 3 && CountingHasher::branches == 3, "extracción Merkle reconstruye una sola vez");
    const auto prior = text(target);
    const auto prior_hash = target.getRootHash();
    for (const auto* input : {"[(\"x\",1),", "[(\"x\";1)]", "[(\"x\",1),]", "[(\"a, sin cierre"}) {
        std::istringstream malformed(input);
        malformed >> target;
        check(malformed.fail() && text(target) == prior && target.getRootHash() == prior_hash &&
              CountingHasher::leaves == 3 && CountingHasher::branches == 3,
              "extracción Merkle inválida preserva datos y hash y evita reconstrucción");
    }
    stream >> target;
    check(stream && target.empty() && !target.getRoot(), "extracción Merkle consecutiva de objeto vacío");
}

} // namespace

TX main() {
    const TestDirectory work;
    linear<Vector<VectorAscTraits<TX>>>("Vector", work.path, 9, 2);
    linear<Vector<VectorAscTraits<std::string>>>("Vector de cadenas", work.path, "a, \"b\"", "c\\d");
    linear<LinkedList<LinkedListAscTraits<TX>>>("LinkedList", work.path, 9, 2);
    linear<DoubleLinkedList<DoubleLinkedListAscTraits<TX>>, false, true>("DoubleLinkedList", work.path, 9, 2);
    linear<CircularLinkedList<LinkedListAscTraits<TX>>, true>("CircularLinkedList", work.path, 9, 2);
    linear<CircularDoubleLinkedList<DoubleLinkedListAscTraits<TX>>, true, true>("CircularDoubleLinkedList", work.path, 9, 2);
    binary<BinaryTree<BinaryTreeDescTraits<TX>>, false>("BinaryTree descendente", work.path);
    binary<AVLTree<ParityAvlTraits>, true>("AVLTree con comparador personalizado", work.path);
    rotate_avl(work.path);
    heaps<Heap<HeapDescTraits<TX>>>("Heap", work.path);
    heaps<MinHeap>("MinHeap", work.path);
    heaps<MaxHeap>("MaxHeap", work.path);
    hash_table(work.path);
    btree<BTree<BTreeAscTraits<TX>>>("BTree", work.path);
    btree<BStarTree<BTreeAscTraits<TX>>>("BStarTree", work.path);
    bplus<BPlusTree<BPlusAscTraits<TX>>>("BPlusTree", work.path);
    merkle(work.path);
    merkle_configuration(work.path);
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
