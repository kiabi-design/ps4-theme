#pragma once

#include "pkg_candidate_builder.h"
#include "pkg_special_entries_assembler.h"

#include <ostream>

namespace themepkg::special {

// Adds the six generated system-theme entries to an existing candidate build.
// The caller must already provide metadata records for all six entries with
// the reference flags and exact lengths. Existing user payload IDs may not
// overlap the six reserved IDs. Payloads remain plaintext until the existing
// metadata-aware body writer encrypts flagged entries exactly once.
themepkg::pkgformat::PkgCandidateBuildOptions prepare_theme_candidate_with_special_entries(
    const themepkg::pkgformat::PkgCandidateBuildOptions& base,
    const ThemeSpecialEntryOptions& special_options);

// Convenience adapter: prepare the six entries, then delegate to the existing
// candidate builder. Digest and header finalization remain later pipeline steps.
themepkg::pkgformat::PkgCandidateBuildReport write_theme_candidate_with_special_entries(
    std::ostream& output,
    const themepkg::pkgformat::PkgCandidateBuildOptions& base,
    const ThemeSpecialEntryOptions& special_options);

} // namespace themepkg::special
