#include "../demos/studio/studio_bplus_concurrency.h"
#include "../demos/studio/studio_persistence.h"
#include <array>
#include <iostream>
#include <latch>

namespace {
using namespace aedav::studio;
Size checks{}, failures{};

void check(bool ok, std::string_view name) {
    ++checks;
    if (!ok) {
        ++failures;
        std::cerr << "FALLO: " << name << '\n';
    }
}

void scenarios() {
    SessionFiles files;
    const auto directory = files.file("marker").parent_path();
    for (Size retry{}; retry < 2; ++retry) {
        for (const Size workers : {1, 2, 4, 8}) {
            for (const auto scenario : {Scenario::Disjoint, Scenario::Shared, Scenario::Readers,
                                       Scenario::Mixed, Scenario::Remove, Scenario::Persistence}) {
                const ConcurrentConfig config{scenario, workers, 64, 173 + retry, 57, 4, 1};
                Size initial{};
                const auto result = runConcurrent(config, directory, [&](const WorkReport& report, const ConcurrentTree&) {
                    if (report.attempted() == 0) ++initial;
                    return true;
                });
                const auto& work = result.work;
                check(result.passed(), scenarioName(scenario));
                check(initial == 1 && work.workers.size() == workers, "arranque coordinado");
                check(work.attempted() == 64 && work.completed() == 64, "trabajo completo");
                check(result.totalElapsed >= work.elapsed, "tiempo total incluye el trabajo cronometrado");
                Size accounted{};
                for (const auto category : {Outcome::Inserted, Outcome::Removed, Outcome::Queried,
                                           Outcome::Archived, Outcome::Rejected, Outcome::Error})
                    accounted += work.count(category);
                check(accounted == work.completed() && !work.count(Outcome::Error), "contadores coherentes");
                for (const auto& worker : work.workers)
                    check(worker.attempted == worker.plan.operations && worker.completed == worker.attempted,
                          "cuota real de cada trabajador");
                if (scenario == Scenario::Shared)
                    check(work.count(Outcome::Inserted) == 31 && work.count(Outcome::Rejected) == 33,
                          "ganadores y duplicados de la carga compartida");
                if (scenario == Scenario::Remove)
                    check(work.count(Outcome::Removed) == 32 && result.tree->size() == 32, "borrado e inserción equilibrados");
                if (scenario == Scenario::Readers)
                    check(work.count(Outcome::Queried) == 64, "copias válidas en lecturas");
                if (scenario == Scenario::Persistence)
                    check(result.archives == 72 && (workers != 1 || result.intermediateArchives > 0),
                          "ambos formatos sobre la misma captura y casos intermedios");
            }
        }
    }
}

void lifecycle() {
    const std::array plan{WorkPlan{10, "Prueba"}, WorkPlan{11, "Prueba"}};
    const std::array observedPlan{WorkPlan{2, "Prueba"}};
    std::latch releaseSecond(1);
    bool sawProgress{};
    const auto observed = runWorkers(observedPlan, [&](Index, Index item) {
        if (item == 1) releaseSecond.wait();
        return Outcome::Queried;
    }, [&](const WorkReport& report) {
        if (report.completed() == 1) {
            sawProgress = true;
            releaseSecond.count_down();
        }
        return true;
    });
    check(sawProgress && observed.completed() == 2, "observación determinista de progreso intermedio");
    const auto cancelled = runWorkers(plan, [](Index, Index) { return Outcome::Inserted; },
                                      [](const WorkReport&) { return false; });
    check(cancelled.cancelled && !cancelled.attempted(), "cancelación antes de liberar trabajadores");
    const auto exceptional = runWorkers(plan, [](Index, Index) -> Outcome { throw std::runtime_error("error de prueba"); });
    check(exceptional.cancelled && exceptional.completed() == exceptional.attempted() &&
          exceptional.count(Outcome::Error) >= 1, "excepción de trabajador contabilizada y sincronizada");
    bool rejected{};
    try {
        (void)runWorkers(plan, [](Index, Index) { return Outcome::Queried; },
                        [](const WorkReport&) -> bool { throw std::runtime_error("error de observación"); });
    } catch (const std::runtime_error&) { rejected = true; }
    check(rejected, "excepción del monitor libera trabajadores");
    check(!validConfig({Scenario::Disjoint, 3}) && !validConfig({Scenario::Persistence, 4, 1025}) &&
          !validConfig({Scenario::Readers, 4, 0}) && !validConfig({Scenario::Remove, 4, 10, 1, 50, 2}),
          "parámetros inválidos");
    const auto partial = runConcurrent({}, {}, [](const WorkReport&, const ConcurrentTree&) { return false; });
    check(partial.work.cancelled && !partial.passed() && partial.invariants, "cancelación del escenario no se aprueba");
}
}

TX main() {
    scenarios();
    lifecycle();
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
