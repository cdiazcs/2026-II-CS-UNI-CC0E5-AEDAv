#ifndef AEDAV_STUDIO_UI_H
#define AEDAV_STUDIO_UI_H

#include "studio_views.h"
#include "../../utilities/ansi_style.h"
#include "../../utilities/side_by_side.h"
#include <numeric>

namespace aedav::studio {

class StudioUI {
    Size width;
    bool colors;

    static std::string repeat(std::string_view glyph, Size count) {
        std::string result;
        while (count--) result += glyph;
        return result;
    }

public:
    explicit StudioUI(Size columns, bool useColors) : width(std::max<Size>(1, columns)), colors(useColors) {}

    std::string tone(std::string_view text, Color color, bool bold = false) const {
        if (!colors) return std::string(text);
        auto style = styled(std::string(text)).add(color);
        if (bold) style.bold();
        return style.str();
    }

    std::string status(Status value) const {
        switch (value) {
            case Status::Info: return tone("[INFO]", Color::BrightCyan);
            case Status::Warning: return tone("[AVISO]", Color::BrightYellow);
            case Status::Pass: return tone("[PASS]", Color::BrightGreen);
            case Status::Fail: return tone("[FAIL]", Color::BrightRed);
            case Status::Skip: return tone("[SKIP]", Color::BrightBlack);
            case Status::Pending: return tone("[PENDING]", Color::BrightBlue);
            case Status::Running: return tone("[RUNNING]", Color::BrightMagenta);
        }
        return {};
    }

    Lines wrap(std::string_view text, Size columns) const {
        columns = std::max<Size>(1, columns);
        Lines lines;
        std::string line, active;
        Size used{};
        const auto nextLine = [&] {
            // Conserva el estilo al partir una línea y lo restaura antes del borde.
            lines.push_back(active.empty() ? std::move(line) : line + "\033[0m");
            line = active;
            used = 0;
        };
        for (Index i{}; i < text.size();) {
            if (text[i] == '\033') {
                const auto end = Ansi::escape_end(text, i);
                const auto sequence = text.substr(i, end - i);
                if (colors && sequence.starts_with("\033[") && sequence.ends_with('m')) {
                    line += sequence;
                    if (sequence == "\033[0m" || sequence == "\033[m") active.clear();
                    else active += sequence;
                }
                i = end;
                continue;
            }
            if (text[i] == '\n') { nextLine(); ++i; continue; }
            if (text[i] == ' ' && used) {
                Size word{};
                for (Index j = i + 1; j < text.size() && text[j] != ' ' && text[j] != '\n';) {
                    if (text[j] == '\033') j = Ansi::escape_end(text, j);
                    else { j = Ansi::glyph_end(text, j); ++word; }
                }
                if (used == columns || (word && word <= columns && word >= columns - used)) {
                    nextLine();
                    ++i;
                    continue;
                }
            }
            if (used == columns) nextLine();
            const auto end = Ansi::glyph_end(text, i);
            line += text.substr(i, end - i);
            ++used;
            i = end;
        }
        nextLine();
        return lines;
    }

    Lines panel(std::string_view title, const Lines& body, Size columns, Color heading = Color::BrightCyan) const {
        const bool framed = columns >= 12;
        const Size inner = framed ? columns - 4 : columns;
        Lines result;
        if (framed) result.push_back("╔" + repeat("═", columns - 2) + "╗");
        const auto append = [&](std::string_view text) {
            for (const auto& line : wrap(text, inner)) {
                result.push_back(framed ? "║ " + pad_visible(line, inner) + " ║" : line);
            }
        };
        append(tone(title, heading, true));
        for (const auto& line : body) append(line);
        if (framed) result.push_back("╚" + repeat("═", columns - 2) + "╝");
        return result;
    }

    Lines table(const std::vector<Lines>& rows, Size columns) const {
        Size count{};
        for (const auto& row : rows) count = std::max(count, row.size());
        std::vector<Size> widths(count);
        for (const auto& row : rows)
            for (Index i{}; i < row.size(); ++i) widths[i] = std::max(widths[i], visible_length(row[i]));
        const Size total = std::accumulate(widths.begin(), widths.end(), Size{}) + (count ? (count - 1) * 2 : 0);
        Lines result;
        for (const auto& row : rows) {
            std::string line;
            for (Index i{}; i < row.size(); ++i) {
                if (i) line += total <= columns ? "  " : " | ";
                line += total <= columns && i + 1 < row.size() ? pad_visible(row[i], widths[i]) : row[i];
            }
            const auto wrapped = wrap(line, columns);
            result.insert(result.end(), wrapped.begin(), wrapped.end());
        }
        return result;
    }

    std::string progress(Size current, Size total, Size columns) const {
        const Size bounded = std::min(current, total);
        // Calcula cada celda mediante cociente y resto sin multiplicar los contadores.
        Size filled{}, remainder{};
        for (Size i{}; total && i < columns; ++i) {
            if (remainder >= total - bounded) { ++filled; remainder -= total - bounded; }
            else remainder += bounded;
        }
        return "[" + tone(repeat("━", filled), Color::BrightGreen) + repeat("─", columns - filled) +
               "] " + std::to_string(bounded) + "/" + std::to_string(total);
    }

    Lines frame(const Session& session, const Preview* view) const {
        Lines result;
        const auto append = [&](const Lines& lines) { result.insert(result.end(), lines.begin(), lines.end()); };
        const auto* module = session.workspace ? &Workspaces[*session.workspace] : nullptr;
        Lines tabs;
        std::string tabRow;
        for (Index i{}; i < Workspaces.size(); ++i) {
            const bool selected = session.moduleCursor == i;
            const std::string tab = (selected ? "> [" : "[") + std::to_string(i + 1) + "] " +
                                    std::string(Workspaces[i].title);
            const auto label = selected ? tone(tab, Color::BrightYellow, true) : tab;
            if (width < 70) tabs.push_back(label);
            else {
                if (!tabRow.empty()) tabRow += "   ";
                tabRow += label;
            }
        }
        if (!tabRow.empty()) tabs.push_back(std::move(tabRow));
        tabs.insert(tabs.begin(), "C++23 · UNI · Terminal + VTK");
        tabs.insert(tabs.begin(), "Advanced Data Structures & Algorithms");
        append(panel("AEDAv / ALGORITHM STUDIO", tabs, width, Color::BrightYellow));

        if (module && view) {
            Lines operations;
            const auto active = session.operations();
            for (Index i{}; i < active.size(); ++i) {
                const auto& op = active[i];
                std::string label = (i == session.operation ? "> " : "  ") + std::to_string(i + 1) + " " + std::string(op.title);
                if (i == session.operation) label = tone(label, Color::BrightYellow, true);
                if (op.pending) label += " " + status(Status::Pending);
                if (op.action == Action::VTK && !WithVTK) label += " " + status(Status::Skip);
                operations.push_back(std::move(label));
            }

            const bool wide = width >= 106;
            const bool compact = width >= 74;
            const Size left = wide ? 30 : 26;
            const Size center = wide ? width - left - 26 - 2 : compact ? width - left - 1 : width;
            const Size metricWidth = wide ? 26 : width;
            Lines canvas;
            if (center >= 12 && block_width(view->diagram) <= center - 4)
                canvas = view->diagram;
            canvas.insert(canvas.end(), view->detail.begin(), view->detail.end());
            auto metrics = table(view->metrics, metricWidth > 4 ? metricWidth - 4 : metricWidth);
            if (view->matches) {
                const auto [hits, count] = *view->matches;
                metrics.push_back("Coincidencias");
                metrics.push_back(progress(hits, count, std::min<Size>(10, metricWidth / 2)));
            }

            auto menu = panel("OPERACIONES", operations, compact ? left : width);
            auto drawing = panel(module->title, view->compare ? Lines{view->detail.front()} : canvas, center);
            auto details = panel("MÉTRICAS", metrics, metricWidth);
            if (compact) {
                auto columns = join_columns(menu, drawing, left, " ");
                if (wide) columns = join_columns(columns, details, left + center + 1, " ");
                append(columns);
                if (!wide) append(details);
            } else {
                append(menu);
                append(drawing);
                append(details);
            }
        }

        if (view && !view->matrix.empty() && !view->compare)
            append(panel("MATRIZ DE ADYACENCIA", table(view->matrix, width >= 12 ? width - 4 : width), width));
        if (view && !view->inspector.empty()) append(panel(module && module->id == "rtree" ? "INSPECTOR DE PÁGINA" : "INSPECTOR DE VÉRTICE", view->inspector, width));

        if (view && view->compare) {
            const Size column = (width - 1) / 2;
            const bool paired = column >= 26 && block_width(view->comparison) <= column - 4 &&
                                block_width(view->diagram) <= column - 4;
            const auto tree = [&](std::string_view title, const Lines& graph, const Lines& data, Size columns) {
                Lines lines = data;
                const auto& cells = title == "ORIGINAL" ? view->matrix : view->comparisonTable;
                if (!cells.empty()) {
                    const auto rows = table(cells, columns >= 12 ? columns - 4 : columns);
                    lines.insert(lines.end(), rows.begin(), rows.end());
                }
                if (!graph.empty() && columns >= 12 && block_width(graph) <= columns - 4)
                    lines.insert(lines.begin(), graph.begin(), graph.end());
                return panel(title, lines, columns);
            };
            const auto right = view->comparisonFallback.empty() ? Lines{"Destino aún sin preparar."} : view->comparisonFallback;
            if (paired) {
                append(join_columns(tree("ORIGINAL", view->diagram, view->detail, column),
                                    tree("DESTINO", view->comparison, right, width - column - 1), column, " "));
            } else {
                append(tree("ORIGINAL", view->diagram, view->detail, width));
                append(tree("DESTINO", view->comparison, right, width));
            }
        }
        if (view && !view->file.empty()) append(panel(module && module->id == "rtree" ? "BENCHMARK ESPACIAL" : "INSPECTOR DE ARCHIVO", view->file, width));
        if (view && !view->results.empty())
            append(panel("VALIDACIÓN", table(view->results, width >= 12 ? width - 4 : width), width));

        if (view && !view->progress.empty()) {
            Lines bars;
            for (const auto& item : view->progress)
                bars.push_back(item.title + "  " + progress(item.completed, item.total, std::min<Size>(18, width / 3)));
            append(panel("PROGRESO", bars, width));
        }

        Lines log;
        for (const auto& message : session.log) log.push_back(status(message.status) + " " + message.text);
        if (!log.empty()) append(panel("REGISTRO", log, width));
        return result;
    }

    Lines footer(bool interactive, bool workspace) const {
        if (!workspace) return wrap(interactive ? "1–4 / ↑↓ y Enter: abrir · Q: salir"
                                                : "1–4 y Enter: abrir · Q: salir", width);
        return wrap(interactive ? "1–4: módulo · ↑↓ Enter: ejecutar · V: VTK · Esc/R: volver · PgUp/PgDn: página · Q: salir"
                                : "Número/Enter: ejecutar · M N: módulo · V: VTK · Esc/R: volver · Q: salir", width);
    }
};

}

#endif
