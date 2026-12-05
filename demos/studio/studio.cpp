#include "studio.h"
#include "studio_ui.h"
#include "studio_persistence.h"
#include "studio_bplus_panels.h"
#include "studio_graph_concurrency.h"
#include "studio_astar.h"
#include "studio_rtree.h"
#include "../../visualization/vtk_scene.h"
#include <atomic>
#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <iostream>
#include <limits>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/select.h>
#include <signal.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace aedav::studio {
namespace {

enum class Key { Idle, Invalid, Quit, Back, Reset, Select, Module, Number, Up, Down, Previous, Next, VTK, Refresh,
                 Forward, Rewind, First, Last, Play, Faster, Slower, Screenshot, InsertSpatial, LayoutSpatial };

struct Input {
    Key key;
    Index number{};
};

Input command(std::string_view text) {
    const auto start = text.find_first_not_of(" \t\r");
    if (start == text.npos) return {Key::Select};
    text = text.substr(start, text.find_last_not_of(" \t\r") - start + 1);
    if (text == "q" || text == "Q") return {Key::Quit};
    if (text == "r" || text == "R" || text == "\033") return {Key::Back};
    if (text == "v" || text == "V") return {Key::VTK};
    if (text == "i" || text == "I") return {Key::InsertSpatial};
    if (text == "l" || text == "L") return {Key::LayoutSpatial};
    Key key = Key::Number;
    if (text.size() > 2 && text[1] == ' ') {
        if (text[0] != 'm' && text[0] != 'M') return {Key::Invalid};
        key = Key::Module;
        text.remove_prefix(2);
        text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
    }
    Index number{};
    const auto [last, error] = std::from_chars(text.data(), text.data() + text.size(), number);
    if (error != std::errc{} || last != text.data() + text.size() || number == 0) return {Key::Invalid};
    return {key, number - 1};
}

#if defined(__unix__) || defined(__APPLE__)
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> signalReceived{}, resized{};

void terminalSignal(TX signal) {
    if (signal == SIGWINCH) resized.store(true, std::memory_order_relaxed);
    else signalReceived.store(true, std::memory_order_relaxed);
}
#endif

class Terminal {
#if defined(__unix__) || defined(__APPLE__)
    termios saved{};
    static constexpr TX signals[]{SIGWINCH, SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGTSTP};
    std::array<struct sigaction, std::size(signals)> previous{};
    Size handlers{};
#endif

public:
    bool active{}, colors{};

    Terminal() {
#if defined(__unix__) || defined(__APPLE__)
        struct sigaction handler{};
        handler.sa_handler = terminalSignal;
        sigemptyset(&handler.sa_mask);
        signalReceived = 0;
        resized = 0;
        for (TX signal : signals) {
            if (sigaction(signal, &handler, &previous[handlers]) != 0) return;
            ++handlers;
        }

        const auto* term = std::getenv("TERM");
        if (!term || std::string_view(term) == "dumb" || !isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) return;
        if (tcgetattr(STDIN_FILENO, &saved) != 0) return;

        auto settings = saved;
        settings.c_lflag &= ~(ICANON | ECHO);
        settings.c_cc[VMIN] = 1;
        settings.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &settings) != 0) return;
        active = true;
        colors = !std::getenv("NO_COLOR");
        std::cout << "\033[?1049h\033[?25l" << std::flush;
#endif
    }

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    ~Terminal() {
#if defined(__unix__) || defined(__APPLE__)
        if (active) {
            while (tcsetattr(STDIN_FILENO, TCSANOW, &saved) != 0 && errno == EINTR) {}
            std::cout << "\033[0m\033[?25h\033[?1049l" << std::flush;
        }
        for (Index i{}; i < handlers; ++i) sigaction(signals[i], &previous[i], nullptr);
#endif
    }

    bool readLine(std::istream& input, std::string& line) const {
#if defined(__unix__) || defined(__APPLE__)
        termios settings{};
        if (tcgetattr(STDIN_FILENO, &settings) || tcsetattr(STDIN_FILENO, TCSANOW, &saved)) return false;
        // Restaura la navegación por teclas después de editar una ruta.
        struct RestoreInput {
            const termios& settings;
            ~RestoreInput() {
                while (tcsetattr(STDIN_FILENO, TCSANOW, &settings) != 0 && errno == EINTR) {}
                std::cout << "\033[?25l" << std::flush;
            }
        } restore{settings};
        std::cout << "\033[?25h" << std::flush;
        return bool(std::getline(input, line));
#else
        return bool(std::getline(input, line));
#endif
    }

    std::pair<Size, Size> dimensions() const {
#if defined(__unix__) || defined(__APPLE__)
        winsize size{};
        if (active && ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col && size.ws_row)
            return {size.ws_col, size.ws_row};
#endif
        return {100, 30};
    }

    Input read(bool poll = false, Size wait = 0) const {
#if defined(__unix__) || defined(__APPLE__)
        // Espera entrada o señales sin dejar una ventana entre la comprobación y la espera.
        sigset_t watched, oldMask;
        sigemptyset(&watched);
        for (TX signal : signals) sigaddset(&watched, signal);
        if (pthread_sigmask(SIG_BLOCK, &watched, &oldMask) != 0) return {Key::Quit};
        struct RestoreMask {
            const sigset_t& oldMask;
            ~RestoreMask() { pthread_sigmask(SIG_SETMASK, &oldMask, nullptr); }
        } restore{oldMask};

        const auto next = [&](const timespec* wait, Char& byte) {
            return readByte(wait, byte, oldMask);
        };
        if (signalReceived) return {Key::Quit};
        if (resized.exchange(false)) return {Key::Refresh};
        Char byte{};
        const timespec timeout{as<TXX>(wait / 1000), as<TXX>(wait % 1000) * 1'000'000};
        bool timedOut{};
        if (!readByte(poll || wait ? &timeout : nullptr, byte, oldMask, &timedOut)) {
            if (signalReceived) return {Key::Quit};
            if (resized) return {Key::Refresh};
            return {timedOut ? Key::Idle : Key::Quit};
        }
        if (byte == '\r' || byte == '\n') return {Key::Select};
        if (byte == 'q' || byte == 'Q' || byte == '\004') return {Key::Quit};
        if (byte == 'v' || byte == 'V') return {Key::VTK};
        if (byte == 'i' || byte == 'I') return {Key::InsertSpatial};
        if (byte == 'l' || byte == 'L') return {Key::LayoutSpatial};
        if (byte == 'r' || byte == 'R') return {Key::Reset};
        if (byte == ' ') return {Key::Forward};
        if (byte == 'p' || byte == 'P') return {Key::Play};
        if (byte == '+' || byte == '=') return {Key::Faster};
        if (byte == '-') return {Key::Slower};
        if (byte == 's' || byte == 'S') return {Key::Screenshot};
        if (byte >= '1' && byte <= '4') return {Key::Module, as<Index>(byte - '1')};
        if (byte != '\033') return {Key::Invalid};

        const timespec escapeDelay{0, 35'000'000};
        if (!next(&escapeDelay, byte)) return {Key::Back};
        if (byte != '[' && byte != 'O') return {Key::Invalid};
        std::string sequence;
        while (sequence.size() < 12 && next(&escapeDelay, byte)) {
            sequence += byte;
            if (byte >= '@' && byte <= '~') break;
        }
        if (sequence.ends_with('A')) return {Key::Up};
        if (sequence.ends_with('B')) return {Key::Down};
        if (sequence.ends_with('C')) return {Key::Forward};
        if (sequence.ends_with('D')) return {Key::Rewind};
        if (sequence.ends_with('H') || sequence == "1~" || sequence == "7~") return {Key::First};
        if (sequence.ends_with('F') || sequence == "4~" || sequence == "8~") return {Key::Last};
        if (sequence == "5~") return {Key::Previous};
        if (sequence == "6~") return {Key::Next};
        return {Key::Invalid};
#else
        return {Key::Quit};
#endif
    }

private:
#if defined(__unix__) || defined(__APPLE__)
    bool readByte(const timespec* wait, Char& byte, const sigset_t& oldMask, bool* timedOut = nullptr) const {
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(STDIN_FILENO, &ready);
        const auto status = pselect(STDIN_FILENO + 1, &ready, nullptr, nullptr, wait, &oldMask);
        if (timedOut) *timedOut = status == 0;
        return status > 0 && ::read(STDIN_FILENO, &byte, 1) == 1;
    }
#endif
};

auto findModule(std::string_view module) {
    const auto wanted = module == "astar" ? "graph" : module;
    return std::ranges::find(Workspaces, wanted, &Workspace::id);
}

TX runLoop(std::istream& input, std::ostream& output, std::string_view module, Size columns, const Terminal* terminal) {
    Session session;
    std::optional<Preview> view;
    SessionFiles files;
    std::unique_ptr<WorkspaceLab> containers, bplus;
    std::unique_ptr<GraphWorkspace> graph;
    std::unique_ptr<AStarLab> astar;
    std::unique_ptr<RTreeLab> rtree;
    const auto inSpatial = [&] { return session.workspace && Workspaces[*session.workspace].id == "rtree"; };
    const auto spatialView = [&] {
        return rtree->view(terminal ? terminal->dimensions().first : columns, terminal && terminal->colors);
    };
    GraphWorkConfig graphConfig;
    std::optional<GraphWorkResult> graphResult;
    bool inputClosed{};
    ConcurrentConfig concurrentConfig;
    std::optional<ConcurrentResult> concurrentResult;
    Index sectionOrigin{};
    const auto open = [&](Index index) {
        if (astar) astar->pause();
        if (rtree) rtree->pause();
        session.select(index);
        try {
            if (Workspaces[index].id == "containers") {
                if (!containers) containers = makeContainerLab(files);
                view = containers->view();
            } else if (Workspaces[index].id == "graph") {
                if (!graph) graph = makeGraphLab(files);
                view = graph->view();
            } else if (inSpatial()) {
                if (!rtree) rtree = std::make_unique<RTreeLab>(files);
                view = spatialView();
            } else view = preview(index);
            session.record(Status::Info, "Escenario de ejemplo cargado.");
        } catch (const std::exception& error) {
            view = Preview{};
            session.record(Status::Fail, error.what());
        }
    };

    if (!module.empty()) {
        const auto found = findModule(module);
        if (found == Workspaces.end()) {
            const StudioUI ui(columns, false);
            for (const auto& line : ui.wrap("Módulo desconocido: " + std::string(module) +
                                            "\nMódulos: bplus, containers, graph, astar, rtree", columns))
                output << line << '\n';
            return 2;
        }
        open(as<Index>(found - Workspaces.begin()));
        if (module == "astar") {
            const auto operation = std::ranges::find(found->operations, Action::AStar, &Operation::action);
            session.operation = as<Index>(operation - found->operations.begin());
        }
    }

    Size lastPage{};
    const auto render = [&] {
        const auto [width, height] = terminal ? terminal->dimensions() : std::pair{columns, Size{}};
        const StudioUI ui(width, terminal && terminal->colors);
        const auto body = ui.frame(session, view ? &*view : nullptr);
        auto footer = ui.footer(terminal, session.workspace.has_value());
        if (terminal && inSpatial())
            footer = ui.wrap("←/→ y Espacio: paso · P: reproducción · I: insertar · L: vista · V: VTK · S: PNG · R: inicio · Q: salir", width);
        if (terminal) {
            if (!session.log.empty() && session.log.back().status != Status::Info)
                footer.insert(footer.begin(), ui.wrap(ui.status(session.log.back().status), width).front());
            output << "\033[H\033[J";
            const Size rows = height > footer.size() + 2 ? height - footer.size() - 2 : 1;
            lastPage = body.empty() ? 0 : (body.size() - 1) / rows;
            session.page = std::min(session.page, lastPage);
            const Size begin = session.page * rows;
            const Size end = std::min(begin + rows, body.size());
            for (Index i = begin; i < end; ++i) output << body[i] << '\n';
            if (lastPage && height > 2)
                output << ui.wrap("Página " + std::to_string(session.page + 1) + "/" + std::to_string(lastPage) +
                                  " · PgUp/PgDn", width).front() << '\n';
            const Size visibleFooter = height > 2 ? height - 2 : 0;
            for (Index i{}; i < std::min(visibleFooter, footer.size()); ++i)
                output << footer[i] << (i + 1 < std::min(visibleFooter, footer.size()) ? "\n" : "");
        } else {
            for (const auto& line : body) output << line << '\n';
            for (const auto& line : footer) output << line << '\n';
            output << (width > 1 ? "> " : ">");
        }
        output << std::flush;
    };

    const auto readArgument = [&](const Lines& prompts, std::string& argument) {
        const Size width = terminal ? terminal->dimensions().first : columns;
        const StudioUI ui(width, false);
        for (const auto& prompt : prompts)
            for (const auto& line : ui.wrap(prompt, width)) output << line << '\n';
        output << std::flush;
        inputClosed = !(terminal ? terminal->readLine(input, argument) : bool(std::getline(input, argument)));
        if (!terminal) output << '\n';
        return !inputClosed && argument != ":cancelar";
    };

    const auto leaveSection = [&] {
        if (astar) astar->pause();
        session.subsection = {};
        session.operation = sectionOrigin;
        view = Workspaces[*session.workspace].id == "graph" ? graph->view() : preview(*session.workspace);
        session.log.clear();
        session.page = 0;
    };

    const auto cancelWork = [&] {
#if defined(__unix__) || defined(__APPLE__)
        if (signalReceived) {
            inputClosed = true;
            return true;
        }
#endif
        if (!terminal) return false;
        const auto key = terminal->read(true).key;
        if (key == Key::Quit) inputClosed = true;
        return inputClosed || key == Key::Back || key == Key::Reset;
    };

    const auto drawProgress = [&](std::string_view title, const WorkReport& work, const Preview& summary) {
        const auto [width, height] = terminal->dimensions();
        const StudioUI ui(width, terminal->colors);
        const bool framed = width >= 12;
        Lines body{ui.status(Status::Running) + " · " + std::to_string(work.completed()) + " completadas",
                   "Esc/R: cancelar · Q: cancelar y salir"};
        for (const auto& bar : summary.progress)
            body.push_back(bar.title + " " + ui.progress(bar.completed, bar.total, std::min<Size>(14, width / 4)));
        for (const auto& text : summary.detail) body.push_back(text);
        if (width >= 5 && block_width(summary.diagram) <= width - (framed ? 4 : 0))
            body.insert(body.end(), summary.diagram.begin(), summary.diagram.end());
        const auto panel = ui.panel(title, body, width);
        output << "\033[H\033[J";
        for (Index i{}; i < std::min(height > 1 ? height - 1 : Size{1}, panel.size()); ++i)
            output << panel[i] << '\n';
        output << std::flush;
    };

    const auto live = [&](const WorkReport& work, const ConcurrentTree& tree) {
        if (cancelWork()) return false;
        if (terminal) drawProgress("B+ · Concurrencia", work, concurrencyPanel(concurrentConfig, &work, &tree));
        return true;
    };
    const auto graphLive = [&](const WorkReport& work, const ConcurrentGraph& active) {
        if (cancelWork()) return false;
        if (terminal) drawProgress("Graph · Concurrencia", work, graphWorkPanel(graphConfig, &work, &active));
        return true;
    };

    const auto inTrace = [&] { return session.subsection.data() == AStarOperations; };

    const auto traceAction = [&](Action action, std::string_view value = {}) {
        try {
            auto result = astar->execute(action, value);
            if (!terminal && action == Action::AStarPlay && astar->isPlaying()) {
                (void)astar->execute(Action::AStarLast, {});
                result = {Status::Info, "Reproducción redirigida: se muestra el último evento."};
            }
            view = astar->view();
            session.record(result.status, std::move(result.text));
        } catch (const std::exception& error) {
            session.record(Status::Fail, error.what());
        }
    };

    const auto spatialAction = [&](Action action, std::string_view argument = {}, bool tick = false) {
        try {
            auto result = rtree->execute(action, argument);
            if (!terminal && action == Action::AStarPlay && rtree->isPlaying())
                (void)rtree->execute(Action::AStarLast, {});
            view = spatialView();
            if (!tick) session.record(result.status, std::move(result.text));
#ifdef AEDAV_WITH_VTK
        } catch (const visual::VTKInteractiveUnavailable& error) {
            session.record(Status::Skip, error.what());
#endif
        } catch (const std::exception& error) {
            view = spatialView();
            session.record(Status::Fail, error.what());
        }
    };

    const auto launch = [&](const Operation& operation) {
        if (operation.pending || ((operation.action == Action::VTK || operation.action == Action::AStarPNG || operation.action == Action::RTreePNG) && !WithVTK)) {
            session.record(operation.pending ? Status::Pending : Status::Skip,
                           operation.pending ? std::string(operation.title) + ": integración pendiente."
                                             : "VTK no disponible. Compile con make vtk.");
            session.page = std::numeric_limits<Size>::max();
            return;
        }
        session.record(Status::Running, std::string(operation.title));
        if (terminal) {
            const auto [width, height] = terminal->dimensions();
            const StudioUI ui(width, terminal->colors);
            output << "\033[H\033[J";
            const auto lines = ui.wrap(ui.status(Status::Running) + " " + std::string(operation.title), width);
            for (Index i{}; i < std::min(height, lines.size()); ++i) output << lines[i] << '\n';
            output << std::flush;
        } else {
            const StudioUI ui(columns, false);
            for (const auto& line : ui.wrap("[RUNNING] " + std::string(operation.title), columns))
                output << line << '\n';
            output << std::flush;
        }
        session.log.pop_back();
        try {
            const auto action = operation.action;
            const auto id = Workspaces[*session.workspace].id;
            const bool graphMode = id == "graph";
            if (inSpatial()) {
                const auto prompts = rtree->prompts(action);
                std::string argument;
                if (!prompts.empty() && !readArgument(prompts, argument)) return;
                spatialAction(action, argument);
                return;
            }
            if (action == Action::AStar) {
                sectionOrigin = session.operation;
                session.subsection = AStarOperations;
                session.operation = 0;
                if (!astar) astar = std::make_unique<AStarLab>(files, *graph, module == "astar");
                view = astar->view();
                const auto& result = astar->searchStatus();
                session.record(result.status, result.text);
                return;
            }
            if (inTrace() && action != Action::LeaveSection) {
                Lines prompts;
                switch (action) {
                    case Action::AStarEndpoints: prompts = {"Origen y destino (comillas si incluyen espacios):"}; break;
                    case Action::AStarHeuristic:
                        prompts = {"1 Zero · 2 Euclidiana · 3 Manhattan",
                            "Una h admisible no supera el coste restante; una h consistente cumple h(u) ≤ peso + h(v).",
                            "A* reabre si mejora g. Euclidiana y Manhattan requieren una cuadrícula compatible."};
                        break;
                    case Action::AStarFixture: prompts = {"1 Dirigido · 2 No dirigido · 3 Cuadrícula libre · 4 Muro clásico",
                        "5 Inaccesible · 6 Peso cero · 7 Igual coste"}; break;
                    case Action::AStarGrid: prompts = {"Columnas filas %obstáculos semilla peso C (corredor) o D (desconectada)"}; break;
                    case Action::AStarBenchmark: prompts = {"Columnas filas %obstáculos semilla peso C/D repeticiones"}; break;
                    case Action::AStarLoad: prompts = {"Ruta del archivo GRAPH:"}; break;
                    case Action::AStarLimit: prompts = {"Máximo de eventos almacenados (0–30000):"}; break;
                    case Action::AStarSpeed: prompts = {"Milisegundos por evento (40–3000):"}; break;
                    default: break;
                }
                std::string value;
                if (!prompts.empty() && !readArgument(prompts, value)) return;
                traceAction(action, value);
                return;
            }

            if (action == Action::GraphEdit || action == Action::GraphPersistence || action == Action::GraphConcurrency) {
                sectionOrigin = session.operation;
                session.operation = 0;
                session.log.clear();
                if (action == Action::GraphEdit) session.subsection = GraphEditOperations;
                else if (action == Action::GraphPersistence) session.subsection = GraphFileOperations;
                else session.subsection = ConcurrencyOperations;
                view = action != Action::GraphConcurrency ? graph->view() : graphWorkPanel(graphConfig,
                    graphResult ? &graphResult->work : nullptr, graphResult ? graphResult->graph.get() : nullptr,
                    graphResult ? &*graphResult : nullptr);
                session.page = 0;
                return;
            }
            if (action == Action::BPlusConcurrency || action == Action::Documentation) {
                sectionOrigin = session.operation;
                session.operation = 0;
                session.log.clear();
                session.subsection = action == Action::BPlusConcurrency ?
                    std::span<const Operation>(ConcurrencyOperations) : std::span<const Operation>(DocumentationOperations);
                view = action == Action::BPlusConcurrency
                    ? concurrencyPanel(concurrentConfig, concurrentResult ? &concurrentResult->work : nullptr,
                                       concurrentResult ? concurrentResult->tree.get() : nullptr,
                                       concurrentResult ? &*concurrentResult : nullptr)
                    : bplusDocumentation(0);
                session.page = 0;
                return;
            }
            if (action == Action::LeaveSection) { leaveSection(); return; }
            if (action == Action::Topic) {
                view = bplusDocumentation(session.operation);
                session.page = 0;
                return;
            }
            if (action == Action::ConfigureWorkers) {
                std::string inputLine;
                if (graphMode) {
                    if (!readArgument({"A vértices · B aristas · C lecturas · D mixto · E eliminación · F archivos · G A*",
                            "Escenario hilos operaciones semilla %lectores repeticiones dirección (D/U)",
                            "Ejemplo: G 4 256 17 50 3 D"}, inputLine)) return;
                    if (!inputLine.empty() && !parseGraphWork(inputLine, graphConfig)) {
                        session.record(Status::Fail, "Configuración de grafo inválida.");
                        return;
                    }
                    graphResult.reset();
                    view = graphWorkPanel(graphConfig);
                    session.record(Status::Info, "Configuración de carga actualizada.");
                    session.operation = 1;
                    return;
                }
                if (!readArgument({"A disjuntas, B compartidas, C lecturas, D mixto, E borrados, F persistencia.",
                                   "Escenario hilos operaciones semilla %lectores orden repeticiones",
                                   "Ejemplo: D 4 256 17 50 4 3 · Enter conserva la configuración"}, inputLine))
                    return;
                if (!inputLine.empty() && !readConfig(inputLine, concurrentConfig)) {
                    session.record(Status::Fail, "Configuración inválida. Use 1, 2, 4 u 8 hilos.");
                    return;
                }
                concurrentResult.reset();
                view = concurrencyPanel(concurrentConfig);
                session.record(Status::Info, "Configuración de carga actualizada.");
                session.operation = 1;
                return;
            }
            if (action == Action::RunWorkers || action == Action::ReviewWorkers || action == Action::ResetWorkers) {
                if (graphMode) {
                    if (action == Action::ResetWorkers) { graphConfig = {}; graphResult.reset(); }
                    else if (action == Action::RunWorkers) {
                        const auto directory = graphConfig.scenario == 'F'
                            ? files.file("graph-worker-marker").parent_path() : fs::path{};
                        graphResult.emplace(runGraphWork(graphConfig, directory, graphLive));
                    }
                    const auto* result = graphResult ? &*graphResult : nullptr;
                    view = graphWorkPanel(graphConfig, result ? &result->work : nullptr,
                                          result ? result->graph.get() : nullptr, result);
                    if (!result) session.record(Status::Info, "Configuración sin ejecución.");
                    else if (result->work.count(Outcome::Error)) session.record(Status::Fail, "Errores durante la ejecución.");
                    else if (result->work.cancelled) session.record(Status::Skip, "Ejecución cancelada; resultados parciales.");
                    else session.record(result->passed() ? Status::Pass : Status::Fail, "Comprobación del grafo y la carga final.");
                    session.page = action == Action::RunWorkers ? std::numeric_limits<Size>::max() : 0;
                    return;
                }
                if (action == Action::ResetWorkers) {
                    concurrentConfig = {};
                    concurrentResult.reset();
                } else if (action == Action::RunWorkers) {
                    const auto directory = concurrentConfig.scenario == Scenario::Persistence
                        ? files.file("concurrent-marker").parent_path() : std::filesystem::path{};
                    concurrentResult.emplace(runConcurrent(concurrentConfig, directory, live));
                }
                const auto* result = concurrentResult ? &*concurrentResult : nullptr;
                view = concurrencyPanel(concurrentConfig, result ? &result->work : nullptr,
                                        result ? result->tree.get() : nullptr, result);
                if (!result) session.record(Status::Info, "Configuración sin ejecución.");
                else if (result->work.count(Outcome::Error)) session.record(Status::Fail, "Errores durante la ejecución.");
                else if (result->work.cancelled) session.record(Status::Skip, "Ejecución cancelada; resultados parciales.");
                else session.record(result->passed() ? Status::Pass : Status::Fail, "Comprobación del árbol y la carga final.");
                session.page = action == Action::RunWorkers ? std::numeric_limits<Size>::max() : 0;
                return;
            }
            if (action == Action::Benchmark) {
                Preview benchmark;
                auto result = graphMode ? graphBenchmark(graphConfig, benchmark, [&](const WorkReport&, const ConcurrentGraph&) {
                    return !cancelWork();
                }) : concurrencyBenchmark(concurrentConfig, benchmark, [&](const WorkReport&, const ConcurrentTree&) {
                    return !cancelWork();
                });
                if (!benchmark.detail.empty()) view = std::move(benchmark);
                session.record(result.status, std::move(result.text));
                return;
            }
            if (graphMode && action != Action::AStar) {
                if (action == Action::Structure) {
                    view = graph->view();
                    session.record(Status::Info, "Vista del grafo actual.");
                    return;
                }
                Lines prompts;
                switch (action) {
                    case Action::GraphLayout: prompts = {"1 Circular · 2 Cuadrícula · 3 Matriz · 4 Lista"}; break;
                    case Action::GraphFixture: prompts = {"1 Dirigido · 2 No dirigido · 3 Aislados · 4 Disperso",
                        "5 Denso · 6 Espacial · 7 Vacío · 8 Un vértice"}; break;
                    case Action::GraphAddVertex: prompts = {"Identificador \"valor\" referencia"}; break;
                    case Action::GraphAddEdge: prompts = {"Origen destino peso"}; break;
                    case Action::GraphRemoveEdge: prompts = {"Origen destino"}; break;
                    case Action::GraphRemoveVertex:
                    case Action::GraphVertex: prompts = {"Identificador"}; break;
                    case Action::Read:
                    case Action::Write:
                    case Action::Inspect: prompts = {"Ruta GRAPH (Enter usa el archivo de sesión):"}; break;
                    default: break;
                }
                std::string argument;
                if (!prompts.empty() && !readArgument(prompts, argument)) return;
                const auto result = graph->execute(action, argument);
                view = graph->view();
                session.record(result.status, result.text);
                session.page = 0;
                return;
            }
            const bool bplusAction = action == Action::BPlusPersistence || action == Action::BPlusGeneric ||
                action == Action::BPlusSpecialized || action == Action::NextStep || action == Action::BPlusErrors ||
                (action == Action::Reset && id == "bplus");
            if (id == "containers" || bplusAction) {
                if (bplusAction && !bplus) bplus = makeBPlusLab(files);
                auto& lab = id == "containers" ? *containers : *bplus;
                std::string argument;
                if (action == Action::Choose || action == Action::Read || action == Action::Write || action == Action::Inspect) {
                    Lines prompts = action == Action::Choose ? containerChoices() : Lines{};
                    prompts.push_back(action == Action::Choose ? "Número de contenedor (Enter cancela):"
                        : action == Action::Write ? "Ruta nueva (Enter usa un temporal): "
                        : "Ruta (Enter usa el archivo de sesión): ");
                    if (!readArgument(prompts, argument) || (argument.empty() && action == Action::Choose)) {
                        session.record(Status::Info, "Operación cancelada.");
                        return;
                    }
                }
                auto result = lab.execute(action, argument);
                view = lab.view();
                session.record(result.status, std::move(result.text));
                if (bplusAction && action != Action::NextStep && action != Action::BPlusErrors)
                    session.operation = as<Index>(std::ranges::find(BPlusOperations, Action::NextStep, &Operation::action) - BPlusOperations);
            } else if (action == Action::Structure) {
                view = preview(*session.workspace);
                session.record(Status::Pass, "Vista construida con los datos del contenedor de ejemplo.");
            } else {
                auto result = execute(*session.workspace, operation);
                session.record(result.status, std::move(result.text));
            }
        } catch (const std::exception& error) {
            session.record(Status::Fail, error.what());
        }
        session.page = std::numeric_limits<Size>::max();
    };

    if (module == "astar") launch(Workspaces[*session.workspace].operations[session.operation]);
    while (!inputClosed) {
        render();
        Input event{Key::Quit};
        if (terminal) event = terminal->read(false, inTrace() && astar->isPlaying() ? astar->interval() :
                                             inSpatial() && rtree->isPlaying() ? rtree->interval() : 0);
        else {
            std::string line;
            if (std::getline(input, line)) event = command(line);
            output << '\n';
        }

        const auto operations = session.operations();
        const auto warn = [&] { session.record(Status::Warning, "Selección inválida."); };
        switch (event.key) {
            case Key::Quit: return 0;
            case Key::Reset:
                if (inTrace()) { traceAction(Action::AStarFirst); break; }
                if (inSpatial()) { spatialAction(Action::AStarFirst); break; }
                [[fallthrough]];
            case Key::Back:
                if (inSpatial()) rtree->pause();
                if (!session.subsection.empty()) leaveSection();
                else { session.workspace.reset(); view.reset(); session.log.clear(); session.page = 0; }
                break;
            case Key::Module:
                if (event.number < Workspaces.size()) open(event.number);
                else warn();
                break;
            case Key::Number:
                if (!session.workspace && event.number < Workspaces.size()) open(event.number);
                else if (event.number < operations.size()) {
                    session.operation = event.number;
                    launch(operations[session.operation]);
                } else warn();
                break;
            case Key::Select:
                if (session.workspace) launch(operations[session.operation]);
                else open(session.moduleCursor);
                break;
            case Key::Up:
            case Key::Down: {
                auto& cursor = session.workspace ? session.operation : session.moduleCursor;
                const Size count = session.workspace ? operations.size() : Workspaces.size();
                cursor = (cursor + (event.key == Key::Up ? count - 1 : 1)) % count;
                session.page = 0;
                break;
            }
            case Key::VTK: {
                const auto found = std::ranges::find(operations, Action::VTK, &Operation::action);
                if (found == operations.end() && session.workspace && Workspaces[*session.workspace].id == "graph")
                    launch(GraphOperations[4]);
                else if (found == operations.end()) warn();
                else {
                    session.operation = as<Index>(found - operations.begin());
                    launch(*found);
                }
                break;
            }
            case Key::Previous: if (session.page) --session.page; break;
            case Key::Next: if (session.page < lastPage) ++session.page; break;
            case Key::Invalid: warn(); break;
            case Key::Forward: if (inTrace()) traceAction(Action::AStarNext);
                else if (inSpatial()) spatialAction(Action::AStarNext);
                break;
            case Key::Rewind: if (inTrace()) traceAction(Action::AStarPrevious);
                else if (inSpatial()) spatialAction(Action::AStarPrevious);
                break;
            case Key::First: if (inTrace()) traceAction(Action::AStarFirst);
                else if (inSpatial()) spatialAction(Action::AStarFirst);
                break;
            case Key::Last: if (inTrace()) traceAction(Action::AStarLast);
                else if (inSpatial()) spatialAction(Action::AStarLast);
                break;
            case Key::Play: if (inTrace()) traceAction(Action::AStarPlay);
                else if (inSpatial()) spatialAction(Action::AStarPlay);
                break;
            case Key::Faster: if (inTrace()) traceAction(Action::AStarSpeedUp);
                else if (inSpatial()) spatialAction(Action::AStarSpeedUp);
                break;
            case Key::Slower: if (inTrace()) traceAction(Action::AStarSpeedDown);
                else if (inSpatial()) spatialAction(Action::AStarSpeedDown);
                break;
            case Key::Screenshot: if (inTrace()) traceAction(Action::AStarPNG);
                else if (inSpatial()) launch(RTreeOperations[17]);
                break;
            case Key::InsertSpatial: if (inSpatial()) launch(RTreeOperations[1]); break;
            case Key::LayoutSpatial: if (inSpatial()) launch(RTreeOperations[7]); break;
            case Key::Idle: if (inTrace() && astar->isPlaying()) {
                (void)astar->execute(Action::AStarNext, {});
                view = astar->view();
            } else if (inSpatial() && rtree->isPlaying()) spatialAction(Action::AStarNext, {}, true);
                break;
            case Key::Refresh: if (inSpatial()) view = spatialView(); break;
        }
    }
    return 0;
}

}

TX run(std::string_view module) {
    if (!module.empty() && findModule(module) == Workspaces.end())
        return run(std::cin, std::cout, module);
    Terminal terminal;
    return runLoop(std::cin, std::cout, module, 100, terminal.active ? &terminal : nullptr);
}

TX run(std::istream& input, std::ostream& output, std::string_view module, Size columns) {
    return runLoop(input, output, module, columns, nullptr);
}

}
