#include "../utilities/persistence/bplus_tree_persistence.h"
#include <iostream>
#include <sstream>

namespace {
namespace fs = std::filesystem;
using Tree = BPlusTree<BPlusAscTraits<TX>>;
using Status = PersistenceStatus;

struct TestDirectory {
    fs::path path;

    TestDirectory() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        for (Size attempt{}; ; ++attempt) {
            path = fs::temp_directory_path() /
                   ("aedav-bplus-persistence-" + std::to_string(stamp) + "-" + std::to_string(attempt));
            if (fs::create_directory(path)) break;
        }
    }
    ~TestDirectory() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

Size checks{}, failures{};
void check(bool pass, std::string_view label) {
    ++checks;
    if (!pass) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

std::string serialize(const auto& tree) {
    std::ostringstream output;
    output << tree;
    return output.str();
}

template <typename Container>
void round_trip(const Container& source, const fs::path& path) {
    Container destination(8);
    check(bool(FilePersistence::save(source, path)), "guardado genérico");
    check(bool(FilePersistence::load(destination, path)), "carga genérica");
    check(destination.order() == 8 && destination.size() == source.size() &&
              validateBPlusTree(destination).empty() && serialize(destination) == serialize(source),
          "genérico conserva orden del destino y todos los registros");
    check(bool(BPlusTreePersistence::save(source, path)), "guardado BPLUS");
    check(bool(BPlusTreePersistence::load(destination, path)), "carga BPLUS");
    check(destination.order() == source.order() && destination.size() == source.size() &&
              validateBPlusTree(destination).empty() && serialize(destination) == serialize(source),
          "BPLUS recupera orden, registros y referencias");
}

struct MagnitudeLess {
    bool operator()(TX a, TX b) const {
        const TXX left = a, right = b;
        return (left < 0 ? -left : left) < (right < 0 ? -right : right);
    }
};
using MagnitudeTree = BPlusTree<BPlusTraits<TX, MagnitudeLess>>;

void invalid_files(const fs::path& path) {
    MagnitudeTree target(8);
    target.insert(-40, -45);
    check(BPlusTreePersistence::load(target, path).status == Status::OpenError, "inexistente");
    for (const auto* text : {
        "OTHER 1\nORDER 5\nCOUNT 1\n[(3,4)]",
        "BPLUS 2\nORDER 5\nCOUNT 1\n[(3,4)]",
        "BPLUS 1\nORDER 2\nCOUNT 1\n[(3,4)]",
        "BPLUS 1\nORDER -5\nCOUNT 1\n[(3,4)]",
        "BPLUS 1\nORDER 65537\nCOUNT 0\n[]",
        "BPLUS 1\nORDER 5\nCOUNT -1\n[]",
        "BPLUS 1\nORDER 5\nCOUNT 2\n[(3,4)]",
        "BPLUS 1\nORDER 5\nCOUNT 0\n[(3,4)]",
        "BPLUS 1\nORDER 5\nCOUNT 1\n[(3,4)",
        "BPLUS 1\nORDER 5\nCOUNT 1\n[(x,4)]",
        "BPLUS 1\nORDER 5\nCOUNT 1\n[(3,x)]",
        "BPLUS 1\nORDER 5\nCOUNT 2\n[(3,4),(-3,6)]",
        "BPLUS 1\nORDER 5\nCOUNT 1\n[(3,4)] extra"
    }) {
        std::ofstream output(path);
        output << text;
        output.close();
        check(bool(output), "escribir caso de error");
        check(BPlusTreePersistence::load(target, path).status == Status::FormatError, text);
        check(target.order() == 8 && serialize(target) == "[(-40,-45)]" &&
                  validateBPlusTree(target).empty(), "preserva destino");
    }
}

void failed_save(const fs::path& path) {
    Tree original(5);
    original.insert(3, -8);
    check(bool(BPlusTreePersistence::save(original, path)), "archivo anterior válido");
    const Tree unsupported(BPlusTreePersistence::MaxOrder + 1);
    check(BPlusTreePersistence::save(unsupported, path).status == Status::WriteError,
          "fallo reproducible del serializador");
    Tree restored;
    check(bool(BPlusTreePersistence::load(restored, path)) && restored.order() == original.order() &&
              serialize(restored) == serialize(original), "preserva archivo anterior");
    for (const auto& entry : fs::directory_iterator(path.parent_path()))
        check(!entry.path().filename().string().starts_with(".aedav-save-"), "limpia temporales");
}
}

TX main() {
    const TestDirectory work;
    const auto path = work.path / "roundtrip.txt";
    Tree tree(5);
    round_trip(tree, path);
    tree.insert(-10, -30);
    round_trip(tree, path);
    for (const TX count : {100, 1000, 10000}) {
        for (TX key = 1; key < count; ++key) tree.insert(key, -key);
        round_trip(tree, path);
        Tree restored(3);
        check(bool(BPlusTreePersistence::load(restored, path)) &&
                  restored.insert(-20, -42) && restored.remove(1) &&
                  restored.size() == tree.size() && validateBPlusTree(restored).empty(),
              "modificaciones posteriores");
    }
    BPlusTree<BPlusDescTraits<TX>> descending(3);
    MagnitudeTree custom(7);
    for (TX key = -30; key < 0; ++key) {
        descending.insert(key, key - 1);
        custom.insert(key, key - 1);
    }
    round_trip(descending, path);
    round_trip(custom, path);
    BPlusTree<BPlusAscTraits<std::string>> strings(4);
    strings.insert("a, [b] (\"c\") \\d\n", -10);
    strings.insert("", -20);
    round_trip(strings, path);
    invalid_files(work.path / "invalid.txt");
    failed_save(work.path / "previous.txt");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
