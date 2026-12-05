/** @brief Métricas de texto de terminal (ancho visual UTF-8 ignorando secuencias de escape ANSI). @file ansi_metrics.h @ingroup visualization */

#ifndef __ANSIMETRICS_H__
#define __ANSIMETRICS_H__

#include <string_view>
#include "../types.h"

namespace Ansi {

inline Size escape_end(std::string_view text, Size start) {
    Size next = start + 1;
    if (next < text.size() && text[next] == '[') {
        ++next;
        while (next < text.size() && (text[next] < '@' || text[next] > '~')) ++next;
        if (next < text.size()) ++next;
    }
    return next;
}

inline Size glyph_end(std::string_view text, Size start) {
    const Byte byte = as<Byte>(text[start]);
    Size length = 1;
    if ((byte & 0xE0) == 0xC0) length = 2;
    else if ((byte & 0xF0) == 0xE0) length = 3;
    else if ((byte & 0xF8) == 0xF0) length = 4;
    return length < text.size() - start ? start + length : text.size();
}

/** @brief Calcula el ancho visual en columnas de terminal ignorando secuencias ANSI y contando codepoints UTF-8. @param s Cadena de entrada que puede contener códigos de escape ANSI SGR y caracteres multibyte UTF-8. @return Cantidad de caracteres visibles en pantalla. */
inline Size visible_length(std::string_view s) {
    Size count = 0, i = 0;
    while (i < s.size()) {
        if (s[i] == '\033') {
            i = escape_end(s, i);
            continue;
        }
        i = glyph_end(s, i);
        count++;
    }
    return count;
}

} // namespace Ansi

using Ansi::visible_length;

#endif // __ANSIMETRICS_H__
