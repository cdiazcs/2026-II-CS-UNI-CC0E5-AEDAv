/** @brief Rectángulo 2D cerrado con coordenadas enteras y áreas en TXX. @file rectangle.h @ingroup rtree */

#ifndef AEDAV_RECTANGLE_H
#define AEDAV_RECTANGLE_H

#include "../types.h"
#include <algorithm>
#include <concepts>
#include <limits>
#include <ostream>
#include <stdexcept>

namespace spatial {

using Area = TXX; // Áreas, márgenes y crecimientos: el producto de dos lados TX cabe en TXX.

/** @brief Coordenada entera de hasta 31 bits, para que tres áreas sumadas no desborden Area. */
template <typename T>
concept Coordinate = std::integral<T> && !std::same_as<T, bool> &&
    std::numeric_limits<T>::digits <= std::numeric_limits<TX>::digits;

/** @brief Caja 2D cerrada. Admite líneas y puntos. */
template <Coordinate Coord>
struct Rectangle {
    Coord minX{}, minY{}, maxX{}, maxY{};

    /** @brief Límite |c| <= max/4: un lado mide a lo sumo max/2 y tres áreas suman menos que el máximo de Area. */
    static constexpr Coord coordinateLimit() noexcept { return std::numeric_limits<Coord>::max() / 4; }

    /** @brief Límites ordenados y dentro de [-coordinateLimit(), coordinateLimit()]. */
    bool isValid() const noexcept {
        const auto allowed = [](Coord x) { return x >= -coordinateLimit() && x <= coordinateLimit(); };
        return allowed(minX) && allowed(minY) && allowed(maxX) && allowed(maxY) &&
            minX <= maxX && minY <= maxY;
    }

    /** @brief Área con la resta y el producto ya promovidos a Area. */
    Area area() const {
        requireValid();
        const Area x = maxX, y = maxY;
        return (x - minX) * (y - minY);
    }

    bool contains(const Rectangle& other) const {
        requireValid();
        other.requireValid();
        return minX <= other.minX && minY <= other.minY &&
               maxX >= other.maxX && maxY >= other.maxY;
    }

    bool intersects(const Rectangle& other) const {
        requireValid();
        other.requireValid();
        return minX <= other.maxX && maxX >= other.minX &&
               minY <= other.maxY && maxY >= other.minY;
    }

    Rectangle unite(const Rectangle& other) const {
        requireValid();
        other.requireValid();
        return {std::min(minX, other.minX), std::min(minY, other.minY),
                std::max(maxX, other.maxX), std::max(maxY, other.maxY)};
    }

    Area enlargement(const Rectangle& other) const {
        return unite(other).area() - area();
    }

    bool operator==(const Rectangle&) const = default;

    friend std::ostream& operator<<(std::ostream& out, const Rectangle& rect) {
        return out << '[' << rect.minX << ',' << rect.minY << " → "
                   << rect.maxX << ',' << rect.maxY << ']';
    }

private:
    void requireValid() const {
        if (!isValid()) throw std::invalid_argument("Rectángulo espacial inválido o fuera de rango");
    }
};

}

#endif
