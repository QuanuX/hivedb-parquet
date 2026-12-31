<div align="center">
  <a href="https://quanux.org/HiveDB"><img src="assets/hivedb-hero-terminal.svg" width="100%" alt="QuanuX HiveDB · Parquet exchange · Take a capture into research and back."></a>
  <img src="assets/hivedb-pillars-matrix.svg" width="100%" alt="Export · Closed capture · Check file ID and root → Research · Parquet · Retain the logical rows → Import · New D02 file · Create fresh receipts">
  <img src="assets/hivedb-formal-specs.svg" width="100%" alt="HiveDBParquet · HiveDB::parquet · CMake 3.31+   /   POSIX">
</div>

<div align="center">

# QuanuX HiveDB · Parquet exchange

**Which evidence survives a round trip?**

[Worked example](#worked-example) · [Install](#rolling-install) · [Build from source](#build-from-source) · [HiveDB core](https://github.com/QuanuX/HiveDB) · [Downloads](https://quanux.org/HiveDB#install)

</div>

Parquet lets researchers carry tick values and records into columnar tools. Import creates a new native history for those rows. Retain the source files, trusted roots and receipts whenever the original publication history matters.

## Worked example

Use a closed tick capture, the file ID and root from the producer, and a new destination for each operation. The import below assigns stream 7, epoch 2 and file ID 43. Select fresh identifiers for your system.

```sh
work=$(mktemp -d)
hive-parquet export ticks "$capture" "$work/feed.parquet" "$file_id" "$root"
hive-parquet import ticks "$work/feed.parquet" "$work/replay.hive" 7 2 43
hive verify "$work/replay.hive"
```

[C++ conversion API](plugins/include/hivedb/parquet.hpp) · [Command grammar](tools/parquet.cpp)

Choose `records` for a complete record directory. Keep the source closed throughout conversion. Import requires the full writer. Compare the logical row count and contents after import. The new receipts describe the new publication boundaries.

## Rolling install

This selection builds **HiveDBParquet 0.2.0** in the HiveDB rolling distribution. The RC4 bundle pairs the 0.2.0 extensions with the 0.1.0 native SDK. On Linux or macOS, provide CMake 3.31+, a C++26 toolchain and the [prerequisites below](#build-from-source).

```sh
conda create -n hivedb --override-channels -c QuanuX/label/rolling hivedb
conda activate hivedb
hive-plugins install --plugin parquet
export PATH="$CONDA_PREFIX/opt/hivedb/0.2.0rc4/bin:$PATH"
```

The installer includes HiveDB dependencies. Supply external development libraries separately. Use the paths printed by the installer if your prefix or release changes. To select this frozen beta in a fresh environment, use `-c QuanuX/label/beta hivedb=0.2.0rc4` in place of the rolling channel and package above.

## Build from source

This component requires HiveDBArrow 0.2.0 EXACT CONFIG, Parquet CONFIG. Use `prerequisites` for the installed prefixes separated by semicolons and `prefix` for a new installation directory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_PREFIX_PATH="$prerequisites"
cmake --build build --parallel
cmake --install build
```

Import the installed target in a project with an existing `review` executable.

```cmake
find_package(HiveDBParquet 0.2.0 EXACT CONFIG REQUIRED)
target_link_libraries(review PRIVATE HiveDB::parquet)
```

Keep this prefix separate from earlier combined HiveDBPlugins installations. Use a consistent core mode and compatible toolchain across linked packages.

## Ownership and license

**Copyright © 2026 QuanuX.** QuanuX develops and maintains HiveDB and does not accept outside contributions.

QuanuX licenses this component under the [GNU Affero General Public License, version 3 only](LICENSE) (`AGPL-3.0-only`). See [NOTICE](NOTICE) for attribution.
