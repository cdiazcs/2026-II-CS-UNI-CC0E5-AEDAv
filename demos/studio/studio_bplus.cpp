#include "studio_persistence.h"
#include "../../utilities/persistence/bplus_tree_persistence.h"
#include "../../utilities/layouts/bplus_tree_layout.h"
#include "../../utilities/side_by_side.h"
#include <chrono>

namespace aedav::studio {
namespace {

using Tree = BPlusTree<BPlusAscTraits<TX>>;
using Clock = std::chrono::steady_clock;

bool sameRecords(const auto& first, const auto& second) {
    if (first.size() != second.size()) return false;
    for (Index i{}; i < first.size(); ++i)
        if (first[i].value() != second[i].value() || first[i].getRef() != second[i].getRef()) return false;
    return true;
}

bool sameQueries(const Tree& original, const Tree& restored) {
    for (const auto& record : original.snapshot()) {
        const auto match = restored.find(record.value());
        if (!match || match->getRef() != record.getRef()) return false;
    }
    return sameRecords(original.rangeSearch(-20, 35), restored.rangeSearch(-20, 35)) &&
           sameRecords(original.rangeSearch(35, 80), restored.rangeSearch(35, 80)) &&
           sameRecords(original.rangeSearch(80, 100), restored.rangeSearch(80, 100));
}

Lines treeMetrics(const Tree& tree) {
    BPlusTreeValidator validator(tree);
    const bool valid = validator.run();
    const auto& stats = validator.statistics();
    return {"Orden " + std::to_string(tree.order()) + " · registros " + std::to_string(tree.size()),
            "Altura " + std::to_string(tree.height()) + " · páginas " + std::to_string(stats.pages) +
            " · hojas " + std::to_string(stats.leaves),
            valid ? "Invariantes y enlaces de hojas: OK" : validator.error()};
}

class BPlusLab : public WorkspaceLab {
    SessionFiles& files;
    Tree original{4};
    std::optional<Tree> target;
    bool specialized{};
    Size step{}, initialOrder{};
    fs::path path;
    std::vector<Lines> results;
    bool inspected{};
    std::string saveTime, loadTime;

    std::string strategy() const { return specialized ? "BPlusTreePersistence" : "FilePersistence"; }

    PersistenceResult save(const Tree& tree, const fs::path& file) const {
        return specialized ? BPlusTreePersistence::save(tree, file) : FilePersistence::save(tree, file);
    }

    PersistenceResult load(Tree& tree, const fs::path& file) const {
        return specialized ? BPlusTreePersistence::load(tree, file) : FilePersistence::load(tree, file);
    }

    void reset() {
        original.clear();
        target.reset();
        path.clear();
        results.clear();
        inspected = false;
        step = initialOrder = 0;
        saveTime.clear();
        loadTime.clear();
    }

    Message advance() {
        switch (step) {
            case 0:
                for (TX key : {20, -8, 60, 10, 70, 35, 1, 65, 40, 80, 50, 25, 5})
                    original.insert(key, as<Ref>(key) * -7 + 3);
                if (original.insert(20, 999) || !validateBPlusTree(original).empty())
                    return {Status::Fail, "El original no cumple las invariantes o la política de duplicados."};
                ++step;
                return {Status::Pass, "Paso 1 · Original construido y validado."};
            case 1: {
                path = files.file(specialized ? "arbol.bplus" : "arbol.txt");
                const auto start = Clock::now();
                const auto saved = save(original, path);
                saveTime = std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
                if (!saved) return {Status::Fail, statusText(saved)};
                ++step;
                return {Status::Pass, "Paso 2 · Archivo guardado en " + saveTime + " µs."};
            }
            case 2:
                if (!fs::is_regular_file(path)) return {Status::Fail, "Archivo generado no disponible."};
                if (fileFragment(path, 1).empty()) return {Status::Fail, "Archivo generado vacío."};
                inspected = true;
                ++step;
                return {Status::Info, "Paso 3 · Contenido real disponible en el inspector."};
            case 3:
                target.emplace(7);
                target->insert(900, 99);
                initialOrder = target->order();
                ++step;
                return {Status::Info, "Paso 4 · Destino de orden 7 preparado con el registro (900,99)."};
            case 4: {
                const auto start = Clock::now();
                const auto loaded = load(*target, path);
                loadTime = std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
                if (!loaded) return {Status::Fail, statusText(loaded)};
                ++step;
                return {Status::Pass, "Paso 5 · Datos recuperados en " + loadTime + " µs."};
            }
            case 5: {
                const bool equivalent = sameRecords(original.snapshot(), target->snapshot());
                const bool queries = sameQueries(original, *target) && !target->contains(900);
                const bool valid = validateBPlusTree(original).empty() && validateBPlusTree(*target).empty();
                const bool order = target->order() == (specialized ? original.order() : initialOrder);
                const bool ok = equivalent && queries && valid && order;
                const auto verdict = [](bool value) { return value ? "OK" : "FAIL"; };
                results = {{"Propiedad", "Original", "Destino"},
                           {"Registros", std::to_string(original.size()), std::to_string(target->size())},
                           {"Orden", std::to_string(original.order()), std::to_string(initialOrder) + " → " + std::to_string(target->order())},
                           {"Altura", std::to_string(original.height()), std::to_string(target->height())},
                           {"Claves, referencias e iteración", verdict(equivalent)},
                           {"Búsquedas y rangos", verdict(queries)}, {"Invariantes y enlaces", verdict(valid)},
                           {"Contrato del orden", verdict(order)}, {"Resultado final", ok ? "PASS" : "FAIL"}};
                ++step;
                return {ok ? Status::Pass : Status::Fail, "Paso 6 · Comparación y validación final."};
            }
            default: return {Status::Info, "Secuencia terminada. Seleccione Reiniciar para repetirla."};
        }
    }

    Message errors() {
        Tree staged(7);
        staged.insert(90, -5);
        staged.insert(91, 7);
        Tree sample(4);
        sample.insert(-5, 17);
        sample.insert(3, -2);
        const auto validFile = files.file("bplus-fixture");
        const auto saved = save(sample, validFile);
        if (!saved) return {Status::Fail, statusText(saved)};
        const auto validData = fileFragment(validFile, 4096);
        const auto closing = validData.find_last_of(']');
        if (closing == std::string::npos) return {Status::Fail, "Archivo de prueba sin fin de registros."};
        auto [ok, rows] = rejectedLoads(files,
            {{"Inexistente", {}, PersistenceStatus::OpenError},
             {"Vacío", "", PersistenceStatus::FormatError},
             {"Corrupto", "BPLUS ???", PersistenceStatus::FormatError},
             {"Truncado", validData.substr(0, closing), PersistenceStatus::FormatError}},
            [&] { return std::to_string(staged.order()) + serialized(staged); },
            [&](const auto& file) { return load(staged, file); });
        results = std::move(rows);
        const auto duplicateFile = files.file("bplus-duplicados");
        const auto record = serialized(*sample.begin());
        const auto duplicate = "[" + record + "," + record + "]";
        const auto before = serialized(staged);
        writeFixture(duplicateFile, specialized ?
            "BPLUS 1\nORDER " + std::to_string(sample.order()) + "\nCOUNT 2\n" + duplicate : duplicate);
        const auto loaded = load(staged, duplicateFile);
        const auto found = staged.find((*sample.begin()).value());
        const bool expected = specialized ? loaded.status == PersistenceStatus::FormatError &&
            serialized(staged) == before && staged.order() == 7 :
            loaded && staged.size() == 1 && staged.order() == 7 &&
            found && found->getRef() == (*sample.begin()).getRef() &&
            validateBPlusTree(staged).empty();
        results.push_back({"Duplicados", statusText(loaded), specialized ? "rechaza" : "conserva el primero",
                           expected ? "PASS" : "FAIL"});
        ok &= expected;
        return {ok ? Status::Pass : Status::Fail, "Archivos inválidos probados sobre un destino poblado."};
    }

public:
    explicit BPlusLab(SessionFiles& files) : files(files) {}
    Preview view() const override {
        Preview result;
        result.compare = true;
        result.detail = {strategy(), "Etapa " + std::to_string(step) + " / 6"};
        const auto layout = BPlusTreeLayout{}(original);
        result.diagram = console_lines(layout);
        if (step) {
            result.metrics.push_back({"Original", "orden " + std::to_string(original.order())});
            for (const auto& metric : treeMetrics(original)) result.detail.push_back(metric);
            result.detail.push_back(serialized(original));
        }
        if (target) {
            result.comparison = console_lines(BPlusTreeLayout{}(*target));
            result.comparisonFallback = treeMetrics(*target);
            result.comparisonFallback.push_back(serialized(*target));
        }
        if (inspected) result.file = inspectFile(path);
        if (!saveTime.empty()) result.metrics.push_back({"Guardado", saveTime + " µs"});
        if (!loadTime.empty()) result.metrics.push_back({"Recuperación", loadTime + " µs"});
        result.results = results;
        return result;
    }

    Message execute(Action action, std::string_view) override {
        if (action == Action::BPlusErrors) return errors();
        if (action == Action::BPlusGeneric || action == Action::BPlusSpecialized || action == Action::Reset) {
            if (action != Action::Reset) specialized = action == Action::BPlusSpecialized;
            reset();
            return {Status::Info, strategy() + " · escenario preparado. Avance con Siguiente paso."};
        }
        return advance();
    }
};

}

std::unique_ptr<WorkspaceLab> makeBPlusLab(SessionFiles& files) {
    return std::make_unique<BPlusLab>(files);
}

}
