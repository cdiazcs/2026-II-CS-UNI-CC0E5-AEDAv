#ifndef AEDAV_STUDIO_PERSISTENCE_H
#define AEDAV_STUDIO_PERSISTENCE_H

#include "studio_views.h"
#include "../../utilities/persistence/file_persistence.h"
#include <memory>
#include <sstream>

namespace aedav::studio {

namespace fs = std::filesystem;

class SessionFiles {
    fs::path directory;
public:
    SessionFiles() = default;
    SessionFiles(const SessionFiles&) = delete;
    ~SessionFiles();
    fs::path file(std::string_view name);
};

std::string statusText(PersistenceResult result);
std::string escapedBytes(std::string_view raw);
Lines inspectFile(const fs::path& path);
std::string fileFragment(const fs::path& path, Size limit);
void writeFixture(const fs::path& path, std::string_view data);

inline std::string serialized(const auto& value) {
    std::ostringstream stream;
    stream << value;
    if (!stream) throw std::ios_base::failure("No se pudo serializar el contenedor");
    return std::move(stream).str();
}

struct LoadCase {
    std::string_view name;
    std::optional<std::string> data;
    PersistenceStatus expected;
};

template <typename Snapshot, typename Load>
std::pair<bool, std::vector<Lines>> rejectedLoads(SessionFiles& files, const std::vector<LoadCase>& cases,
                                                  Snapshot snapshot, Load load) {
    const auto original = snapshot();
    std::vector<Lines> rows{{"Escenario", "Resultado", "Destino", "Estado"}};
    bool all = true;
    for (Index i{}; i < cases.size(); ++i) {
        const auto& test = cases[i];
        const auto path = files.file("invalid-" + std::to_string(i));
        if (test.data) writeFixture(path, *test.data);
        const auto result = load(path);
        const bool preserved = snapshot() == original;
        const bool ok = result.status == test.expected && preserved;
        rows.push_back({std::string(test.name), statusText(result), preserved ? "conservado" : "alterado",
                        ok ? "PASS" : "FAIL"});
        all &= ok;
    }
    return {all, std::move(rows)};
}

struct WorkspaceLab {
    virtual ~WorkspaceLab() = default;
    virtual Preview view() const = 0;
    virtual Message execute(Action action, std::string_view argument) = 0;
};

std::unique_ptr<WorkspaceLab> makeContainerLab(SessionFiles& files);
std::unique_ptr<WorkspaceLab> makeBPlusLab(SessionFiles& files);
Lines containerChoices();

}

#endif
