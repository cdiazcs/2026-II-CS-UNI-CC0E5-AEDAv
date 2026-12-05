#include "../demos/studio/studio.h"
#include "../demos/studio/studio_ui.h"
#include "../demos/studio/studio_persistence.h"
#include "../demos/studio/studio_graph.h"
#include "../utilities/persistence/graph_persistence.h"
#include "../utilities/persistence/bplus_tree_persistence.h"
#include <iostream>
#include <limits>
#include <sstream>

namespace {
using namespace aedav::studio;
Size checks{}, failures{};

void check(bool condition, std::string_view label) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FALLO: " << label << '\n';
    }
}

bool contains(std::string_view text, std::string_view fragment) {
    return text.find(fragment) != text.npos;
}

std::string script(std::string_view keys, std::string_view module = {}, Size width = 100, TX expected = 0) {
    std::istringstream input{std::string(keys)};
    std::ostringstream output;
    check(run(input, output, module, width) == expected, "código del Studio");
    auto text = std::move(output).str();
    check(!contains(text, "\033"), "salida redirigida sin ANSI");
    std::istringstream lines(text);
    bool fits = true;
    for (std::string line; std::getline(lines, line);) fits &= visible_length(line) <= width;
    check(fits, "líneas dentro del ancho disponible");
    return text;
}

void navigation() {
    const auto text = script("1\n1\nr\n2\n99\nr\n3\n1\nr\n4\n1\nq\n");
    for (const auto token : {"OPERACIONES", "camino de búsqueda de 30", "[(8,0),(13,0),(21,0),(34,0)]",
                             "Lectura de", "[AVISO] Selección inválida", "A Estación", "Laboratorio espacial",
                             "[RUNNING] Estructura", "[RUNNING] Árbol actual"})
        check(contains(text, token), token);
    check(contains(script("m 4\n\nq\n", "containers"), "Espacio vacío"), "cambio directo y Enter");
    check(contains(script("", "bplus"), "Registros"), "EOF al entrar en un módulo");
    check(contains(script("", "otro", 100, 2), "Módulo desconocido"), "rechaza alias ajeno");
    check(contains(script("q\n", "astar"), "[PASS]"), "acceso directo ejecuta y valida A*");
    const auto spatial = script("7\n5\n3\n3\n14\n4\n0 0 2 2\n9\n1\n2\nnegativo -3 -10 -4 -10 -4\n"
                                "6\n6\n1\n8\n14\n11\n10\nq\n", "rtree");
    check(contains(spatial, "Nueva raíz P") && contains(spatial, "Coincidencias: 1") &&
          contains(spatial, "Se requiere confirmar con SI") && contains(spatial, "JERARQUÍA") &&
          contains(spatial, "Inserción publicada"), "operaciones espaciales reales");
    const auto narrow = script("2\na 1 -2 -2 0 0\n14\n4\n0 0 0 0\nq\n", "rtree", 36);
    check(contains(narrow, "Coincidencias: 1") && contains(narrow, "ESPACIO 2D"), "laboratorio espacial estrecho");
    if (!WithVTK) {
        const auto skipped = script("v\nq\n", "graph");
        check(contains(skipped, "[SKIP] VTK no disponible"), "VTK ausente se omite");
        check(!contains(skipped, "[PASS]"), "omisión de VTK sin aprobación falsa");
    }
}

void composition() {
    const StudioUI ui(105, true), plain(20, false);
    const auto cyan = styled("árbol").bright_cyan().str();
    check(visible_length(cyan) == 5, "métrica ANSI y UTF-8 reutilizada");
    const auto panel = ui.panel("Título", {cyan, "contenido más largo"}, 14);
    check(std::ranges::all_of(panel, [](const auto& line) { return visible_length(line) == 14; }), "bordes alineados");
    const auto table = ui.table({{cyan, "3"}, {"vertices", "10"}}, 30);
    check(visible_length(table[0].substr(0, table[0].find('3', cyan.size()))) == 10, "columna tras estilo ANSI");
    check(plain.table({{cyan, "3"}}, 20).front() == "árbol  3", "tabla plana");
    const auto wrapped = ui.wrap(cyan, 2);
    check(wrapped.size() == 3 && wrapped[1].starts_with("\033[") && wrapped[1].ends_with("\033[0m"), "estilo entre líneas");
    check(plain.progress(0, 0, 4) == "[────] 0/0", "progreso sin total");
    check(plain.progress(20, 10, 4) == "[━━━━] 10/10", "progreso acotado");
    check(plain.progress(1, 2, 4) == "[━━──] 1/2", "progreso parcial");
    const Size max = std::numeric_limits<Size>::max();
    check(plain.progress(max - 1, max, 4).starts_with("[━━━─]"), "progreso sin desbordamiento");
    check(plain.status(Status::Pass) == "[PASS]" && plain.status(Status::Fail) == "[FAIL]" &&
          plain.status(Status::Skip) == "[SKIP]" && plain.status(Status::Pending) == "[PENDING]" &&
          plain.status(Status::Running) == "[RUNNING]", "etiquetas sin color");

    const auto wide = script("", "graph", 120);
    const auto medium = script("", "graph", 88);
    const auto narrow = script("", "graph", 27);
    check(contains(wide, "[A]") && contains(medium, "[A]"), "grafo renderizado en ambos diseños laterales");
    check(contains(narrow, "A → B (4)") && contains(narrow, "Dirigido"), "vista estrecha conserva conexiones y dirección");
    check(contains(script("", "bplus", 21), "H["), "vista estrecha conserva las páginas");
}

void persistence() {
    SessionFiles files;
    const auto external = files.file("datos con espacios.txt");
    const auto corrupt = files.file("invalido.txt");
    const auto output = files.file("nuevo.txt");
    writeFixture(external, "[(9,-1),(9,4),(2,7)]");
    writeFixture(corrupt, "[(40,80),");
    const auto data = script("6\n2\n2\n" + external.string() + "\n3\n" + output.string() +
                             "\n2\n" + corrupt.string() + "\n3\n" + output.string() +
                             "\n7\n5\n10\nq\n", "containers");
    check(fileFragment(output, 200) == "[(9,-1),(9,4),(2,7)]", "carga y guardado conservan duplicados y referencias");
    check(contains(data, "[FAIL] formato rechazado · registros actuales: 3"), "rechaza archivo truncado y preserva destino");
    check(contains(data, "[FAIL] el archivo ya existe"), "protege un destino externo existente");
    check(contains(data, "[PASS] Escenarios de recuperación") && contains(data, "[PASS] Tabla de verificación"),
          "escenarios de error y matriz de soporte");
    check(contains(data, "Stack / Queue") && contains(data, "SKIP") && !contains(data, "[PENDING]"),
          "estructuras ausentes y operaciones integradas");
    const auto longFile = files.file("largo.txt");
    writeFixture(longFile, std::string(900, 'x') + "NO MOSTRAR");
    const auto inspection = script("8\n" + longFile.string() + "\nq\n", "containers", 37);
    check(contains(inspection, "768 bytes") && !contains(inspection, "NO MOSTRAR"), "inspector acotado");
}

void bplusPersistence() {
    const auto generic = script("5\n7\n7\n7\n7\n7\n7\n8\nq\n", "bplus", 120);
    const auto special = script("6\n7\n7\n7\n7\n7\n7\n8\n9\nq\n", "bplus", 100);
    check(contains(generic, "7 → 7") && contains(generic, "Claves, referencias e iteración"), "genérica conserva orden destino");
    check(contains(special, "7 → 4") && contains(special, "BPLUS 1") && contains(special, "ORDER 4"), "especializada recupera el orden");
    for (const auto* text : {&generic, &special}) {
        check(contains(*text, "Paso 1 · Original construido") && contains(*text, "Paso 6 · Comparación"),
              "secuencia real de inicio a fin");
        check(contains(*text, "Búsquedas y rangos") && contains(*text, "Invariantes y enlaces") &&
              !contains(*text, "[FAIL]"), "validación y consultas de ambos árboles");
        check(contains(*text, "Archivos inválidos probados sobre un destino poblado."), "preservación del destino");
    }
    check(contains(special, "Etapa 0 / 6"), "reinicia la sesión de persistencia");
    const auto narrow = script("2\n7\n7\n7\n7\n7\nq\n", "bplus", 34);
    check(contains(narrow, "ORIGINAL") && contains(narrow, "DESTINO"), "comparación vertical");

    using Tree = BPlusTree<BPlusAscTraits<TX>>;
    SessionFiles files;
    for (const bool specialized : {false, true}) {
        const auto archive = files.file("limites");
        for (const Size count : {Size{0}, Size{1}, Size{45}}) {
            Tree original(4), target(8);
            target.insert(900, 5);
            for (Index i{}; i < count; ++i) original.insert(as<TX>(i) - 19, -as<Ref>(i));
            const auto saved = specialized ? BPlusTreePersistence::save(original, archive) : FilePersistence::save(original, archive);
            const auto loaded = specialized ? BPlusTreePersistence::load(target, archive) : FilePersistence::load(target, archive);
            check(saved && loaded && serialized(original) == serialized(target) &&
                  target.order() == (specialized ? 4 : 8) && validateBPlusTree(target).empty(),
                  "vacío, singleton y varios niveles sobre un destino poblado");
        }
    }
}

void concurrencyAndDocs() {
    const auto concurrent = script("3\n1\nB 4 64 17 50 4 1\n2\n4\n3\nr\nq\n", "bplus");
    for (const auto label : {"Claves compartidas", "PROGRESO", "Completadas", "Rechazos",
                             "Comprobación del árbol y la carga final.", "Benchmark validado"})
        check(contains(concurrent, label), label);
    check(!contains(concurrent, "[FAIL]"), "concurrencia y benchmark verificados");
    const auto invalid = script("3\n1\nA 3 -4 17 50 4 1\nq\n", "bplus");
    check(contains(invalid, "[FAIL] Configuración inválida"), "configuración inválida visible");
    const auto education = script("4\n2\n3\n4\n5\n6\n7\n8\n9\nr\nq\n", "bplus", 38);
    for (const auto label : {"Centro de documentación", "bplus_page_test.cpp", "rangeSearch(20, 50)",
                             "studio_concurrency_test.cpp", "Complejidades", "bplus_layout_test.cpp"})
        check(contains(education, label), label);
    check(!contains(education, "[PENDING]"), "los temas se pueden abrir y paginar");
}

void graphLab() {
    const auto views = script("6\n2\n6\n3\n6\n4\n9\nA\nq\n", "graph", 100);
    for (const auto label : {"Cuadrícula", "MATRIZ DE ADYACENCIA", "LISTA", "sin vecinos", "INSPECTOR DE VÉRTICE"})
        check(contains(views, label) || (std::string_view(label) == "LISTA" && contains(views, "Lista de adyacencia")), label);
    const auto edited = script("8\n7\n7\n1\nA \"Nodo inicial\" 10\n1\nB Otro -5\n2\nA B 0\n2\nA A 3\n2\nA B 1\n3\nB\n6\nr\nq\n", "graph");
    check(contains(edited, "Grafo vacío") && (contains(edited, "A ─ B (0)") || contains(edited, "B ─ A (0)")) &&
          contains(edited, "Operación rechazada por Graph") && contains(edited, "Validador: OK"), "edición y rechazos");
    SessionFiles files;
    const auto path = files.file("grafo con espacios.graph");
    const auto archives = script("8\n2\n2\n4\n5\n1\n" + path.string() + "\n1\n" + path.string() +
                                 "\n2\n" + path.string() + "\nq\n", "graph");
    check(contains(archives, "GRAPH 1") && contains(archives, "DIRECTED 0") && contains(archives, "Round-trip GRAPH") &&
          contains(archives, "ya existe") && contains(archives, "[PASS] Archivos inválidos"), "persistencia y no sobrescritura");
    const auto narrow = script("2\n4\nq\n", "graph", 34);
    check(contains(narrow, "ORIGINAL") && contains(narrow, "DESTINO"), "comparación adaptativa");
    const auto work = script("3\n1\nG 4 64 17 50 1 U\n2\n3\nq\n", "graph");
    check(contains(work, "Rutas A* verificadas") && contains(work, "Benchmark validado") &&
          !contains(work, "[FAIL]"), "concurrencia de grafos en el Studio");

    GraphModel graph(GraphDirection::Undirected);
    graph.addVertex("origen-extenso", "texto", 14);
    graph.addVertex("B", "b", -6);
    graph.addVertex("aislado", "", 8);
    graph.addEdge("origen-extenso", "B", 0);
    const auto scene = aedav::visual::projectGraph(graph);
    const auto matrix = graphPresentation(scene, GraphLayout::Matrix, "aislado");
    Size zeros{};
    for (const auto& row : matrix.matrix) for (const auto& cell : row) zeros += cell == "0";
    check(zeros == 2 && contains(matrix.inspector.back(), "Sin conexiones"), "simetría, cero y aislado");
    check(!graphPresentation(scene, GraphLayout::Circle).diagram.empty(), "etiqueta larga abreviada en el lienzo");
    GraphModel paged(GraphDirection::Directed);
    for (Index i{}; i < 9; ++i) paged.addVertex(std::to_string(i));
    const auto positions = aedav::visual::projectGraph(paged);
    paged.addEdge(positions.vertices[0].value().id, positions.vertices[8].value().id, 99);
    const auto block = graphPresentation(aedav::visual::projectGraph(paged), GraphLayout::Matrix, {}, 0, 8);
    check(block.matrix.at(1).at(1) == "99", "bloques de matriz con filas y columnas independientes");
    VisualGraph directed;
    directed.directed = directed.directionalArrows = true;
    directed.nodes.push_back({0, "[a]", 0, 0});
    directed.nodes.push_back({1, "[b]", 18, 0});
    directed.edges.push_back({0, 1, VisualEdgeRole::Structural, {}, false, true});
    const auto arrows = console_lines(directed);
    check(contains(arrows.front(), "◄") && contains(arrows.front(), "►"), "flechas recíprocas");
    for (const Size count : {0, 1}) {
        GraphModel source(GraphDirection::Directed);
        if (count) source.addVertex("A", "solo", 17);
        GraphModel target;
        target.addVertex("previo");
        const auto archive = files.file("limites.graph");
        check(GraphPersistence::save(source, archive) && GraphPersistence::load(target, archive) &&
              graphRecords(source) == graphRecords(target), "vacío y vértice aislado único");
    }
}

void astarLab() {
    const auto trace = script("3\n6\n5\n9\n0 4\n10\n1\n15\n2\nq\n", "astar", 92);
    check((contains(trace, "Expansión") && contains(trace, "Camino reconstruido")) || contains(trace, "Ruta:"),
          "reproducción y búsqueda del Studio");
    check(contains(trace, "traza parcial") && contains(trace, "Entradas físicas"), "límite y Heap visibles");
    const auto benchmark = script("18\n6 5 15 17 1 D 1\nq\n", "astar");
    check(contains(benchmark, "Referencia: sin ruta") && contains(benchmark, "[PASS] Comparación"), "benchmark desconectado");
    const auto connected = script("18\n10 10 20 17 1 C 1\nq\n", "astar");
    check(contains(connected, "Coste de referencia 18") && contains(connected, "Traza µs") &&
          contains(connected, "[PASS] Comparación"), "benchmark conectado y coste de instrumentación");
    const auto edited = script("4\nr\n7\n2\nA E 1\nr\n4\nq\n", "graph");
    check(contains(edited, "Captura anterior"), "edición conserva una traza anterior");
    SessionFiles files;
    const auto path = files.file("ruta con espacios.graph");
    GraphModel source(GraphDirection::Directed);
    source.addVertex("inicio"); source.addVertex("meta"); source.addEdge("inicio", "meta", 0);
    check(bool(GraphPersistence::save(source, path)), "fixture GRAPH para A*");
    const auto loaded = script("14\n" + path.string() + "\n9\ninicio meta\n6\nq\n", "astar");
    check(contains(loaded, "coste 0") && contains(loaded, "Ruta:"), "búsqueda sobre archivo recuperado");
}

void scenarios() {
    const auto bplus = preview(0), graph = preview(2), rtree = preview(3);
    check(!bplus.diagram.empty() && bplus.metrics[0][1] == "6", "árbol B+ real");
    check(!graph.diagram.empty() && graph.metrics[0][1] == "6" && graph.metrics[1][1] == "5", "grafo de escena existente");
    check(rtree.matches == std::pair<Size, Size>{3, 4} && rtree.metrics[0][1] == "2", "división y consulta R-Tree");
}
}

TX main() {
    navigation();
    composition();
    scenarios();
    persistence();
    bplusPersistence();
    concurrencyAndDocs();
    graphLab();
    astarLab();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
