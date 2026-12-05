#include "studio_concurrency.h"
#include <algorithm>
#include <condition_variable>
#include <latch>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

namespace aedav::studio {

Size WorkReport::attempted() const {
    Size total{};
    for (const auto& worker : workers) total += worker.attempted;
    return total;
}

Size WorkReport::completed() const {
    Size total{};
    for (const auto& worker : workers) total += worker.completed;
    return total;
}

Size WorkReport::count(Outcome outcome) const {
    Size total{};
    for (const auto& worker : workers) total += worker.count(outcome);
    return total;
}

WorkReport runWorkers(std::span<const WorkPlan> plan, const WorkItem& work, const WorkObserver& observer) {
    using Clock = std::chrono::steady_clock;
    if (plan.empty() || !work) throw std::invalid_argument("Carga de trabajo vacía");
    struct State {
        std::mutex mutex;
        WorkerReport report;
        Clock::time_point finished;
    };
    auto states = std::make_unique<State[]>(plan.size());
    for (Index i{}; i < plan.size(); ++i) states[i].report.plan = plan[i];

    std::latch start(1);
    std::stop_source stop;
    std::mutex completion;
    std::condition_variable changed;
    Size done{};
    Clock::time_point started;
    const auto collect = [&](Clock::time_point end) {
        WorkReport report;
        report.elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(end - started);
        report.cancelled = stop.stop_requested();
        for (Index i{}; i < plan.size(); ++i) {
            std::lock_guard lock(states[i].mutex);
            report.workers.push_back(states[i].report);
        }
        return report;
    };

    std::vector<std::jthread> threads;
    threads.reserve(plan.size());
    try {
        for (Index i{}; i < plan.size(); ++i) {
            threads.emplace_back([&, i] {
                auto& state = states[i];
                start.wait();
                for (Index item{}; item < plan[i].operations && !stop.stop_requested(); ++item) {
                    {
                        std::lock_guard lock(state.mutex);
                        ++state.report.attempted;
                    }
                    Outcome result;
                    try {
                        result = work(i, item);
                        if (result >= Outcome::Count) result = Outcome::Error;
                    } catch (...) {
                        result = Outcome::Error;
                        stop.request_stop();
                    }
                    std::lock_guard lock(state.mutex);
                    ++state.report.completed;
                    ++state.report.outcomes[result];
                }
                state.finished = Clock::now();
                {
                    std::lock_guard lock(completion);
                    ++done;
                }
                changed.notify_one();
            });
        }
        started = Clock::now();
        if (observer && !observer(collect(started))) stop.request_stop();
    } catch (...) {
        // Abre la salida de los hilos ya creados incluso si falla el lanzamiento.
        stop.request_stop();
        start.count_down();
        throw;
    }

    started = Clock::now();
    start.count_down();
    if (observer) {
        try {
            std::unique_lock lock(completion);
            while (done != plan.size() && !stop.stop_requested()) {
                if (changed.wait_for(lock, std::chrono::milliseconds(125), [&] { return done == plan.size(); })) break;
                lock.unlock();
                if (!observer(collect(Clock::now()))) stop.request_stop();
                lock.lock();
            }
        } catch (...) {
            stop.request_stop();
            throw;
        }
    }

    for (auto& thread : threads) thread.join();
    auto end = started;
    for (Index i{}; i < plan.size(); ++i) end = std::max(end, states[i].finished);
    return collect(end);
}

}
