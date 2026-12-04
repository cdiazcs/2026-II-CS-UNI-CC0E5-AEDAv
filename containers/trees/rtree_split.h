/** @brief Política de división cuadrática (Guttman) con áreas enteras. @file rtree_split.h @ingroup rtree */

#ifndef AEDAV_RTREE_SPLIT_H
#define AEDAV_RTREE_SPLIT_H

#include "../../geometry/rectangle.h"
#include "../vector.h"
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
        using Box = typename Boxes::value_type;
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
                const auto candidate = a.unite(b).area() - a.area() - b.area();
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
        Size leftCount{1}, rightCount{1}, remaining = count - 2;
        const auto assign = [&](Index i, bool left) {
            auto& bounds = left ? result.left : result.right;
            bounds = bounds.unite(boxes[i].value());
            result.groups[i].value() = left ? SplitGroup::Left : SplitGroup::Right;
            ++(left ? leftCount : rightCount);
            --remaining;
        };

        while (remaining != 0) {
            if (leftCount + remaining == minimum || rightCount + remaining == minimum) {
                const bool forceLeft = leftCount + remaining == minimum;
                for (Index i{}; i < count; ++i)
                    if (result.groups[i].value() == SplitGroup::Pending) assign(i, forceLeft);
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
                if (gap > difference) {
                    difference = gap;
                    next = i;
                    leftGrowth = left;
                    rightGrowth = right;
                }
            }
            assign(next, std::tuple{leftGrowth, result.left.area(), leftCount} <=
                         std::tuple{rightGrowth, result.right.area(), rightCount});
        }
        return result;
    }
};

}

#endif
