// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
/// \file
/// JSON of ProjectSettings::quote ("settings.quote"). Only values that differ from the defaults
/// are written, so a project without quote terms has no key at all.
#include "fos/production/quote.hpp"
#include "json_reader.hpp"

namespace fos::project::detail {

formats::Json quoteTermsToJson(const production::QuoteTerms& terms);
core::Result<production::QuoteTerms> quoteTermsFromJson(const formats::Json& json, std::string_view path);

} // namespace fos::project::detail
