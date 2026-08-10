#pragma once

#include "ojx/model.hpp"

namespace ojx {

BundleResult make_bundle(const ShakeOptions& options,
                         const CompileCommand& command);

void audit_bundle(const std::string& text);

void verify_bundle(const ShakeOptions& options,
                   const CompileCommand& command,
                   const fs::path& bundle_path);

void write_source_map(const fs::path& path,
                      const BundleResult& result,
                      const CompileCommand& command);

std::string explain_dependency(const BundleResult& result,
                               const fs::path& entry,
                               const std::string& needle);

} // namespace ojx
