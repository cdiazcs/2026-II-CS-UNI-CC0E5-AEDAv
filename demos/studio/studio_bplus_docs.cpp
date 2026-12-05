#include "studio_bplus_panels.h"
#include "../../containers/trees/bplus_tree_validator.h"
#include "../../utilities/layouts/bplus_tree_layout.h"
#include "../../utilities/side_by_side.h"
#include <sstream>

namespace aedav::studio {

Preview bplusDocumentation(Index topic) {
    struct Topic {
        const Char *title, *description, *api, *cost, *test;
    };
    constexpr Topic topics[]{
        {"Arquitectura", "Los registros y sus Ref viven en hojas enlazadas. Los separadores guían hacia el hijo derecho.",
         "BPlusTraits · BPlusPage · BaseBPlusTree", "Cada página reserva espacio según el orden m.", "bplus_page_test.cpp"},
        {"Inserción", "Inserta en la hoja; al dividirla, sube la primera clave de la derecha. Una cascada puede crear raíz.",
         "BaseBPlusTree::insert · insert_coordinated", "Búsqueda O(h log m), más desplazamientos y preparación de páginas.",
         "bplus_leaf_split_test.cpp · bplus_internal_split_test.cpp"},
        {"Eliminación", "Tras el borrado, pide prestado al vecino con excedente o fusiona si no lo hay. La raíz puede bajar un nivel.",
         "BaseBPlusTree::remove · balance_leaves · balance_internals", "Búsqueda más reequilibrado y reparación de separadores.",
         "bplus_remove_test.cpp"},
        {"Búsqueda e iteradores", "find devuelve una copia. rangeSearch copia [desde, hasta) recorriendo las hojas. El iterador es prestado.",
         "find · rangeSearch · snapshot · BPlusIterator", "O(h log m + k) para devolver k registros de un rango.",
         "bplus_query_iterator_test.cpp"},
        {"Persistencia", "FilePersistence conserva el orden del destino. BPLUS guarda también ORDER y COUNT. Se reconstruyen registros.",
         "FilePersistence · BPlusTreePersistence", "Escritura lineal en el texto emitido, más copia de páginas para BPLUS.",
         "bplus_persistence_test.cpp · all_containers_persistence_test.cpp"},
        {"Concurrencia", "Un mutex recursivo por árbol serializa lectura y escritura. Las copias se pueden observar tras liberar el bloqueo.",
         "ContainerCore::mutex · find · snapshot · BPlusTreeValidator", "La espera depende de la contención; snapshot copia n registros.",
         "bplus_concurrency_test.cpp · studio_concurrency_test.cpp"},
        {"Invariantes", "La hoja guarda hasta m−1 registros y al menos piso(m/2) fuera de la raíz. Las hojas tienen igual profundidad.",
         "BPlusTreeValidator · minRecords · minChildren", "El validador visita registros, páginas y enlaces en ambos sentidos.",
         "bplus_validator_test.cpp"},
        {"Complejidades", "h es la altura, m el orden y n la cantidad de registros. Reconstruir llama insert para cada registro.",
         "childPosition · lowerBound · rebuild · snapshot", "Descenso binario O(h log m). Copiar registros con snapshot cuesta O(n).",
         "bplus_rebuild_test.cpp · bplus_query_iterator_test.cpp"},
        {"API y pruebas", "El alias BPlusTree reúne consulta, recorridos, Printable, Readable y Drawable mediante Mixins.",
         "BPlusTree · BPlusAscTraits · BPlusTreeLayout", "El layout recorre páginas y calcula posiciones según las etiquetas.",
         "bplus_layout_test.cpp · bplus_lifecycle_test.cpp"}
    };
    if (topic >= std::size(topics)) throw std::out_of_range("Tema B+ inexistente");
    const auto& entry = topics[topic];
    ConcurrentTree tree(4);
    for (TX key : {10, 20, 30, 40, 50, 60}) tree.insert(key, key / 10);
    std::string example = "Ejemplo ejecutado: seis claves de orden 4.";
    if (topic == 1) {
        const auto before = tree.height();
        const bool inserted = tree.insert(35, -7);
        example = "insert(35, -7): " + std::string(inserted ? "insertado" : "rechazado") +
            " · altura " + std::to_string(before) + " → " + std::to_string(tree.height());
    } else if (topic == 2) {
        const bool removed = tree.remove(10);
        example = "remove(10): " + std::string(removed ? "eliminado" : "ausente") + " · registros " + std::to_string(tree.size());
    } else if (topic == 3) {
        const auto range = tree.rangeSearch(20, 50);
        example = "rangeSearch(20, 50):";
        for (const auto& node : range) example += " " + std::to_string(node.value()) + "/" + std::to_string(node.getRef());
    } else if (topic == 4) {
        std::ostringstream stream;
        stream << tree;
        example = "Salida real de Printable: " + std::move(stream).str();
    } else if (topic == 5) {
        const auto copy = tree.snapshot();
        tree.insert(70, 7);
        example = "snapshot(): " + std::to_string(copy.size()) + " registros · árbol actualizado: " + std::to_string(tree.size());
    }
    BPlusTreeValidator validator(tree);
    const bool valid = validator.run();
    Preview view;
    view.diagram = console_lines(BPlusTreeLayout(30)(tree));
    view.detail = {"B+ · Centro de documentación", entry.title, entry.description, std::move(example)};
    view.metrics = {{"Orden", std::to_string(tree.order())}, {"Altura", std::to_string(tree.height())},
        {"Páginas", std::to_string(validator.statistics().pages)}, {"Validación del ejemplo", valid ? "OK" : validator.error()}};
    view.results = {{"API", entry.api}, {"Complejidad", entry.cost}, {"Pruebas", entry.test},
                    {"Fuente", "Doxygen → grupo Árbol B+ (make docs)"}};
    return view;
}

}
