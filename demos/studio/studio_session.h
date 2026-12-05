#ifndef AEDAV_STUDIO_SESSION_H
#define AEDAV_STUDIO_SESSION_H

#include "../../types.h"
#include <array>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace aedav::studio {

enum class Status { Info, Warning, Pass, Fail, Skip, Pending, Running };
enum class Action {
    Structure, BPlusPersistence, BPlusConcurrency, Documentation,
    Read, Write, Validate, Recover, Choose, RoundTrip, Inspect, Reset, VerifyAll,
    BPlusGeneric, BPlusSpecialized, NextStep, BPlusErrors, GraphPersistence, GraphConcurrency, AStar,
    GraphLayout, GraphEdit, GraphFixture, GraphVertex, GraphNextPage, GraphAddVertex, GraphRemoveVertex,
    GraphAddEdge, GraphRemoveEdge, GraphPersistErrors,
    AStarCurrent, AStarFixture, AStarGrid, AStarLoad, AStarEndpoints, AStarHeuristic, AStarLimit,
    AStarFirst, AStarPrevious, AStarNext, AStarPreviousExpansion, AStarNextExpansion, AStarLast,
    AStarPlay, AStarSpeed, AStarSpeedUp, AStarSpeedDown, AStarPNG, AStarBenchmark,
    RTreeCapacity, RTreeFixture, RTreeLayout, RTreeInspect, RTreeDecision, RTreeLimit, RTreePNG,
    Insert, Split, Query, VTK, ConfigureWorkers, RunWorkers, Benchmark, ReviewWorkers, ResetWorkers, Topic, LeaveSection
};

struct Operation {
    std::string_view title;
    Action action;
    bool pending{};
};

struct Workspace {
    std::string_view id, title;
    std::span<const Operation> operations;
};

inline constexpr Operation BPlusOperations[]{
    {"Estructura", Action::Structure}, {"Persistencia", Action::BPlusPersistence},
    {"Concurrencia", Action::BPlusConcurrency}, {"Documentación", Action::Documentation},
    {"Usar FilePersistence", Action::BPlusGeneric}, {"Usar BPLUS", Action::BPlusSpecialized},
    {"Siguiente paso", Action::NextStep}, {"Archivos inválidos", Action::BPlusErrors},
    {"Reiniciar", Action::Reset}
};
inline constexpr Operation ConcurrencyOperations[]{
    {"Configurar carga", Action::ConfigureWorkers}, {"Ejecutar escenario", Action::RunWorkers},
    {"Benchmark", Action::Benchmark}, {"Validar último árbol", Action::ReviewWorkers},
    {"Reiniciar", Action::ResetWorkers}, {"Volver a B+", Action::LeaveSection}
};
inline constexpr Operation DocumentationOperations[]{
    {"Arquitectura", Action::Topic}, {"Inserción", Action::Topic}, {"Eliminación", Action::Topic},
    {"Búsqueda e iteradores", Action::Topic}, {"Persistencia", Action::Topic}, {"Concurrencia", Action::Topic},
    {"Invariantes", Action::Topic}, {"Complejidades", Action::Topic}, {"API y pruebas", Action::Topic},
    {"Volver a B+", Action::LeaveSection}
};

inline constexpr Operation ContainerOperations[]{
    {"Contenido", Action::Structure}, {"Lectura de archivos", Action::Read},
    {"Escritura de archivos", Action::Write}, {"Validación de datos", Action::Validate},
    {"Recuperación ante errores", Action::Recover}, {"Seleccionar contenedor", Action::Choose},
    {"Guardar y recuperar", Action::RoundTrip}, {"Inspeccionar archivo", Action::Inspect},
    {"Reiniciar", Action::Reset}, {"Verificar todos", Action::VerifyAll}
};
inline constexpr Operation GraphOperations[]{
    {"Estructura", Action::Structure}, {"Persistencia", Action::GraphPersistence},
    {"Concurrencia", Action::GraphConcurrency}, {"Búsqueda A*", Action::AStar},
    {"Visualización VTK", Action::VTK}, {"Cambiar vista", Action::GraphLayout},
    {"Editar grafo", Action::GraphEdit}, {"Elegir escenario", Action::GraphFixture},
    {"Inspector de vértice", Action::GraphVertex}, {"Página de vértices", Action::GraphNextPage},
    {"Validación", Action::Validate}
};
inline constexpr Operation GraphEditOperations[]{
    {"Agregar vértice", Action::GraphAddVertex}, {"Agregar arista", Action::GraphAddEdge},
    {"Eliminar vértice", Action::GraphRemoveVertex}, {"Eliminar arista", Action::GraphRemoveEdge},
    {"Inspector de vértice", Action::GraphVertex}, {"Validar", Action::Validate}, {"Volver", Action::LeaveSection}
};
inline constexpr Operation GraphFileOperations[]{
    {"Guardar", Action::Write}, {"Cargar", Action::Read}, {"Inspeccionar", Action::Inspect},
    {"Guardar y recuperar", Action::RoundTrip}, {"Archivos inválidos", Action::GraphPersistErrors},
    {"Volver", Action::LeaveSection}
};
inline constexpr Operation AStarOperations[]{
    {"Siguiente evento", Action::AStarNext}, {"Evento anterior", Action::AStarPrevious},
    {"Siguiente expansión", Action::AStarNextExpansion}, {"Expansión anterior", Action::AStarPreviousExpansion},
    {"Primer evento", Action::AStarFirst}, {"Último evento", Action::AStarLast}, {"Reproducir o pausar", Action::AStarPlay},
    {"Intervalo", Action::AStarSpeed}, {"Extremos", Action::AStarEndpoints}, {"Heurística", Action::AStarHeuristic},
    {"Capturar grafo actual", Action::AStarCurrent}, {"Escenarios", Action::AStarFixture},
    {"Configurar cuadrícula", Action::AStarGrid}, {"Cargar GRAPH", Action::AStarLoad}, {"Límite de traza", Action::AStarLimit},
    {"Visor VTK", Action::VTK}, {"Exportar captura", Action::AStarPNG}, {"Benchmark", Action::AStarBenchmark},
    {"Volver", Action::LeaveSection}
};
inline constexpr Operation RTreeOperations[]{
    {"Árbol actual", Action::Structure}, {"Insertar rectángulo", Action::Insert}, {"Siguiente división", Action::Split},
    {"Consultar región", Action::Query}, {"Visualización VTK", Action::VTK},
    {"Capacidad", Action::RTreeCapacity}, {"Escenarios", Action::RTreeFixture}, {"Cambiar vista", Action::RTreeLayout},
    {"Inspector de página", Action::RTreeInspect}, {"Siguiente evento", Action::AStarNext},
    {"Evento anterior", Action::AStarPrevious}, {"Siguiente decisión", Action::RTreeDecision},
    {"Primer evento", Action::AStarFirst}, {"Último evento", Action::AStarLast},
    {"Reproducir o pausar", Action::AStarPlay}, {"Intervalo", Action::AStarSpeed},
    {"Límite de eventos", Action::RTreeLimit}, {"Exportar PNG", Action::RTreePNG},
    {"Benchmark espacial", Action::Benchmark}
};

inline constexpr std::array Workspaces{
    Workspace{"bplus", "B+ Tree", BPlusOperations}, Workspace{"containers", "Containers", ContainerOperations},
    Workspace{"graph", "Graph", GraphOperations}, Workspace{"rtree", "R-Tree", RTreeOperations}
};

#ifdef AEDAV_WITH_VTK
inline constexpr bool WithVTK = true;
#else
inline constexpr bool WithVTK = false;
#endif

struct Message {
    Status status;
    std::string text;
};

struct Session {
    std::optional<Index> workspace;
    Index moduleCursor{}, operation{}, page{};
    std::deque<Message> log;
    std::span<const Operation> subsection;

    std::span<const Operation> operations() const {
        if (!subsection.empty()) return subsection;
        return workspace ? Workspaces[*workspace].operations : std::span<const Operation>{};
    }

    void select(Index index) {
        workspace = moduleCursor = index;
        operation = page = 0;
        subsection = {};
        log.clear();
    }

    void record(Status status, std::string text) {
        constexpr Size limit = 9;
        if (log.size() == limit) log.pop_front();
        log.push_back({status, std::move(text)});
        page = 0;
    }
};

}

#endif
