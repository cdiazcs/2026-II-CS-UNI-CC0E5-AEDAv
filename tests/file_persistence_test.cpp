#include "../utilities/persistence/file_persistence.h"
#include "../containers/vector.h"
#include "../containers/hash_table.h"
#include "../containers/trees/bstar_tree.h"
#include "../containers/trees/btree_validator.h"
#include "../containers/trees/merkle_tree.h"
#include <barrier>
#include <iostream>
#include <sstream>
#include <string_view>
#include <thread>

namespace {

namespace fs = std::filesystem;
using Status = PersistenceStatus;
using Numbers = Vector<VectorAscTraits<TX>>;
using Strings = Vector<VectorAscTraits<std::string>>;

Size checks{};
Size failures{};

void check(bool condition, std::string_view description) {
    ++checks;
    if (condition) return;
    ++failures;
    std::cerr << "FALLO: " << description << '\n';
}

class TestDirectory {
public:
    fs::path path;

    TestDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto prefix = "aedav-file-persistence-" + std::to_string(stamp) + "-";
        const auto root = fs::temp_directory_path();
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

std::string serialize(const auto& container) {
    std::ostringstream stream;
    stream << container;
    return stream.str();
}

std::string contents(const fs::path& path) {
    std::ifstream input(path, std::ios::binary);
    std::ostringstream output;
    output << input.rdbuf();
    return output.str();
}

void write_fixture(const fs::path& path, std::string_view data) {
    std::ofstream output(path, std::ios::binary);
    output << data;
    output.close();
    if (!output) throw std::ios_base::failure("No se pudo escribir un archivo de prueba");
}

bool clean_temporaries(const fs::path& dir) {
    for (const auto& entry : fs::directory_iterator(dir))
        if (entry.path().filename().string().starts_with(".aedav-save-")) return false;
    return true;
}

void test_vectors(const fs::path& dir) {
    const auto path = dir / "vector.txt";
    const Numbers source{{{-3, -31}, {8, 81}, {9, 91}}};
    check(FilePersistence::save(source, path).status == Status::Success, "guarda Vector numérico const");
    check(contents(path) == "[(-3,-31),(8,81),(9,91)]", "usa el formato existente de valores y referencias");

    Numbers target{{{99, 90}}};
    check(FilePersistence::load(target, path).status == Status::Success, "recupera Vector");
    check(serialize(target) == serialize(source), "conserva valores, referencias y orden");

    const Numbers empty;
    check(FilePersistence::save(empty, path).status == Status::Success, "reemplaza un archivo existente");
    check(contents(path) == "[]", "guarda un contenedor vacío");
    check(FilePersistence::load(target, path).status == Status::Success && target.empty(), "recupera un contenedor vacío");

    const Strings strings{{{"a, (b) \"c\" \\d\n", -10}, {"", 20}}};
    Strings restored;
    const auto strings_path = dir / "strings.txt";
    check(FilePersistence::save(strings, strings_path).status == Status::Success, "guarda cadenas complejas");
    check(FilePersistence::load(restored, strings_path).status == Status::Success &&
          restored.size() == 2 && restored[0].getValue() == strings[0].getValue() &&
          restored[0].getRef() == -10 && restored[1].getValue().empty() && restored[1].getRef() == 20,
          "recupera cadenas, escapes y referencias");
}

template <typename Tree>
void test_tree(const fs::path& path) {
    Tree source(5);
    for (TX key = 1; key <= 30; ++key) source.push_back(key, -key);
    check(FilePersistence::save(source, path).status == Status::Success, "guarda un árbol B/B*");
    for (Size order : {Size{5}, Size{8}}) {
        Tree destination(order);
        destination.push_back(-99, 99);
        check(FilePersistence::load(destination, path).status == Status::Success &&
              destination.order() == order && serialize(destination) == serialize(source) &&
              validateBTree(destination).empty(), "recupera B/B*, conserva orden del destino e invariantes");
    }

    Tree untouched(8);
    untouched.push_back(-99, 99);
    write_fixture(path, serialize(source) + " []");
    check(FilePersistence::load(untouched, path).status == Status::FormatError &&
          untouched.order() == 8 && serialize(untouched) == "[(-99,99)]",
          "un segundo objeto deja intacto el árbol y su orden");
}

void test_hash_table(const fs::path& path) {
    using Table = HashTable<HashTableTraits<std::string, TX>>;
    Table source;
    source.push_back({"k: (a)", 12}, -99);
    source.push_back({"another", -9}, 71);
    Table target;
    target.push_back({"old", 9}, 8);
    check(FilePersistence::save(source, path).status == Status::Success, "guarda HashTable");
    check(FilePersistence::load(target, path).status == Status::Success &&
          serialize(target) == serialize(source) && !target.contains("old"), "recupera el formato anidado de HashTable");
}

void test_load_errors(const fs::path& dir) {
    const auto path = dir / "input.txt";
    Numbers target{{{50, -5}}};
    for (const auto& invalid : {path, dir, fs::path{}, dir / "missing-parent" / "file"}) {
        check(FilePersistence::load(target, invalid).status == Status::OpenError &&
              serialize(target) == "[(50,-5)]", "error de apertura preserva el destino");
    }

    for (const auto* invalid : {"", " 	\n", "x]", "[(1,2),", "[(3,4)] garbage", "[] []", "[(1;2)]"}) {
        write_fixture(path, invalid);
        check(FilePersistence::load(target, path).status == Status::FormatError &&
              serialize(target) == "[(50,-5)]", "formato inválido preserva el destino");
    }

    write_fixture(path, "[(3,4)] \n\t\r");
    check(FilePersistence::load(target, path).status == Status::Success &&
          serialize(target) == "[(3,4)]", "acepta espacios al final del único objeto");
}

struct BrokenWriter {
    friend std::ostream& operator<<(std::ostream& output, const BrokenWriter&) {
        output << "escritura parcial";
        output.setstate(std::ios::badbit);
        return output;
    }
};

struct CustomRecord {
    Char marker;
    TX value;
    bool fail_read{};

    explicit CustomRecord(Char prefix, TX initial) : marker(prefix), value(initial) {}

    friend std::ostream& operator<<(std::ostream& output, const CustomRecord& record) {
        return output << record.marker << record.value;
    }

    friend std::istream& operator>>(std::istream& input, CustomRecord& record) {
        Char marker;
        if (record.fail_read) input.setstate(std::ios::badbit);
        else if ((input >> marker) && marker == record.marker) input >> record.value;
        else input.setstate(std::ios::failbit);
        return input;
    }
};

void test_save_errors(const fs::path& dir) {
    const auto path = dir / "destination.txt";
    write_fixture(path, "original");
    check(FilePersistence::save(BrokenWriter{}, path).status == Status::WriteError &&
          contents(path) == "original", "un escritor que activa badbit preserva el archivo anterior");
    check(clean_temporaries(dir), "elimina el temporal tras un fallo de escritura");

    const auto directory = dir / "directory-destination";
    fs::create_directory(directory);
    write_fixture(directory / "sentinel", "intacto");
    const Numbers source{{{1, 2}}};
    const auto replaced = FilePersistence::save(source, directory);
    check(replaced.status == Status::ReplaceError && replaced.error &&
          contents(directory / "sentinel") == "intacto", "renombrar sobre un directorio preserva su contenido");
    check(clean_temporaries(dir), "elimina el temporal tras un fallo de reemplazo");

    check(FilePersistence::save(source, {}).status == Status::OpenError &&
          FilePersistence::save(source, dir / "missing-parent" / "file").status == Status::OpenError,
          "rechaza destinos que no permiten abrir un temporal");
    check(clean_temporaries(dir), "un fallo de apertura no deja temporales");
}

void test_custom(const fs::path& path) {
    const CustomRecord source{'#', 24};
    CustomRecord destination{'#', 83};
    check(FilePersistence::save(source, path).status == Status::Success &&
          contents(path) == "#24", "usa el formato del operador personalizado");
    check(FilePersistence::load(destination, path).status == Status::Success &&
          destination.value == 24, "recupera un tipo sin constructor por defecto");
    write_fixture(path, "#3!");
    check(FilePersistence::load(destination, path).status == Status::FormatError &&
          destination.value == 24, "valida el final antes de aplicar un extractor personalizado");
    destination.fail_read = true;
    check(FilePersistence::load(destination, path).status == Status::ReadError &&
          destination.value == 24, "badbit de lectura se distingue de un error de formato");
}

void test_parallel_saves(const fs::path& dir) {
    const auto first = dir / "first.txt";
    const auto second = dir / "second.txt";
    const Numbers a{{{1, -1}}};
    const Numbers b{{{2, -2}}};
    std::barrier start{2};
    PersistenceResult first_result, second_result;
    std::jthread writer([&] {
        start.arrive_and_wait();
        first_result = FilePersistence::save(a, first);
    });
    start.arrive_and_wait();
    second_result = FilePersistence::save(b, second);
    writer.join();
    check(first_result && second_result && contents(first) == "[(1,-1)]" &&
          contents(second) == "[(2,-2)]", "guardados concurrentes e independientes");
    check(clean_temporaries(dir), "renombrados correctos consumen ambos temporales");
}

void test_merkle(const fs::path& path) {
    using Tree = MerkleTree<MerkleTreeTraits<std::string>>;
    const Tree source{{{"registro, \"a\"", -15}, {"registro b", 24}}};
    Tree target{{{"previo", 90}}};
    check(FilePersistence::save(source, path).status == Status::Success &&
          contents(path) == serialize(source), "Merkle conserva la serialización especializada");
    check(FilePersistence::load(target, path).status == Status::Success &&
          serialize(target) == serialize(source) && target.getRootHash() == source.getRootHash(),
          "la carga de Merkle reconstruye los hashes desde los datos crudos");
    write_fixture(path, "[(\"parcial\",-8)");
    check(FilePersistence::load(target, path).status == Status::FormatError &&
          serialize(target) == serialize(source), "un archivo Merkle truncado solo afecta la copia provisional");
}

} // namespace

TX main() {
    TestDirectory work;
    test_vectors(work.path);
    test_tree<BTree<BTreeAscTraits<TX>>>(work.path / "btree.txt");
    test_tree<BStarTree<BTreeAscTraits<TX>>>(work.path / "bstar.txt");
    test_hash_table(work.path / "table.txt");
    test_load_errors(work.path);
    test_save_errors(work.path);
    test_custom(work.path / "custom.txt");
    test_parallel_saves(work.path);
    test_merkle(work.path / "merkle.txt");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
