# Contributing

## Engineering Standards

1. **Strict ISO C99**: All embedded code under `include/bq28z/`, `src/`, and `port/` must compile cleanly with `-std=c99 -Wall -Wextra -Wpedantic -Werror`, zero `malloc`/`free`, and zero floating-point math in hot paths.
2. **Zero Stubs**: Never submit `TODO`, `FIXME`, `todo!()`, `unimplemented!()`, or empty command handlers.
3. **IP & Secret Hygiene**: Never commit TI proprietary binaries or images (`.jar`, `.dll`, `.bqz`, vendor PDFs, `.srec`, `.bq.fs`) or third-party production unlock keys. All tests must use synthetic fixtures.
4. **Adding a New Chip Profile**:
   - Add a new `bq28z_chip_profile_t` descriptor in `src/bq28z_profile.c` and matching entry in `client/crates/bq28z-core/assets/chip_profiles.json`.
   - Core state machines (`bq28z_sec.c`, `bq28z_df.c`, `bq28z_rom.c`) require zero edits.
5. **Verification**: Run C99 unit tests (`ctest`), wire E2E tests (`tests/e2e_wire_test.py`), and Rust checks (`cargo fmt --check`, `cargo clippy --workspace --all-targets -- -D warnings`, `BQ28Z_HOST_SIM_BIN=../build/tests/c/bq28z_host_sim cargo test --workspace`) before opening a PR.
