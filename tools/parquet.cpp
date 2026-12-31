// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#include <charconv>
#include <hivedb/parquet.hpp>
#include <iostream>
#include <string_view>

namespace {
using namespace hivedb;
using namespace hivedb::columnar;
using namespace std::string_view_literals;
constexpr auto help = "hive-parquet export ticks|records SOURCE DEST.parquet [FILE_ID ROOT_HEX]\n"
#ifndef HIVEDB_READER_ONLY
                      "hive-parquet import ticks|records SOURCE.parquet DEST STREAM EPOCH FILE_ID\n"
#endif
                      "All destinations must be new. Use a closed capture.\n";
std::uint64_t identifier(std::string_view v) {
  std::uint64_t id{};
  const auto [p, ec] = std::from_chars(v.data(), v.data() + v.size(), id);
  // D01 export pins use file ID zero. The importer requires three nonzero IDs.
  if (ec != std::errc{} || p != v.data() + v.size())
    throw Error(Errc::invalid_input, "expected an unsigned decimal identifier");
  return id;
}
} // namespace

int main(int argc, char **argv) try {
  if (argc == 2 && argv[1] == "--help"sv) {
    std::cout << help;
    return 0;
  }
  if (argc < 5 || (argv[2] != "ticks"sv && argv[2] != "records"sv)) {
    std::cerr << help;
    return 2;
  }
  const auto kind = argv[2] == "ticks"sv ? Capture::ticks : Capture::records;
  std::uint64_t count;
  if (argv[1] == "export"sv && (argc == 5 || argc == 7)) {
    OpenOptions opts;
    if (argc == 7) {
      opts.expected_file_id = identifier(argv[5]);
      opts.expected_root = parse_digest(argv[6]);
    }
    count = export_parquet(kind, argv[3], argv[4], opts);
#ifndef HIVEDB_READER_ONLY
  } else if (argv[1] == "import"sv && argc == 8) {
    count = import_parquet(kind, argv[3], argv[4],
                           {identifier(argv[5]), identifier(argv[6]), identifier(argv[7])});
#endif
  } else {
    std::cerr << help;
    return 2;
  }
  std::cout << argv[2] << "=" << count << "\n";
  return 0;
} catch (const std::exception &e) {
  std::cerr << "hive-parquet: " << e.what() << "\n";
  return 1;
}
