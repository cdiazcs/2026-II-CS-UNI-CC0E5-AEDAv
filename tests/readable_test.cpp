#include "../containers/vector.h"
#include "../containers/hash_table.h"
#include "../containers/trees/bstar_tree.h"
#include "../containers/trees/btree_validator.h"
#include <iostream>
#include <sstream>
#include <string>
#include <string_view>

namespace {

Size checks{};
Size failures{};

void check(bool result, std::string_view description) {
    ++checks;
    if (result) return;
    ++failures;
    std::cerr << "FALLO: " << description << '\n';
}

using Numbers = Vector<VectorAscTraits<TX>>;
using Strings = Vector<VectorAscTraits<std::string>>;

struct TaggedValue {
    TX number;

    explicit TaggedValue(TX value) : number(value) {}

    friend std::ostream& operator<<(std::ostream& stream, const TaggedValue& value) {
        return stream << '{' << value.number << '}';
    }

    friend std::istream& operator>>(std::istream& stream, TaggedValue& value) {
        Char opening, closing;
        if ((stream >> opening >> value.number >> closing) && (opening != '{' || closing != '}'))
            stream.setstate(std::ios::failbit);
        return stream;
    }
};

std::string print(const auto& value) {
    std::ostringstream output;
    output << value;
    return output.str();
}

void checkInput(std::string_view input, std::string_view expected, std::string_view description) {
    Numbers target;
    target.push_back(99, 90);
    std::istringstream stream{std::string(input)};
    stream >> target;
    check(!stream.fail() && print(target) == expected, description);
}

void testLists() {
    checkInput("[]", "[]", "contenedor vacío reemplaza contenido");
    checkInput("[(2,20)]", "[(2,20)]", "un nodo");
    checkInput("[(2,20),(1,10)]", "[(2,20),(1,10)]", "múltiples nodos conservan el orden");
    checkInput("  [ \n ( 2 , -20 ) , ( 1 , 10 ) \t ] ", "[(2,-20),(1,10)]",
               "espacios y referencia negativa");

    struct InvalidInput {
        std::string_view text;
        std::string_view description;
    };
    constexpr InvalidInput invalid[] = {
        {"x]", "delimitador inicial incorrecto"},
        {"[{2,20)]", "apertura incorrecta del nodo"},
        {"[(2,20}]", "cierre incorrecto del nodo"},
        {"[(2;20)]", "separador incorrecto del nodo"},
        {"[(2 20)]", "coma faltante en el nodo"},
        {"[(2,20)(1,10)]", "coma faltante entre nodos"},
        {"[(2,20);(1,10)]", "separador incorrecto entre nodos"},
        {"[(2,20),(1,", "entrada truncada después de un nodo válido"},
        {"[(2,20),]", "coma sobrante"},
        {"[(2,20)", "cierre del contenedor faltante"},
        {"", "entrada vacía"},
    };

    for (const auto& [text, description] : invalid) {
        Numbers target;
        target.push_back(99, 90);
        std::istringstream stream{std::string(text)};
        stream >> target;
        check(stream.fail(), description);
        check(print(target) == "[(99,90)]", "entrada inválida preserva el destino");
    }

    Numbers first;
    Numbers second;
    Numbers third;
    std::istringstream chain{"[(2,-20)] []\n[(3,30)]"};
    chain >> first >> second >> third;
    check(!chain.fail() && print(first) == "[(2,-20)]" &&
          second.empty() && print(third) == "[(3,30)]", "lecturas consecutivas");

    Numbers original;
    original.push_back(-5, -50);
    original.push_back(8, 80);
    Numbers restored;
    std::stringstream roundTrip;
    roundTrip << original;
    roundTrip >> restored;
    check(!roundTrip.fail() && print(restored) == print(original), "round-trip numérico");
}

void testNodes() {
    for (const auto* text : {"{2,20)", "(2;20)", "(2,20}", "(2,", "(2,abc)"}) {
        GeneralNode<TX> node(99, 90);
        std::istringstream stream{text};
        stream >> node;
        check(stream.fail() && node.getValue() == 99 && node.getRef() == 90,
              "GeneralNode conserva valor y referencia ante formato inválido");
    }

    std::istringstream valid{"(2,-20)"};
    GeneralNode<TX> node(99, 90);
    valid >> node;
    check(!valid.fail() && node.getValue() == 2 && node.getRef() == -20,
          "GeneralNode actualiza valor y referencia");

    GeneralNode<TaggedValue> custom(TaggedValue{99}, 90);
    std::istringstream tagged{"({5},-2) ({7},8}"};
    tagged >> custom;
    check(!tagged.fail() && print(custom) == "({5},-2)", "GeneralNode usa el operador del tipo personalizado");
    tagged >> custom;
    check(tagged.fail() && print(custom) == "({5},-2)", "valor personalizado preservado ante cierre inválido");
}

void testStrings() {
    Strings oldFormat;
    std::istringstream legacy{"[(Hello,1),(World ,2)]"};
    legacy >> oldFormat;
    check(!legacy.fail() && oldFormat.size() == 2 &&
          oldFormat[0].getValue() == "Hello" && oldFormat[1].getValue() == "World",
          "lee cadenas simples del formato anterior");

    for (const auto* value : {"simple", " con espacios, (y [delimitadores]) ",
                             "comillas \" y barra \\ y salto\n", ""}) {
        Strings source;
        source.push_back(value, -4);
        Strings restored;
        std::stringstream stream;
        stream << source;
        stream >> restored;
        check(!stream.fail() && restored.size() == 1 &&
              restored[0].getValue() == value && restored[0].getRef() == -4,
              "round-trip de cadena");
    }

    std::istringstream incomplete{"[(\"cadena sin cerrar,1)]"};
    incomplete >> oldFormat;
    check(incomplete.fail() && oldFormat.size() == 2 && oldFormat[0].getValue() == "Hello",
          "cadena sin comilla de cierre preserva el destino");
}

void testHashTable() {
    using Entry = HashEntry<std::string, std::string>;
    using Table = HashTable<HashTableTraits<std::string, std::string>>;

    Entry entry("k:(", "v,\"\\");
    std::stringstream direct;
    direct << entry;
    Entry read;
    direct >> read;
    check(!direct.fail() && read.getKey() == entry.getKey() && read.getValue() == entry.getValue(),
          "round-trip directo de HashEntry");

    Table source;
    source.push_back(entry, -2);
    std::stringstream stream;
    stream << source;
    check(stream.str() == "[((\"k:(\":\"v,\\\"\\\\\"),-2)]", "HashEntry conserva el formato anidado");
    Table destination;
    stream >> destination;
    check(!stream.fail() && print(destination) == print(source), "round-trip de HashTable");

    std::istringstream malformed{"[((\"k\";\"v\"),2)]"};
    malformed >> destination;
    check(malformed.fail() && print(destination) == print(source), "HashTable preserva el destino ante separador anidado inválido");
}

template <typename Tree>
void testTree() {
    Tree source(5);
    for (TX key = 15; key > 0; --key) source.push_back(key, -key);
    for (Size order : {Size{5}, Size{8}}) {
        Tree restored(order);
        restored.push_back(-99, 99);
        std::stringstream stream;
        stream << source;
        stream >> restored;
        check(!stream.fail() && restored.order() == order && print(restored) == print(source) &&
              validateBTree(restored).empty(), "round-trip B/B* con el orden propio del destino");
    }
}

} // namespace

TX main() {
    testLists();
    testNodes();
    testStrings();
    testHashTable();
    testTree<BTree<BTreeAscTraits<TX>>>();
    testTree<BStarTree<BTreeAscTraits<TX>>>();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
