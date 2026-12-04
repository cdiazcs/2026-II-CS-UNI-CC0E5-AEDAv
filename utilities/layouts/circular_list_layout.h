/** @brief Layout elíptico CRTP para listas circulares (`CircularListLayout`) y roles `CircularListRole`. @file circular_list_layout.h @ingroup layouts */

#ifndef __LAYOUTS_CIRCULAR_LIST_LAYOUT_H__
#define __LAYOUTS_CIRCULAR_LIST_LAYOUT_H__

#include <vector>
#include <algorithm>
#include <type_traits>
#include "base_layout.h"
#include "../../geometry/fixed_trig.h"

/** @brief Roles semánticos para nodos de listas circulares (`Head`, `Tail`, `Node`). */
enum class CircularListRole { Head, Tail, Node };

/** @brief Dispone los nodos de una lista circular formando un contorno elíptico cerrado. @tparam Formatter Functor de formateo de nodos. */
template <typename Formatter = DefaultNodeFormatter>
class CircularListLayout : public BaseLayout<CircularListLayout<Formatter>, Formatter> {
    friend class BaseLayout<CircularListLayout<Formatter>, Formatter>;
    TX m_span_x = 2; // Espaciado horizontal
    TX m_span_y = 2; // Desnivel vertical
public:
    using Role = CircularListRole;
    using Base = BaseLayout<CircularListLayout<Formatter>, Formatter>;

    explicit CircularListLayout(bool is_directed = false, TX span_x = 2, TX span_y = 2)
        : Base(is_directed), m_span_x(span_x), m_span_y(span_y) {}
    explicit CircularListLayout(Formatter f, bool is_directed = false, TX span_x = 2, TX span_y = 2)
        : Base(std::move(f), is_directed), m_span_x(span_x), m_span_y(span_y) {}

protected:
    /** @brief Implementación de la Etapa 1: extrae los nodos y aristas circulares sin formatear aún las etiquetas. */
    template <typename Container>
    auto extract_topology_impl(const Container& container) const;

    /** @brief Implementación de la Etapa 3: calcula las coordenadas 2D de la elipse usando las etiquetas ya formateadas. */
    template <typename Draft>
    void compute_coordinates_impl(Draft& draft) const;

    static constexpr TXX Scale = fixed_trig::Scale; // Escala de punto fijo para seno y coseno.

    /** @brief Seno de pi*p/q (|p| <= q) escalado por Scale, aproximación de Bhaskara I (error < 0.2%). */
    static TXX scaled_sin(TXX p, TXX q) { return fixed_trig::sine(p, q); }
};

// ============================================================================
// Implementación fuera de clase: CircularListLayout
// ============================================================================

template <typename Formatter>
template <typename Container>
auto CircularListLayout<Formatter>::extract_topology_impl(const Container& container) const {
    using NodePtr = const std::decay_t<decltype(*container.begin())>*;
    using NodeT = DraftNode<NodePtr, CircularListRole>;
    using Draft = LayoutDraft<NodeT>;

    Draft draft;
    Size total = 0;
    if constexpr (requires { container.size(); }) {
        total = container.size();
    }

    TX idx = 0;
    for (const auto& item : container) {
        CircularListRole role = (idx == 0) ? CircularListRole::Head
                              : ((total > 0 && as<Size>(idx) == total - 1) ? CircularListRole::Tail : CircularListRole::Node);
        NodeT entry;
        entry.id = idx++;
        entry.payload = &item;
        entry.role = role;
        draft.nodes.push_back(std::move(entry));
    }

    Size N = draft.nodes.size();
    if (N >= 2) {
        for (Size i = 0; i < N; ++i) {
            draft.edges.push_back(VisualEdge{as<TX>(i), as<TX>((i + 1) % N)});
        }
    }
    return draft;
}

// Elipse en enteros: seno de Bhaskara y redondeo entero; puede mover un nodo 1 celda frente a la versión double.
template <typename Formatter>
template <typename Draft>
void CircularListLayout<Formatter>::compute_coordinates_impl(Draft& draft) const {
    auto& nodes = draft.nodes;
    TXX N = as<TXX>(nodes.size());
    if (N <= 1) return;

    if (N == 2) {
        nodes[0].x = 0;
        nodes[0].y = 0;
        nodes[1].x = as<TX>(visible_length(nodes[0].label)) + 3;
        nodes[1].y = 0;
        return;
    }

    TX max_label_len = 1;
    for (const auto& n : nodes) {
        max_label_len = std::max(max_label_len, as<TX>(visible_length(n.label)));
    }

    TXX sin_step = std::max<TXX>(scaled_sin(2, N), Scale / 20);
    TXX min_step_x = max_label_len + 2;
    TXX Rx = std::max<TXX>(N * 8 / 10, (min_step_x * Scale + sin_step - 1) / sin_step);
    TXX Ry = std::max<TXX>(N * 35 / 100, 2);

    TXX K = N / 2;
    for (TXX k = 0; k <= K; ++k) {
        TXX offset_x = (Rx * scaled_sin(2 * k, N) + Scale / 2) / Scale;
        TXX pos_y = (Ry * (Scale - scaled_sin(N - 4 * k, 2 * N)) + Scale / 2) / Scale;

        nodes[k].x = as<TX>(Rx + offset_x);
        nodes[k].y = as<TX>(pos_y);

        if (k > 0 && k < N - k) {
            Index left_idx = as<Index>(N - k);
            nodes[left_idx].x = as<TX>(Rx - offset_x);
            nodes[left_idx].y = as<TX>(pos_y);
        }
    }
}

// Deduction guides para CircularListLayout
template <typename F>
requires (!std::is_integral_v<std::decay_t<F>> && !std::is_same_v<std::decay_t<F>, bool>)
CircularListLayout(F) -> CircularListLayout<std::decay_t<F>>;

template <typename F>
requires (!std::is_integral_v<std::decay_t<F>> && !std::is_same_v<std::decay_t<F>, bool>)
CircularListLayout(F, bool, TX, TX) -> CircularListLayout<std::decay_t<F>>;

#endif // __LAYOUTS_CIRCULAR_LIST_LAYOUT_H__
