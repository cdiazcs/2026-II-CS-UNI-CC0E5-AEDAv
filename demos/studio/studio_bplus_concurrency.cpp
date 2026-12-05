#include "studio_bplus_concurrency.h"
#include "../../utilities/persistence/bplus_tree_persistence.h"
#include <atomic>
#include <numeric>
#include <random>

namespace aedav::studio {
namespace {

constexpr TX Stable = 32;

Ref reference(TX key) { return 113 - Ref{key} * 7; }

bool sameRecords(const auto& left, const auto& right) {
    if (left.size() != right.size()) return false;
    for (Index i{}; i < left.size(); ++i)
        if (left[i].value() != right[i].value() || left[i].getRef() != right[i].getRef()) return false;
    return true;
}

bool stableRange(const auto& records) {
    if (records.size() != as<Size>(Stable)) return false;
    for (Index i{}; i < records.size(); ++i) {
        const TX key = as<TX>(i) - Stable;
        if (records[i].value() != key || records[i].getRef() != reference(key)) return false;
    }
    return true;
}

bool appendSnapshot(const auto& records, Size inserts) {
    if (records.size() < as<Size>(Stable) || records.size() > inserts + as<Size>(Stable)) return false;
    TX previous = -Stable - 1;
    for (Index i{}; i < records.size(); ++i) {
        const auto& node = records[i];
        const TX key = node.value();
        if (key <= previous || key >= as<TX>(inserts) || node.getRef() != reference(key)) return false;
        if (i < as<Size>(Stable) && key != as<TX>(i) - Stable) return false;
        previous = key;
    }
    return true;
}

}

std::string_view scenarioName(Scenario scenario) {
    using enum Scenario;
    switch (scenario) {
        case Disjoint: return "A · Inserciones disjuntas";
        case Shared: return "B · Claves compartidas";
        case Readers: return "C · Lecturas";
        case Mixed: return "D · Lectores y escritores";
        case Remove: return "E · Inserción y eliminación";
        case Persistence: return "F · Persistencia concurrente";
    }
    return {};
}

bool validConfig(const ConcurrentConfig& c) {
    return !scenarioName(c.scenario).empty() && (c.workers == 1 || c.workers == 2 || c.workers == 4 || c.workers == 8)
        && c.operations >= std::max(c.workers, Size{2}) && c.operations <= 50000
        && (c.scenario != Scenario::Persistence || c.operations <= 1024)
        && c.readerPercent >= 1 && c.readerPercent <= 99
        && c.order >= ConcurrentTree::MinOrder && c.order <= 64 && c.repetitions >= 1 && c.repetitions <= 9;
}

ConcurrentResult runConcurrent(const ConcurrentConfig& c, const std::filesystem::path& directory,
                               const TreeObserver& observer) {
    using enum Scenario;
    if (!validConfig(c) || (c.scenario == Persistence && directory.empty()))
        throw std::invalid_argument("Configuración concurrente fuera de límites");
    const auto started = std::chrono::steady_clock::now();
    const auto total = [&] {
        return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - started);
    };
    ConcurrentResult result;
    result.tree = std::make_unique<ConcurrentTree>(c.order);
    auto& tree = *result.tree;
    const bool mixed = c.scenario == Mixed || c.scenario == Persistence;
    const Size reads = c.scenario == Readers ? c.operations : mixed ?
        std::clamp(c.operations * c.readerPercent / 100, Size{1}, c.operations - 1) : 0;
    const Size writes = c.operations - reads;
    const Size shared = std::min(Size{31}, c.operations / 2);
    auto winners = std::make_unique<std::atomic<Ref>[]>(shared);
    std::atomic<Size> archives{}, intermediate{};
    std::vector<TX> keys(writes);
    std::iota(keys.begin(), keys.end(), TX{});
    std::mt19937_64 random(c.seed);
    std::shuffle(keys.begin(), keys.end(), random);
    if (reads) for (TX key = -Stable; key < 0; ++key) tree.insert(key, reference(key));
    if (c.scenario == Remove)
        for (TX key{}; key < as<TX>(writes); key += 2) tree.insert(key, reference(key));

    std::vector<WorkPlan> plan;
    std::vector<Index> offsets;
    const auto add = [&](Size jobs, Size workers, Index first, std::string_view role) {
        for (Index i{}; i < workers; ++i) {
            const Size base = jobs / workers, extra = jobs % workers;
            offsets.push_back(first);
            plan.push_back({base + (i < extra), role});
            first += plan.back().operations;
        }
    };

    if (mixed && c.workers == 1) {
        add(c.operations, 1, 0, "Mixto");
        result.readers = result.writers = 1;
    } else {
        Size readers{};
        if (c.scenario == Readers) readers = c.workers;
        else if (mixed) readers = std::clamp(c.workers * c.readerPercent / 100,
            std::max(Size{1}, c.workers > writes ? c.workers - writes : 0),
            std::min(reads, c.workers - 1));
        result.readers = readers;
        result.writers = c.workers - readers;
        add(writes, result.writers, 0, "Escritor");
        add(reads, readers, writes, c.scenario == Persistence ? "Archivo" : "Lector");
    }

    std::vector<std::pair<TX, Ref>> expected;
    if (reads) for (TX key = -Stable; key < 0; ++key) expected.emplace_back(key, reference(key));
    const auto count = c.scenario == Shared ? shared : writes;
    for (Index i{}; i < count; ++i) {
        const auto key = as<TX>(i);
        if (c.scenario != Remove || key % 2 != 0)
            expected.emplace_back(key, c.scenario == Shared ? Ref{} : reference(key));
    }

    const auto job = [&](Index worker, Index local) -> Outcome {
        Index i = offsets[worker] + local;
        if (mixed && c.workers == 1) {
            // Intercala el trabajo de ambos roles si solo hay un trabajador.
            const auto prior = local * reads / c.operations;
            i = (local + 1) * reads / c.operations != prior ? writes + prior : local - prior;
        }
        if (i >= writes) {
            if (c.scenario == Persistence) {
                const ConcurrentTree copy(tree);
                const auto capture = copy.snapshot();
                if (!appendSnapshot(capture, writes) || !validateBPlusTree(copy).empty()) return Outcome::Error;
                const auto generic = directory / ("general-" + std::to_string(worker));
                const auto specialized = directory / ("bplus-" + std::to_string(worker));
                ConcurrentTree fromGeneric(c.order + 1), fromSpecial(c.order + 1);
                if (!FilePersistence::save(copy, generic) || !FilePersistence::load(fromGeneric, generic) ||
                    !BPlusTreePersistence::save(copy, specialized) || !BPlusTreePersistence::load(fromSpecial, specialized))
                    return Outcome::Error;
                if (!sameRecords(capture, fromGeneric.snapshot()) || !sameRecords(capture, fromSpecial.snapshot()) ||
                    fromGeneric.order() != c.order + 1 || fromSpecial.order() != c.order ||
                    !validateBPlusTree(fromGeneric).empty() || !validateBPlusTree(fromSpecial).empty()) return Outcome::Error;
                archives += 2;
                if (capture.size() > as<Size>(Stable) && capture.size() < writes + as<Size>(Stable)) ++intermediate;
                return Outcome::Archived;
            }
            const auto key = as<TX>(i % Stable) - Stable;
            const auto found = tree.find(key);
            if (!found || found->value() != key || found->getRef() != reference(key) ||
                !stableRange(tree.rangeSearch(-Stable, 0))) return Outcome::Error;
            if (i % 8 == 0 && !appendSnapshot(tree.snapshot(), writes)) return Outcome::Error;
            return Outcome::Queried;
        }

        if (c.scenario == Shared) {
            const Index key = i % shared;
            const Ref ref = as<Ref>(worker) + 1;
            if (!tree.insert(as<TX>(key), ref)) return Outcome::Rejected;
            winners[key].store(ref);
            return Outcome::Inserted;
        }
        const TX key = keys[i];
        if (c.scenario == Remove && key % 2 == 0)
            return tree.remove(key) ? Outcome::Removed : Outcome::Error;
        return tree.insert(key, reference(key)) ? Outcome::Inserted : Outcome::Error;
    };

    result.work = runWorkers(plan, job, observer ? WorkObserver{[&](const WorkReport& work) {
        return observer(work, tree);
    }} : WorkObserver{});
    result.archives = archives.load();
    result.intermediateArchives = intermediate.load();
    result.invariants = validateBPlusTree(tree).empty();
    if (result.work.cancelled || result.work.completed() != c.operations || !result.invariants) {
        result.totalElapsed = total();
        return result;
    }

    if (c.scenario == Shared)
        for (Index i{}; i < shared; ++i) expected[i].second = winners[i].load();

    const auto records = tree.snapshot();
    const auto range = tree.rangeSearch(-Stable, as<TX>(c.operations));
    result.equivalent = expected.size() == records.size() && sameRecords(records, range);
    for (Index i{}; result.equivalent && i < records.size(); ++i) {
        const auto [key, ref] = expected[i];
        const auto found = tree.find(key);
        result.equivalent = records[i].value() == key && records[i].getRef() == ref &&
            found && found->getRef() == ref && (c.scenario != Shared || ref != 0);
    }
    if (c.scenario == Remove)
        for (TX key{}; result.equivalent && key < as<TX>(writes); key += 2)
            result.equivalent = !tree.contains(key);
    result.totalElapsed = total();
    return result;
}

}
