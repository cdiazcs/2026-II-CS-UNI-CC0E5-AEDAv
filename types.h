/** @brief Alias de tipos base utilizados en todo el proyecto. @file types.h @ingroup core */

#ifndef __TYPES_H__
#define __TYPES_H__

#include <cstddef>
#include <cstdint>
#include <type_traits>

using TX = int;          /**< Tipo entero estándar para ejemplos y pruebas. */
using TXX = long long;   /**< Tipo entero extendido de 64 bits. */
using Ref = long long;   /**< Tipo utilizado para referencias o identificadores de nodo. */

/** @brief Tipo sin signo para cantidades (número de elementos, capacidades). @details Se deduce de `sizeof` para coincidir exactamente con el tipo que retornan los contenedores (`BaseVector::size()`, `std::vector::size()`), evitando conversiones entre tipos con y sin signo. */
using Size = decltype(sizeof(0));

/** @brief Tipo para posiciones dentro de un contenedor (índices base 0). @details Comparte representación con `Size` para que comparar una posición con una cantidad (`pos < v.size()`) no requiera conversiones. */
using Index = Size;

/** @brief Tipo de carácter ancho dependiente de la arquitectura. @details Se define como `wchar_t` en arquitecturas de 32/64 bits (x86/x64) para soportar caracteres Unicode, y como `char` en otras arquitecturas. @typedef CW */
#if defined(__x86_64__) || defined(__i386__) || defined(_M_X64) || defined(_M_IX86)
using CW = wchar_t;
#else
using  CW = char;
#endif

using Byte = std::uint8_t;     /**< Byte sin signo (componentes de color, bytes UTF-8). */
using Diff = std::ptrdiff_t;   /**< Diferencia con signo entre posiciones (iteradores). */
using Char = char;             /**< Carácter estrecho de flujos y cadenas `std::string`. */

/** @brief Convierte entre aritméticos solo por conversión implícita (reemplaza static_cast). */
template <typename To>
    requires std::is_arithmetic_v<To>
constexpr To as(auto v)
    requires std::is_arithmetic_v<decltype(v)>
{
    To result = v;
    return result;
}

#endif // __TYPES_H__