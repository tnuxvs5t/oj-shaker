#pragma once

#include "ojx/model.hpp"

#include <stdexcept>

namespace ojx {

class BundleVerificationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct AuditResult {
    std::vector<std::string> compiler_extensions;
};

BundleResult make_bundle(const ShakeOptions& options,
                         const CompileCommand& command);

AuditResult audit_bundle(
    const std::string& text,
    PortabilityPolicy portability_policy = PortabilityPolicy::iso);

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
