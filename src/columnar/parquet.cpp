// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#include "stage.hpp"
#include <arrow/io/file.h>
#include <arrow/util/key_value_metadata.h>
#include <hivedb/arrow.hpp>
#include <hivedb/closed_snapshot.hpp>
#include <hivedb/parquet.hpp>
#include <hivedb/records.hpp>
#include <parquet/arrow/reader.h>
#include <parquet/arrow/writer.h>
#include <parquet/file_reader.h>
#include <string>

namespace hivedb::columnar {
namespace {
namespace fs = std::filesystem;
using U = std::uint64_t;

void check(const arrow::Status &status) {
  if (status.ok())
    return;
  const auto code = status.IsIOError()                                   ? Errc::io
                    : status.IsOutOfMemory() || status.IsCapacityError() ? Errc::capacity
                                                                         : Errc::invalid_input;
  throw Error(code, status.ToString());
}

template <class T> T take(arrow::Result<T> result) {
  check(result.status());
  return std::move(result).ValueUnsafe();
}

std::string path_string(const fs::path &path) {
  const auto utf8 = path.u8string();
  if (utf8.empty() || utf8.find(u8'\0') != std::u8string::npos)
    throw Error(Errc::invalid_input, "invalid file path");
  return {reinterpret_cast<const char *>(utf8.data()), utf8.size()};
}

std::string schema_tag(Capture kind) {
  switch (kind) {
  case Capture::ticks:
    return "ticks/1";
  case Capture::records:
    return "records/1";
  }
  throw Error(Errc::invalid_input, "unknown projection");
}

// Keep the identity of the source for provenance only. Parquet readers can
// strip or rewrite these fields. They never authorize publication under an ID.
template <class Source>
U write_file(Capture kind, const Source &source, const Snapshot &snapshot, const fs::path &path) {
  const auto schema = kind == Capture::ticks ? tick_schema() : record_schema();
  const auto metadata = arrow::key_value_metadata(
      {"hivedb.projection", "hivedb.stream", "hivedb.epoch", "hivedb.file_id", "hivedb.generation",
       "hivedb.root", "hivedb.source_version"},
      {schema_tag(kind), std::to_string(snapshot.stream()), std::to_string(snapshot.epoch()),
       std::to_string(snapshot.file_id()), std::to_string(snapshot.generation()),
       hex(snapshot.root()), std::to_string(snapshot.version())});
  auto output = take(arrow::io::FileOutputStream::Open(path_string(path)));
  const auto props = parquet::WriterProperties::Builder()
                         .enable_page_checksum()
                         ->max_row_group_length(max_batch_rows)
                         ->build();
  const auto arrow_props = parquet::ArrowWriterProperties::Builder().store_schema()->build();
  auto writer = take(parquet::arrow::FileWriter::Open(
      *schema->WithMetadata(metadata), arrow::default_memory_pool(), output, props, arrow_props));
  U count = 0;
  for_each_batch(source, [&](const std::shared_ptr<arrow::RecordBatch> &batch) {
    if (count)
      check(writer->NewBufferedRowGroup());
    check(writer->WriteRecordBatch(*batch));
    count += static_cast<U>(batch->num_rows());
  });
  check(writer->Close());
  check(output->Flush());
#ifndef _WIN32
  if (::fchmod(output->file_descriptor(), 0600) || ::fsync(output->file_descriptor()))
    throw Error(Errc::io, "cannot secure and sync Parquet output");
#endif
  check(output->Close());
  return count;
}

#ifndef HIVEDB_READER_ONLY
template <class Reader> auto batch_reader(Reader &reader) {
  // Arrow 14 has the out-parameter API, newer versions return a Result.
  if constexpr (requires { reader.GetRecordBatchReader(); }) {
    return take(reader.GetRecordBatchReader());
  } else {
    std::unique_ptr<arrow::RecordBatchReader> batches;
    check(reader.GetRecordBatchReader(&batches));
    return batches;
  }
}

void validate_projection(Capture kind, const arrow::Schema &schema) {
  const auto tag = schema_tag(kind);
  if (const auto metadata = schema.metadata()) {
    bool seen = false;
    for (int i = 0; i < metadata->size(); ++i) {
      if (metadata->key(i) != "hivedb.projection")
        continue;
      if (seen || metadata->value(i) != tag)
        throw Error(Errc::unsupported_feature, "ambiguous or unsupported Parquet projection");
      seen = true;
    }
  }
  if (kind == Capture::ticks)
    validate_tick_schema(schema);
  else
    validate_record_schema(schema);
}

U load_ticks(arrow::RecordBatchReader &batches, const fs::path &path, ImportIdentity id) {
  create(path, id.stream, id.epoch, id.file_id);
  Digest root{};
  U count = 0;
  {
    AppendSession session(path, id.file_id);
    U request = 0;
    std::vector<Row> pending;
    pending.reserve(max_batch_rows);
    auto flush = [&] {
      if (pending.empty())
        return;
      root = session.append(root, ++request, pending).root;
      pending.clear();
    };
    while (auto batch = take(batches.Next())) {
      for (const auto &row : from_arrow(*batch)) {
        if (row.arrival_seq != ++count)
          throw Error(Errc::invalid_input, "expected consecutive ticks starting at one");
        pending.push_back(row);
        if (pending.size() == max_batch_rows)
          flush();
      }
    }
    flush();
  }
  OpenOptions pins;
  pins.expected_file_id = id.file_id;
  pins.expected_root = root;
  const auto result = hivedb::plugins::open_closed_snapshot(path, pins);
  if (result.rows().size() != count)
    throw Error(Errc::corrupt, "staged tick count mismatch");
  return count;
}

U load_records(arrow::RecordBatchReader &batches, const fs::path &path, ImportIdentity id) {
  create_records(path, id.stream, id.epoch, id.file_id);
  Digest root{};
  U count = 0;
  {
    RecordSession session(path, id.file_id);
    U request = 0;
    std::vector<Record> pending;
    // Arrow slices may refer to different row groups. Flush borrowed payloads
    // before their owner is released and split at native encoded byte limits.
    while (auto batch = take(batches.Next())) {
      std::size_t bytes = 24;
      auto flush = [&] {
        if (pending.empty())
          return;
        root = session.append(root, ++request, pending).root;
        pending.clear();
        bytes = 24;
      };
      for_each_record(*batch, [&](U seq, const Record &r) {
        if (seq != ++count)
          throw Error(Errc::invalid_input, "expected consecutive records starting at one");
        if (r.payload.size() > max_record_payload_bytes)
          throw Error(Errc::capacity, "record too large");
        const auto size = 32 + r.payload.size();
        if (pending.size() == max_batch_rows || size > max_record_batch_bytes - bytes)
          flush();
        pending.push_back(r);
        bytes += size;
      });
      flush();
    }
  }
  OpenOptions pins;
  pins.expected_file_id = id.file_id;
  pins.expected_root = root;
  const RecordSnapshot result(path, pins);
  U verified = 0;
  result.scan([&](U, const Record &) { ++verified; });
  if (verified != count)
    throw Error(Errc::corrupt, "staged record count mismatch");
  return count;
}
#endif
} // namespace

U export_parquet(Capture kind, const fs::path &source, const fs::path &destination,
                 const OpenOptions &expected) {
  (void)schema_tag(kind);
  detail::Stage stage(destination);
  U count;
  if (kind == Capture::ticks) {
    const auto snapshot = hivedb::plugins::open_closed_snapshot(source, expected);
    count = write_file(kind, snapshot, snapshot, stage.path());
  } else {
    const RecordSnapshot records(source, expected);
    OpenOptions pins = expected;
    pins.expected_file_id = records.manifest().file_id();
    pins.expected_root = records.manifest().root();
    (void)hivedb::plugins::open_closed_snapshot(source / "manifest.hive", pins);
    count = write_file(kind, records, records.manifest(), stage.path());
  }
  stage.publish();
  return count;
}

#ifndef HIVEDB_READER_ONLY
U import_parquet(Capture kind, const fs::path &source, const fs::path &destination,
                 ImportIdentity id) {
  if (!id.stream || !id.epoch || !id.file_id)
    throw Error(Errc::invalid_input, "identifiers must be nonzero");
  detail::Stage stage(destination);
  const auto input = path_string(source);
  if (!fs::is_regular_file(fs::symlink_status(source)))
    throw Error(Errc::io, "expected a regular Parquet file");
  parquet::arrow::FileReaderBuilder builder;
  parquet::ReaderProperties limits;
  limits.set_page_checksum_verification(true);
  limits.set_thrift_string_size_limit(8 << 20);
  limits.set_thrift_container_size_limit(1 << 20);
  check(builder.OpenFile(input, false, limits));
  parquet::ArrowReaderProperties props;
  props.set_pre_buffer(false);
  props.set_use_threads(false);
  props.set_batch_size(max_batch_rows);
  auto reader = take(builder.properties(props)->Build());
  const auto declared = reader->parquet_reader()->metadata()->num_rows();
  if (declared < 0 || (kind == Capture::ticks && static_cast<U>(declared) > Limits{}.max_rows))
    throw Error(Errc::capacity, "Parquet row count outside capture limits");
  auto batches = batch_reader(*reader);
  validate_projection(kind, *batches->schema());
  const auto count = kind == Capture::ticks ? load_ticks(*batches, stage.path(), id)
                                            : load_records(*batches, stage.path(), id);
  check(batches->Close());
  if (count != static_cast<U>(declared))
    throw Error(Errc::corrupt, "Parquet row count mismatch");
  stage.publish();
  return count;
}
#endif
} // namespace hivedb::columnar
