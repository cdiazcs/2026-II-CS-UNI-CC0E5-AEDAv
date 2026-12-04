#!/usr/bin/env bash
# Busca static_cast, final y primitivos directos; uso: scripts/check_rules.sh [--warn].
set -u

warn=0
[ "${1:-}" = "--warn" ] && warn=1
cd "$(dirname "$0")/.." || exit 2

prims='int|long|short|unsigned|signed|double|float|char|wchar_t|size_t|ptrdiff_t|u?int(8|16|32|64)_t'

# Borra comentarios y literales de texto o carácter, conservando los saltos de línea.
strip_source() {
    awk 'BEGIN { RS = "\0"; ORS = "" }
    {
        s = $0; n = length(s); i = 1
        while (i <= n) {
            c = substr(s, i, 1); d = substr(s, i + 1, 1)
            if (c == "/" && d == "/") {
                while (i <= n && substr(s, i, 1) != "\n") { printf " "; i++ }
            } else if (c == "/" && d == "*") {
                printf "  "; i += 2
                while (i <= n && !(substr(s, i, 1) == "*" && substr(s, i + 1, 1) == "/")) {
                    printf "%s", (substr(s, i, 1) == "\n" ? "\n" : " "); i++
                }
                printf "  "; i += 2
            } else if (c == "\"" || c == "\x27") {
                printf " "; i++
                while (i <= n && substr(s, i, 1) != c) {
                    if (substr(s, i, 1) == "\\") { printf " "; i++ }
                    printf "%s", (substr(s, i, 1) == "\n" ? "\n" : " "); i++
                }
                printf " "; i++
            } else { printf "%s", c; i++ }
        }
    }' "$1"
}

report=$(mktemp)
trap 'rm -f "$report"' EXIT

while IFS= read -r file; do
    clean=$(strip_source "$file")
    for rule in static_cast final primitivo; do
        case $rule in
            static_cast) pattern='static_cast' ;;
            final)       pattern='final' ;;
            primitivo)   pattern="$prims" ;;
        esac
        grep -nwE "$pattern" <<< "$clean" | cut -d: -f1 | while IFS= read -r line; do
            text=$(sed -n "${line}p" "$file" | sed -E 's/^[[:space:]]+//')
            printf '%s:%s: [%s] %s\n' "${file#./}" "$line" "$rule" "$text"
        done
    done
done < <(find . \( -path ./.git -o -path ./build -o -path ./reference \) -prune -o \
              -type f \( -name '*.h' -o -name '*.cpp' \) ! -path ./types.h -print | sort) > "$report"

cat "$report"
total=$(wc -l < "$report")
echo "== Resumen por regla =="
for rule in static_cast final primitivo; do
    printf '  %-12s %s\n' "$rule" "$(grep -c "\[$rule\]" "$report")"
done
echo "  total        $total"

[ "$total" -eq 0 ] || [ "$warn" -eq 1 ]
