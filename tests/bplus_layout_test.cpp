#include "../containers/trees/bplus_tree_validator.h"
#include "../utilities/layouts/bplus_tree_layout.h"
#include "../utilities/side_by_side.h"
#include "bplus_test_support.h"
#include <iostream>

namespace {
Size checks{}, failures{};

void check(bool ok, std::string_view label) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

bool edge(const VisualGraph& graph, TX from, TX to, VisualEdgeRole role) {
    for (const auto& item : graph.edges) {
        const auto& candidate = item.value();
        if (candidate.from_id == from && candidate.to_id == to && candidate.role == role) return true;
    }
    return false;
}

template <typename Tree>
struct ObservedTree : Tree {
    using Tree::Tree;
    const auto* root() const { return this->getRoot(); }
    const auto* first() const { return this->m_firstLeaf; }
    const auto* last() const { return this->m_lastLeaf; }
};

void geometry(const VisualGraph& graph) {
    bool bounded = graph.height > 0 && graph.width > 0;
    bool separated = true;
    for (Index i{}; i < graph.nodes.size(); ++i) {
        const auto& a = graph.nodes[i].value();
        const TX width = visible_length(a.label);
        bounded = bounded && a.x >= 0 && a.y >= 0 && a.y < graph.height && a.x + width <= graph.width;
        for (Index j = i + 1; j < graph.nodes.size(); ++j) {
            const auto& b = graph.nodes[j].value();
            const TX otherWidth = visible_length(b.label);
            if (a.y == b.y)
                separated = separated && (a.x + width <= b.x || b.x + otherWidth <= a.x);
        }
    }
    check(bounded, "dimensiones contienen todas las etiquetas");
    check(separated, "etiquetas de un nivel sin solapamiento");
}

template <typename Tree>
void graphMatches(const Tree& tree, const VisualGraph& graph) {
    BPlusTreeValidator validator(tree);
    check(validator.run() && graph.nodes.size() == validator.statistics().pages &&
          graph.edges.size() == validator.statistics().pages + validator.statistics().leaves - 2,
          "número de páginas, enlaces y aristas");
    SimpleVector<const typename Tree::Page*> pages;
    pages.push_back(tree.getRoot());
    TX nextId = 1;
    TX leafY = -1;
    TX previousLeaf = -1;
    bool matches = true;
    for (Index i{}; i < pages.size(); ++i) {
        const auto* page = pages[i].value();
        const auto& node = graph.nodes[i].value();
        std::ostringstream expected;
        expected << (page->isLeaf() ? "H[" : "I[");
        if (page->isLeaf()) {
            if (leafY < 0) leafY = node.y;
            matches = matches && leafY == node.y;
            if (previousLeaf >= 0) {
                const auto& previous = graph.nodes[previousLeaf].value();
                matches = matches && previous.x < node.x &&
                          edge(graph, previousLeaf, node.id, VisualEdgeRole::LeafLink);
            }
            previousLeaf = node.id;
            for (Index j{}; j < page->recordCount(); ++j) {
                if (j) expected << ',';
                expected << page->record(j);
            }
        } else {
            for (Index j{}; j < page->separatorCount(); ++j) {
                if (j) expected << '|';
                expected << page->separator(j);
            }
            for (Index j{}; j < page->childCount(); ++j) {
                matches = matches && edge(graph, node.id, nextId++, VisualEdgeRole::Structural);
                pages.push_back(page->child(j));
            }
        }
        expected << ']';
        matches = matches && node.label == expected.str();
    }
    check(matches && pages.size() == graph.nodes.size(), "aristas, separadores, pares, orden y nivel de hojas");
    geometry(graph);
}

template <typename Traits>
void projection() {
    ObservedTree<BPlusTree<Traits>> tree(3);
    const BPlusTreeLayout layout{};
    const auto empty = layout(tree);
    check(empty.nodes.empty() && empty.edges.empty() && !empty.height && !empty.width,
          "proyección vacía");
    check(BPlusTreeLayout(2)(tree).nodes.empty(), "búsqueda vacía");
    tree.push_back(1, -17);
    auto graph = layout(tree);
    check(graph.nodes.size() == 1 && graph.nodes[0].value().label == "H[(1,-17)]" &&
          graph.edges.empty(), "una hoja con referencia");
    tree.push_back(2, -34);
    tree.push_back(3, -51);
    graphMatches(tree, layout(tree));
    for (TX value = 4; value <= 14; ++value) tree.push_back(value, -17 * value);
    check(tree.height() > 2, "fixture multinivel");
    const auto before = bplus_test::snapshot(tree);
    graph = layout(tree);
    graphMatches(tree, graph);
    const auto key = tree.getRoot()->separator(0);
    const auto found = BPlusTreeLayout(key)(tree);
    const auto absent = BPlusTreeLayout(99)(tree);
    Size visited{}, hits{}, absentVisited{}, absentHits{};
    for (Index i{}; i < found.nodes.size(); ++i) {
        const auto& label = found.nodes[i].value().label;
        const auto& none = absent.nodes[i].value().label;
        visited += label.starts_with('*');
        hits += label.starts_with("*H[") && label.find(">(" + std::to_string(key) + ",") != std::string::npos;
        absentVisited += none.starts_with('*');
        absentHits += none.find('>') != std::string::npos;
    }
    check(visited == tree.height() && hits == 1 && tree.contains(key), "igualdad con separador resalta registro de hoja");
    check(absentVisited == tree.height() && absentHits == 0, "búsqueda ausente termina en hoja");
    check(bplus_test::snapshot(tree) == before && validateBPlusTree(tree).empty(),
          "proyección conserva estructura, pares, separadores y enlaces");
    bool removed = true;
    for (TX value = 2; value <= 14; ++value) {
        removed = tree.remove(value) && removed;
        check(validateBPlusTree(tree).empty(), "estructura válida después de borrar");
    }
    check(removed && tree.height() == 1 && layout(tree).nodes.size() == 1,
          "proyección tras contracción de raíz");
    tree.clear();
    std::ostringstream stream;
    ConsoleGraphRenderer renderer(stream, ConsoleLineStyle::Ascii);
    renderer.render(graph);
    check(graph.nodes.size() > 1 && stream.str().find("H[") != std::string::npos &&
          stream.str().find('=') != std::string::npos,
          "grafo materializado conserva datos y enlace distinguible después de clear");
}

void drawable() {
    BPlusTree<BPlusAscTraits<TX>> tree(3);
    for (TX key : {1, 2, 3, 4, 5}) tree.push_back(key, -key);
    std::ostringstream output;
    ConsoleGraphRenderer renderer(output);
    tree.draw(BPlusTreeLayout(3), renderer);
    check(output.str().find(">(3,-3)<") != std::string::npos &&
          output.str().find("═") != std::string::npos && validateBPlusTree(tree).empty(),
          "Drawable y render existente proyectan etiqueta y enlaces lógicos");
}
} // namespace

TX main() {
    projection<BPlusAscTraits<TX>>();
    projection<BPlusDescTraits<TX>>();
    drawable();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
