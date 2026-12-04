/** @brief Definición del nodo base genérico `GeneralNode` para los contenedores. @file general_node.h @ingroup core */

#ifndef __GENERAL_NODE_H__
#define __GENERAL_NODE_H__
#include <iomanip>
#include <iostream>
#include <locale>
#include <string>
#include <type_traits>
#include <utility>
#include "../../types.h" // Ref

namespace container_stream_detail {

inline bool expect(std::istream& is, std::istream::char_type expected) {
    std::istream::char_type actual;
    if (!(is >> actual)) return false;
    if (actual == expected) return true;
    is.setstate(std::ios::failbit);
    return false;
}

// El formato anterior solo permite recuperar sin ambigüedad un token simple.
inline std::istream& read_string(std::istream& is, std::string& value) {
    using CharTraits = std::istream::traits_type;
    is >> std::ws;
    if (is.peek() == '"') return is >> std::quoted(value);

    const auto& ctype = std::use_facet<std::ctype<Char>>(is.getloc());
    for (auto next = is.peek(); next != CharTraits::eof(); next = is.peek()) {
        const auto ch = CharTraits::to_char_type(next);
        if (ctype.is(std::ctype_base::space, ch) ||
            ch == ',' || ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '"') break;
        is.get();
        value.push_back(ch);
    }
    if (value.empty()) is.setstate(std::ios::failbit);
    return is;
}

} // namespace container_stream_detail

/** @brief Nodo base que encapsula un valor de tipo `T` y una referencia entera `Ref`. @tparam T Tipo del dato almacenado en el nodo. @struct GeneralNode */
template <typename T>
struct GeneralNode{
protected:
    T   m_value;    /**< Valor almacenado en el nodo. */
    Ref m_ref;      /**< Referencia o identificador asociado al valor. */

public:
    using value_type = T;

    /** @brief Constructor por defecto (requerido por `resize()`). */
    GeneralNode() = default;

    /** @brief Construye un nodo a partir de un valor y su referencia. @param value Valor a almacenar. @param ref Identificador o referencia asociada. */
    GeneralNode(const T& value, Ref ref) : m_value(value), m_ref(ref) {}

    /** @brief Retorna una copia del valor almacenado. */
    T    getValue() const { return m_value; }
    /** @brief Retorna la referencia asociada al nodo. */
    Ref  getRef()   const { return m_ref;   }
    /** @brief Retorna una referencia mutable al valor almacenado. */
    T&   value()          { return m_value; }
    /** @brief Retorna una referencia mutable a `m_ref`. */
    Ref& ref()            { return m_ref;   }

    /** @brief Acceso de solo lectura al valor sin materializar una copia. */
    const T& value() const { return m_value; }

    using Delim = std::istream::char_type;

    /** @brief Serializa el nodo con formato `(valor,ref)` en un flujo de salida. */
    friend std::ostream &operator <<(std::ostream &os, const GeneralNode<T> &node) {
        os << '(';
        if constexpr (std::is_same_v<T, std::string>) os << std::quoted(node.m_value);
        else os << node.getValue();
        return os << ',' << node.getRef() << ')';
    }

    /** @brief Deserializa un nodo con formato `(valor,ref)` desde un flujo de entrada. */
    friend std::istream &operator >>(std::istream &is, GeneralNode<T> &node) {
        using container_stream_detail::expect;
        if (!expect(is, '(')) return is;

        T value = [&] {
            if constexpr (std::is_default_constructible_v<T>) return T{};
            else return T(node.m_value);
        }();
        Ref ref{};
        if constexpr (std::is_same_v<T, std::string>) container_stream_detail::read_string(is, value);
        else is >> value;

        if (is && expect(is, ',') && (is >> ref) && expect(is, ')')) {
            if constexpr (std::is_copy_assignable_v<T>) node.m_value = value;
            else node.m_value = std::move(value);
            node.m_ref = ref;
        }
        return is;
    }
};

#endif // __GENERAL_NODE_H__
