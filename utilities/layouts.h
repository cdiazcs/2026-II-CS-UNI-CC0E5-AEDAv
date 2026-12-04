/** @brief Cabecera unificada de layouts de renderizado gráfico y proyección 2D. @details Agrupa: <ul><li>`base_layout.h`: `BaseLayout<Formatter>` y `DefaultNodeFormatter`</li><li>`tree_layout.h`: `TreeLayout<Formatter>` y `TreeRole`</li><li>`vertical_tree_layout.h`: `VerticalTreeLayout<Formatter>`</li><li>`horizontal_tree_layout.h`: `HorizontalTreeLayout<Formatter>`</li><li>`circular_list_layout.h`: `CircularListLayout<Formatter>` y `CircularListRole`</li><li>`merkle_tree_layout.h`: `MerkleTreeLayout<Formatter>` y `MerkleRole`</li><li>`btree_layout.h`: `BTreeLayout<Formatter>`, `BTreeRole` y resaltado de páginas (`highlight_pages`)</li></ul> @file layouts.h @ingroup layouts */

#ifndef __LAYOUTS_H__
#define __LAYOUTS_H__

#include "layouts/base_layout.h"
#include "layouts/tree_layout.h"
#include "layouts/vertical_tree_layout.h"
#include "layouts/horizontal_tree_layout.h"
#include "layouts/circular_list_layout.h"
#include "layouts/merkle_tree_layout.h"
#include "layouts/btree_layout.h"
#include "layouts/bplus_tree_layout.h"

#endif // __LAYOUTS_H__
