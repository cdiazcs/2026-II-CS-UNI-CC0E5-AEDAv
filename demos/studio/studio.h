#ifndef AEDAV_STUDIO_H
#define AEDAV_STUDIO_H

#include "../../types.h"
#include <iosfwd>
#include <string_view>

namespace aedav::studio {

TX run(std::string_view module);
TX run(std::istream& input, std::ostream& output, std::string_view module = {}, Size columns = 100);

}

#endif
