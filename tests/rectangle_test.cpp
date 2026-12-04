#include "../geometry/rectangle.h"
#include "../types.h"
#include <iostream>
#include <limits>

TX main() {
    using spatial::Rectangle;
    Size checks{}, failures{};
    const auto check = [&](bool pass, const Char* message) {
        ++checks;
        if (!pass) { ++failures; std::cerr << "FALLO: " << message << '\n'; }
    };
    const Rectangle<TX> a{-8, -3, 2, 5}, inside{-7, -2, 1, 4}, tangent{2, 5, 3, 9},
        far{4, 6, 6, 9}, point{-8, -3, -8, -3}, inverted{3, 0, 2, 1};
    check(a.isValid() && a.area() == 80, "área y coordenadas negativas");
    check(a.contains(inside) && !inside.contains(a), "contención");
    check(a.intersects(tangent) && tangent.intersects(a), "tangencia inclusiva");
    check(!a.intersects(far), "regiones separadas");
    check(point.isValid() && point.area() == 0 && a.contains(point), "objeto puntual");
    check(a.unite(far) == Rectangle<TX>{-8, -3, 6, 9}, "unión");
    check(a.enlargement(far) == 88 && a.enlargement(inside) == 0, "ampliación");
    check(!inverted.isValid(), "límites invertidos");
    bool rejected{};
    try { (void) inverted.area(); } catch (const std::invalid_argument&) { rejected = true; }
    check(rejected, "geometría inválida no produce área");
    using Box = Rectangle<TX>;
    const auto limit = Box::coordinateLimit();
    const Box spanning{-limit, 0, limit, 3};
    check(spanning.isValid() && spanning.area() == TXX{2} * limit * 3 &&
          spanning.area() > std::numeric_limits<TX>::max(), "diferencia integral promovida antes de multiplicar");
    const Box lowest{std::numeric_limits<TX>::lowest(), 0, 0, 1}, highest{0, 0, 1, std::numeric_limits<TX>::max()};
    check(!lowest.isValid() && !highest.isValid(), "extremos del tipo fuera del dominio seguro");
    check(!Box{0, 0, limit * 2, 1}.isValid(), "valor finito fuera de dominio seguro");
    const Box biggest{-limit, -limit, limit, limit};
    check(biggest.isValid() && biggest.area() == TXX{2} * limit * TXX{2} * limit && biggest.area() > 0,
          "área exacta en frontera del dominio");
    std::cout << "Verificaciones: " << checks << ", fallas: " << failures << '\n';
    return failures ? 1 : 0;
}
