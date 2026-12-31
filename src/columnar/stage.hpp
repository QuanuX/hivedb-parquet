// Copyright (c) 2026 QuanuX
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once

#include <cerrno>
#include <cstdio>
#include <hivedb/reader.hpp>
#include <random>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
#include <linux/fs.h>
#include <sys/syscall.h>
#endif
#endif

namespace hivedb::columnar::detail {
namespace fs = std::filesystem;

// A private sibling lets us build either a file or a whole record directory.
// As in the native writer, the parent directory must be trusted and stable.
class Stage {
  fs::path target_, directory_, payload_;

public:
  explicit Stage(const fs::path &target) {
    if (!target.has_filename() || target.filename() == "." || target.filename() == ".." ||
        target.native().find(fs::path::value_type{}) != fs::path::string_type::npos)
      throw Error(Errc::invalid_input, "invalid destination");
    target_ = fs::absolute(target);
    if (fs::symlink_status(target_).type() != fs::file_type::not_found)
      throw Error(Errc::conflict, "destination exists");
    std::random_device random;
    directory_ = target_.parent_path() /
                 (".hive-convert-" + std::to_string(random()) + "-" + std::to_string(random()));
    payload_ = directory_ / "capture";
#ifdef _WIN32
    if (!::CreateDirectoryW(directory_.c_str(), nullptr))
#else
    if (::mkdir(directory_.c_str(), 0700) != 0)
#endif
      throw Error(Errc::io, "cannot create private conversion directory");
  }
  Stage(const Stage &) = delete;
  Stage &operator=(const Stage &) = delete;
  ~Stage() {
    std::error_code ignored;
    fs::remove_all(directory_, ignored);
  }
  const fs::path &path() const { return payload_; }

  void publish() {
#ifdef _WIN32
    if (!::MoveFileExW(payload_.c_str(), target_.c_str(), MOVEFILE_WRITE_THROUGH))
      throw Error(Errc::io, "cannot publish new destination");
#else
    const int parent = ::open(target_.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent < 0)
      throw Error(Errc::io, "cannot open destination directory");
#if defined(__APPLE__)
    const int rc = ::renamex_np(payload_.c_str(), target_.c_str(), RENAME_EXCL);
#elif defined(__FreeBSD__) && defined(AT_RENAME_NOREPLACE)
    const int rc =
        ::renameat2(AT_FDCWD, payload_.c_str(), AT_FDCWD, target_.c_str(), AT_RENAME_NOREPLACE);
#elif defined(__linux__) && defined(SYS_renameat2)
    const auto rc = ::syscall(SYS_renameat2, AT_FDCWD, payload_.c_str(), AT_FDCWD, target_.c_str(),
                              RENAME_NOREPLACE);
#else
    const int rc = -1;
    errno = ENOTSUP;
#endif
    if (rc != 0) {
      const int error = errno;
      ::close(parent);
      if (error == ENOTSUP || error == ENOSYS)
        throw Error(Errc::unsupported_feature, "atomic no-replace publication unavailable");
      throw Error(error == EEXIST ? Errc::conflict : Errc::io, "cannot publish new destination");
    }
    const int synced = ::fsync(parent);
    ::close(parent);
    if (synced != 0)
      throw Error(Errc::outcome_unknown, "destination published but directory sync failed");
#endif
  }
};
} // namespace hivedb::columnar::detail
