// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <hivedb/reader.hpp>

namespace hivedb::columnar {
enum class Capture { ticks, records };

// Offline conversions. Sources must stay closed and stable. The destination
// must be new. Return the number of logical ticks or records converted.
std::uint64_t export_parquet(Capture kind, const std::filesystem::path &source,
                             const std::filesystem::path &destination,
                             const OpenOptions &expected = {});
#ifndef HIVEDB_READER_ONLY
struct ImportIdentity {
  std::uint64_t stream, epoch, file_id;
};
// Rebuild a fresh D02 history with caller-selected identity. Source receipts
// and publication boundaries never carry over from the research projection.
std::uint64_t import_parquet(Capture kind, const std::filesystem::path &source,
                             const std::filesystem::path &destination, ImportIdentity id);
#endif
} // namespace hivedb::columnar
