/** @brief Política de división cuadrática (Guttman) con áreas enteras. @file rtree_split.h @ingroup rtree */

#ifndef AEDAV_RTREE_SPLIT_H
#define AEDAV_RTREE_SPLIT_H

#include "rtree_trace.h"
#include <cstdlib>
#include <limits>
#include <tuple>

namespace spatial {

/** @brief Grupo asignado a cada entrada durante la división. */
enum class SplitGroup { Pending, Left, Right };

/** @brief Asignación de grupos y MBR resultantes de una división. */
template <typename Box>
struct SplitPlan {
    BaseVector<VectorAscTraits<SplitGroup>> groups;
    Box left{};
    Box right{};
};

/** @brief División cuadrática. Decide grupos sin transferir la propiedad de entradas. */
struct QuadraticSplitPolicy {
    template <typename Boxes>
    static auto split(const Boxes& boxes, Size minimum) {
        return split(boxes, minimum, nullptr);
    }

    template <typename Boxes, typename Emit>
    static auto split(const Boxes& boxes, Size minimum, Emit emit) {
        using Box = typename Boxes::value_type;
        const auto trace = [&](RTreeEvent<Box> event) {
            if constexpr (!std::same_as<Emit, std::nullptr_t>) emit(event);
        };
        const Size count = boxes.size();
        if (minimum == 0 || minimum > count / 2)
            throw std::invalid_argument("Ocupación incompatible con Quadratic Split");

        SplitPlan<Box> result;
        result.groups.reserve(count);
        for (Index i{}; i < count; ++i) result.groups.push_back(SplitGroup::Pending);

        Index first{}, second{1};
        Area waste = -std::numeric_limits<Area>::max();
        for (Index i{}; i < count; ++i) {
            for (Index j = i + 1; j < count; ++j) {
                const auto& a = boxes[i].value();
                const auto& b = boxes[j].value();
                const auto united = a.unite(b);
                const auto candidate = united.area() - a.area() - b.area();
                if constexpr (!std::same_as<Emit, std::nullptr_t>)
                    trace({.step = RTreeStep::SeedPair, .other = i, .entry = j, .first = a,
                           .second = b, .box = united, .left = a.area(), .right = b.area(),
                           .score = candidate, .selected = candidate > waste});
                if (candidate > waste) {
                    waste = candidate;
                    first = i;
                    second = j;
                }
            }
        }

        result.left = boxes[first].value();
        result.right = boxes[second].value();
        result.groups[first].value() = SplitGroup::Left;
        result.groups[second].value() = SplitGroup::Right;
        if constexpr (!std::same_as<Emit, std::nullptr_t>)
            trace({.step = RTreeStep::Seeds, .other = first, .entry = second, .first = result.left,
               .second = result.right, .score = waste, .count = 1, .countB = 1});
        Size leftCount{1}, rightCount{1}, remaining = count - 2;
        const auto assign = [&](Index i, bool left, RTreeReason reason) {
            auto& bounds = left ? result.left : result.right;
            bounds = bounds.unite(boxes[i].value());
            result.groups[i].value() = left ? SplitGroup::Left : SplitGroup::Right;
            ++(left ? leftCount : rightCount);
            --remaining;
            if constexpr (!std::same_as<Emit, std::nullptr_t>)
                trace({.step = RTreeStep::Assign, .entry = i, .first = result.left, .second = result.right,
                   .box = boxes[i].value(), .count = leftCount, .countB = rightCount, .selected = left,
                   .reason = reason});
        };

        while (remaining != 0) {
            if (leftCount + remaining == minimum || rightCount + remaining == minimum) {
                const bool forceLeft = leftCount + remaining == minimum;
                if constexpr (!std::same_as<Emit, std::nullptr_t>)
                    trace({.step = RTreeStep::Minimum, .first = result.left, .second = result.right,
                       .score = as<Area>(remaining), .count = leftCount, .countB = rightCount, .selected = forceLeft});
                for (Index i{}; i < count; ++i)
                    if (result.groups[i].value() == SplitGroup::Pending) assign(i, forceLeft, RTreeReason::Minimum);
                break;
            }

            Index next{};
            Area difference{-1};
            Area leftGrowth{}, rightGrowth{};
            for (Index i{}; i < count; ++i) {
                if (result.groups[i].value() != SplitGroup::Pending) continue;
                const auto left = result.left.enlargement(boxes[i].value());
                const auto right = result.right.enlargement(boxes[i].value());
                const auto gap = std::abs(left - right);
                if constexpr (!std::same_as<Emit, std::nullptr_t>)
                    trace({.step = RTreeStep::Evaluate, .entry = i, .first = result.left, .second = result.right,
                       .box = boxes[i].value(), .left = left, .right = right, .score = gap,
                       .count = leftCount, .countB = rightCount, .selected = gap > difference});
                if (gap > difference) {
                    difference = gap;
                    next = i;
                    leftGrowth = left;
                    rightGrowth = right;
                }
            }
            const auto leftKey = std::tuple{leftGrowth, result.left.area(), leftCount};
            const auto rightKey = std::tuple{rightGrowth, result.right.area(), rightCount};
            RTreeReason reason{};
            if constexpr (!std::same_as<Emit, std::nullptr_t>) {
                if (leftGrowth != rightGrowth) reason = RTreeReason::Growth;
                else if (result.left.area() != result.right.area()) reason = RTreeReason::Area;
                else if (leftCount != rightCount) reason = RTreeReason::Occupancy;
            }
            assign(next, leftKey <= rightKey, reason);
        }
        return result;
    }
};

}

#endif
