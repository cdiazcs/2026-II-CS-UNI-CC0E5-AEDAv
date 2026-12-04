/** @brief Formato versionado de archivo para árboles B+ con validación al cargar. @file bplus_tree_persistence.h @ingroup persistence */

#ifndef AEDAV_BPLUS_TREE_PERSISTENCE_H
#define AEDAV_BPLUS_TREE_PERSISTENCE_H

#include "file_persistence.h"
#include "../../containers/trees/bplus_tree_validator.h"
#include <charconv>

/** @brief Formato BPLUS versionado. La carga reemplaza también el orden de páginas. */
class BPlusTreePersistence {
    static bool read_number(std::istream& input, Size& value) {
        std::string token;
        if (!(input >> token)) return false;
        const auto end = token.data() + token.size();
        const auto result = std::from_chars(token.data(), end, value);
        return result.ec == std::errc{} && result.ptr == end;
    }

    template <typename Tree>
    struct Archive {
        Tree tree;

        friend std::ostream& operator<<(std::ostream& output, const Archive& archive) {
            const auto& tree = archive.tree;
            if (tree.order() > MaxOrder) {
                output.setstate(std::ios::failbit);
                return output;
            }
            return output << "BPLUS 1\nORDER " << tree.order() << "\nCOUNT " << tree.size()
                          << '\n' << tree << '\n';
        }

        friend std::istream& operator>>(std::istream& input, Archive& archive) {
            return archive.read(input);
        }

        std::istream& read(std::istream& input) {
            std::string tag;
            Size version{}, order{}, count{};
            if (!(input >> tag) || tag != "BPLUS" || !read_number(input, version) || version != 1 ||
                !(input >> tag) || tag != "ORDER" || !read_number(input, order) ||
                order < Tree::MinOrder || order > MaxOrder ||
                !(input >> tag) || tag != "COUNT" || !read_number(input, count)) {
                input.setstate(std::ios::failbit);
                return input;
            }

            Tree staged(order);
            Size records{};
            const bool parsed = container_stream_detail::read_node_sequence(input, [&] {
                typename Tree::Node node{};
                if (records == count || !(input >> node) || !staged.insert(node.value(), node.getRef()))
                    return false;
                ++records;
                return true;
            });
            if (!parsed || records != count || !validateBPlusTree(staged).empty()) {
                input.setstate(std::ios::failbit);
                return input;
            }
            tree = std::move(staged);
            return input;
        }
    };

public:
    /** @brief Cota de formato para acotar la reserva de una página solicitada por el archivo. */
    static constexpr Size MaxOrder = 65536;

    /** @brief Captura una copia coherente y escribe el archivo fuera del mutex del origen. */
    template <typename Tree>
    [[nodiscard]] static PersistenceResult save(const Tree& tree, const std::filesystem::path& path) {
        return FilePersistence::save(Archive<Tree>{tree}, path);
    }

    /** @brief Publica registros y orden tras validar el árbol provisional y el fin del archivo. */
    template <typename Tree>
    [[nodiscard]] static PersistenceResult load(Tree& tree, const std::filesystem::path& path) {
        Archive<Tree> archive{Tree()};
        const auto result = FilePersistence::load(archive, path);
        if (result) tree = std::move(archive.tree);
        return result;
    }
};

#endif
