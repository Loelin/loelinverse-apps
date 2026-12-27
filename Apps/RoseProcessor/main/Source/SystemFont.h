// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <gfx/Font.h>

namespace systemfont {

/**
 * Rasterizes a binfont face into a gfx::Font, used for every style of document text.
 * load() uses the cached system mono face; loadFile() replaces it with a chosen file.
 * The returned pointer stays valid until the next loadFile() call.
 */
const gfx::Font* load();
const gfx::Font* loadFile(const char* path);

/** The loaded face, or Gfx's fallback before load() has run. */
const gfx::Font* font();

} // namespace systemfont
